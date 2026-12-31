# OCTAVE PRQ development boot updates

This optional build adds a signed, one-shot `boot_a` writer to a disposable
PRQ kernel that already has the userdata-only MMC filter. It is not a network
daemon, product OTA, verified boot or A/B rollback system. It does not change
ADB, grant a shell or reboot. Never distribute the host signing key. Keep ADB
on an isolated trusted development network; it provides privileged access.
The first install still needs a working bootloader connection. An older
userdata-only kernel cannot install this feature into itself.

## Build inputs

Use `python3 stage.py /path/to/disposable/kernel public.der` once before
building. Supply a dedicated offline RSA-3072 public key in PKCS#1 DER format
(`openssl rsa -in PRIVATE -RSAPublicKey_out -outform DER -out public.der`).
Build in the key, not the private PEM. Require built-in crypto_sig,
RSA PKCS#1 v1.5 SHA-256, 4 KiB pages, built-in MMC block and misc devices.
Cross-build `apply.c` as static aarch64-linux-musl, install as
`/sbin/octave-update` in the initramfs, and rebuild both ramdisks and the DT
initrd-end. Retain the same offline signing authority in successor builds or
perform an explicitly reviewed rotation. Do not sign user-supplied digests or
network paths automatically.

## Operator contract (not authorization)

1. Confirm target, current boot, exact padded image backup, second slot,
   board, healthy storage, power and **working USB recovery**. Verify the
   approved candidate independently, including the embedded public key,
   expected DT, init, root, register guards and write policy. Stop all media
   activity and keep the amp off. Obtain explicit operation approval.
2. Through the guarded device tool request `/sbin/octave-update ticket`.
   The 80-byte hex ticket contains the fixed target tag, a fresh kernel RNG
   challenge and SHA-256 of the installed 16 MiB boot partition. Independently
   reconcile the latter with the known-good local backup. Never sign a
   challenge from an unidentified endpoint.
3. On the trusted host, `python3 sign.py --key PRIVATE --ticket HEX --old OLD_SHA256 --new APPROVED_SHA256 --image IMAGE --output BUNDLE`.
   The signature covers the exact ticket and every byte of the padded image.
   The signer checks basic format and hashes, not whether the kernel is safe.
4. Stage the complete signed file to RAM and verify its hash before invoking
   `/sbin/octave-update install-boot-a RAM_FILE` once through the guarded
   Tier 3 path. Do not stream over the network into a block device. The kernel
   checks the signature over a private copy, rechecks existing bytes, allows
   only its own single-page requests and verifies a fresh full readback.
   A successful write consumes the session, as does a failed write attempt
   once media I/O starts. There is no raw-write mode or automatic reboot.
5. Check the kernel result, independently verify both slots, clean RAM staging,
   quiesce storage and obtain separate restart clearance. Verify the new build
   and health after boot. If disconnected or any result is uncertain, do not
   retry or reboot blindly. Verify the slot first; use the preserved recovery
   path and exact prior boot image if necessary.

**Power loss during an in-place update can make boot_a unbootable.** Header-last
ordering does not make the operation atomic. There is no automatic boot_b
switch. A ticket is valid until the boot changes or an install consumes it;
there is no clock expiry or version counter. Keep signed bundles private.
No support is claimed for other partition geometries or production devices.
