/* SPDX-License-Identifier: GPL-2.0-only */
/* OCTAVE PRQ development build only. Included in mmc/core/block.c. */
#include <crypto/sha2.h>
#include <crypto/sig.h>
#include <linux/file.h>
#include <linux/miscdevice.h>
#include <linux/of.h>
#include <linux/random.h>
#include <linux/vmalloc.h>
#include <linux/unaligned.h>
#include "octave-pub.h"

#define OC_FIRST 84992ULL
#define OC_BYTES (16U << 20)
#define OC_SIG 384U
struct oc_ticket { u8 tag[16], nonce[32], old[32]; };
struct oc_bundle { struct oc_ticket ticket; u8 image[OC_BYTES], sig[OC_SIG]; };
static DEFINE_MUTEX(oc_lock);
static struct oc_ticket oc_ticket = { .tag = "OCTAVE-boot_a-1" };
static bool oc_ready, oc_spent;
static struct bio *oc_outgoing;
static sector_t oc_sector;

/* No writable time window: only the exact single outstanding kernel bio.
 * The original host, capacity and hardware-partition checks still apply. */
static bool oc_permit(struct request *req)
{
	struct bio *bio = smp_load_acquire(&oc_outgoing);
	sector_t pos = blk_rq_pos(req);

	return bio && req->bio == bio && req->biotail == bio &&
		req_op(req) == REQ_OP_WRITE && pos == READ_ONCE(oc_sector) &&
		pos >= OC_FIRST && pos <= OC_FIRST + (OC_BYTES - PAGE_SIZE) / 512 &&
		blk_rq_bytes(req) == PAGE_SIZE;
}

static struct file *oc_open(bool write)
{
	struct file *f = bdev_file_open_by_path("/dev/mmcblk0p10",
		BLK_OPEN_READ | (write ? BLK_OPEN_WRITE : 0), &oc_ticket, NULL);
	struct block_device *b;

	if (IS_ERR(f))
		return f;
	b = file_bdev(f);
	if (strcmp(b->bd_disk->disk_name, "mmcblk0") || bdev_partno(b) != 10 ||
	    get_capacity(b->bd_disk) != 15273600 || get_start_sect(b) != OC_FIRST ||
	    bdev_nr_bytes(b) != OC_BYTES || !b->bd_meta_info ||
	    strcmp(b->bd_meta_info->volname, "boot_a") || bdev_read_only(b)) {
		bdev_fput(f);
		return ERR_PTR(-ENODEV);
	}
	return f;
}

/* Bounce one aligned page. Never pass the userspace address or a vmalloc
 * alias to the controller. Write the header page last. Not power-fail atomic. */
static int oc_io(struct block_device *b, const u8 *image, u8 *digest)
{
	struct sha256_ctx hash;
	void *buf = (void *)__get_free_page(GFP_KERNEL);
	unsigned int i;
	int rc = 0;

	if (!buf)
		return -ENOMEM;
	sha256_init(&hash);
	for (i = 0; i < OC_BYTES; i += PAGE_SIZE) {
		unsigned int off = image ? (i + PAGE_SIZE) % OC_BYTES : i;
		struct bio *bio = bio_alloc(b, 1, (image ? REQ_OP_WRITE : REQ_OP_READ) |
					    REQ_NOMERGE | REQ_SYNC, GFP_KERNEL);

		if (!bio) {
			rc = -ENOMEM;
			break;
		}
		bio->bi_iter.bi_sector = off / 512;
		if (bio_add_page(bio, virt_to_page(buf), PAGE_SIZE, 0) != PAGE_SIZE) {
			bio_put(bio);
			rc = -EIO;
			break;
		}
		if (image) {
			memcpy(buf, image + off, PAGE_SIZE);
			WRITE_ONCE(oc_sector, OC_FIRST + off / 512);
			smp_store_release(&oc_outgoing, bio);
		}
		rc = submit_bio_wait(bio);
		smp_store_release(&oc_outgoing, NULL);
		bio_put(bio);
		if (rc)
			break;
		if (!image)
			sha256_update(&hash, buf, PAGE_SIZE);
		if (image && (off == OC_BYTES - PAGE_SIZE || !off)) {
			rc = blkdev_issue_flush(b);
			if (rc)
				break;
		}
	}
	if (!rc && !image)
		sha256_final(&hash, digest);
	free_page((unsigned long)buf);
	return rc;
}

static ssize_t oc_read(struct file *file, char __user *dst, size_t n, loff_t *pos)
{
	struct file *f;
	int rc;

	if (!capable(CAP_SYS_RAWIO))
		return -EPERM;
	guard(mutex)(&oc_lock);
	if (oc_spent)
		return -ESHUTDOWN;
	if (!oc_ready) {
		f = oc_open(false);
		if (IS_ERR(f))
			return PTR_ERR(f);
		rc = oc_io(file_bdev(f), NULL, oc_ticket.old);
		bdev_fput(f);
		if (rc)
			return rc;
		rc = get_random_bytes_wait(oc_ticket.nonce, 32);
		if (rc)
			return rc;
		oc_ready = true;
	}
	return simple_read_from_buffer(dst, n, pos, &oc_ticket, sizeof(oc_ticket));
}

static int oc_install(struct oc_bundle *pkg)
{
	struct crypto_sig *tfm;
	struct file *f;
	struct block_device *b;
	u8 digest[32], expected[32];
	int rc;

	if (memcmp(&pkg->ticket, &oc_ticket, sizeof(oc_ticket)) ||
	    memcmp(pkg->image, "ANDROID!", 8) || get_unaligned_le32(pkg->image + 36) != 2048 ||
	    get_unaligned_le32(pkg->image + 2048) != 0x58881688)
		return -EINVAL;
	tfm = crypto_alloc_sig("pkcs1(rsa,sha256)", 0, 0);
	if (IS_ERR(tfm))
		return PTR_ERR(tfm);
	sha256((u8 *)pkg, offsetof(struct oc_bundle, sig), digest);
	rc = crypto_sig_set_pubkey(tfm, oc_pub, sizeof(oc_pub));
	if (!rc)
		rc = crypto_sig_verify(tfm, pkg->sig, OC_SIG, digest, sizeof(digest));
	crypto_free_sig(tfm);
	if (rc)
		return -EKEYREJECTED;
	sha256(pkg->image, OC_BYTES, expected);
	if (!memcmp(expected, oc_ticket.old, 32))
		return -EALREADY;
	f = oc_open(true);
	if (IS_ERR(f))
		return PTR_ERR(f);
	b = file_bdev(f);
	rc = oc_io(b, NULL, digest);
	if (!rc && memcmp(digest, oc_ticket.old, 32))
		rc = -ESTALE;
	if (!rc) {
		oc_spent = true;
		rc = oc_io(b, pkg->image, NULL);
		invalidate_bdev(b);
		if (!rc)
			rc = oc_io(b, NULL, digest);
		if (!rc && memcmp(digest, expected, 32))
			rc = -EIO;
		pr_notice("octave-update: boot_a write/readback rc=%d; no reboot\n", rc);
	}
	bdev_fput(f);
	return rc;
}

static ssize_t oc_write(struct file *file, const char __user *src, size_t n, loff_t *pos)
{
	struct oc_bundle *pkg;
	int rc;

	if (!capable(CAP_SYS_RAWIO) || n != sizeof(*pkg))
		return -EPERM;
	guard(mutex)(&oc_lock);
	if (!oc_ready || oc_spent)
		return -ESHUTDOWN;
	pkg = vmemdup_user(src, n);
	if (IS_ERR(pkg))
		return PTR_ERR(pkg);
	rc = oc_install(pkg);
	kvfree(pkg);
	if (rc)
		return rc;
	return n;
}
static const struct file_operations oc_fops = {
	.owner = THIS_MODULE, .read = oc_read, .write = oc_write,
};
static struct miscdevice oc_misc = {
	.minor = MISC_DYNAMIC_MINOR, .name = "octave-update", .mode = 0600, .fops = &oc_fops,
};
static int __init oc_init(void)
{
	if (!of_machine_is_compatible("amzn,octave-prq"))
		return 0;
	return misc_register(&oc_misc);
}
late_initcall(oc_init);
