# SPDX-License-Identifier: GPL-2.0-only
import os,hashlib,subprocess as sp,time,tempfile,zlib,re,sys
from pathlib import Path as P
# Only run in a trusted local build directory, never on a device.
if not __debug__ or len(sys.argv)!=6: sys.exit('usage: exercise.py BUILD OLD_IMAGE GPT_SOURCE PRIVATE_KEY EXPECTED_NEW_SHA256')
build, prior, source, key = map(lambda v:P(v).resolve(), sys.argv[1:5])
if not prior.is_file() or not source.is_file() or not key.is_file(): sys.exit('regular files required')
os.chdir(build)
os.environ['LD_LIBRARY_PATH']=':'.join(str(P(x+'usr/lib/x86_64-linux-gnu').resolve()) for x in ('qemu/','tools/'))
os.umask(0o077)
script=b'''#!/bin/sh
B=/bin/busybox
export PATH=/bin:/sbin
$B mount -t devtmpfs devtmpfs /dev
exec </dev/null >/dev/ttyAMA0 2>&1
set -e
$B mount -t proc proc /proc
$B mount -t sysfs sysfs /sys
$B sleep 2
$B ls /dev/mmcblk0p10 /dev/vda /dev/octave-update
u=/sbin/octave-update
echo OCREADY
if $B dd if=/dev/zero of=/dev/mmcblk0p10 bs=4096 count=1 oflag=direct; then echo RAWFAIL; exit 1; fi
if $B dd if=/dev/zero of=/dev/mmcblk0p11 bs=4096 count=1 oflag=direct; then echo RAWFAIL; exit 1; fi
T=$($u ticket)
echo OCTICKET:$T
$B sleep 6
$B head -c 16777680 /dev/vda >/tmp/pkg
$B head -c 80 /tmp/pkg >/tmp/bad
$u install-boot-a /tmp/bad && exit 1 || [ $? = 3 ]
echo SHORT-REFUSED
$B cp /tmp/pkg /tmp/bad
$B dd if=/dev/zero of=/tmp/bad bs=1 seek=48 count=32 conv=notrunc
$u install-boot-a /tmp/bad && exit 1 || [ $? = 6 ]
echo STALE-REFUSED
$B cp /tmp/pkg /tmp/bad
$B dd if=/dev/zero of=/tmp/bad bs=1 seek=16 count=32 conv=notrunc
$u install-boot-a /tmp/bad && exit 1 || [ $? = 6 ]
echo NONCE-REFUSED
$B cp /tmp/pkg /tmp/bad
printf X | $B dd of=/tmp/bad bs=1 seek=16000000 conv=notrunc
if $u install-boot-a /tmp/bad; then echo BADFAIL; exit 1; fi
echo BADSIG-REFUSED
$u install-boot-a /tmp/pkg
if $u install-boot-a /tmp/pkg; then echo REPLAYFAIL; exit 1; fi
echo OCSUCCESS
while :;do $B sleep 30;done
'''
old=prior.read_bytes()
name='octave-usb-v14-id.img'
new=P(name).read_bytes()
assert hashlib.sha256(new).hexdigest()==sys.argv[5] and len(new)==len(old)==16777216 and old!=new
k=zlib.decompress(new[2560:],31)
init=P('init').read_bytes()
assert k.count(init)==1 and len(script)<len(init)
start=84992*512
end=start+len(old)
sha=lambda buf: hashlib.sha256(buf).hexdigest()
with tempfile.TemporaryDirectory(dir=os.environ['TMPDIR']) as tmp:
 d=P(tmp);card=d/'card';mail=d/'mail';kern=d/'kernel';dt=d/'virt.dtb'
 kern.write_bytes(k.replace(init,script.ljust(len(init),b' ')))
 dt.write_bytes(P('virt.dtb').read_bytes())
 sp.run(['tools/usr/bin/fdtput','-t','s',dt,'/','compatible','linux,dummy-virt','amzn,octave-prq'],check=True)
 with card.open('xb') as f,source.open('rb') as orig:
  size=15273600*512;f.truncate(size)
  for off,n in [(0,34*512),(size-33*512,33*512)]:
   orig.seek(off);f.seek(off);f.write(orig.read(n))
  f.seek(start);f.write(old);f.write(os.urandom(len(old)))
 def others():
  h=hashlib.sha256()
  with card.open('rb') as f:
   h.update(f.read(start));f.seek(end)
   while block:=f.read(4194304):h.update(block)
  return h.digest()
 pre=others();mail.write_bytes(bytes(16777728));log=P('exercise.log')
 with log.open('wb') as out:
  q=sp.Popen(['qemu/usr/bin/qemu-system-aarch64','-machine','virt','-cpu','cortex-a53','-m','1017M','-smp','4','-nodefaults','-display','none','-nic','none','-serial','stdio','-no-reboot','-device','virtio-rng-device','-kernel',kern,'-dtb',dt,'-device','sdhci-pci','-drive',f'if=none,id=disk,file={card},format=raw','-device','emmc,drive=disk','-drive',f'if=none,id=box,file={mail},format=raw,cache=none,readonly=on','-device','virtio-blk-device,drive=box'],stdout=out,stderr=sp.STDOUT)
  sent=False
  try:
   for i in range(900):
    time.sleep(.1);text=log.read_text(errors='replace');m=re.search('OCTICKET:([0-9a-f]{160})',text)
    if q.poll()!=None or any(s in text for s in ('OCSUCCESS','Kernel panic','Oops:','RAWFAIL','BADFAIL','REPLAYFAIL')):break
    if m and not sent:
     sp.run([sys.executable,P(__file__).resolve().with_name('sign.py'),'--key',key,'--old',sha(old),'--new',sha(new),'--ticket',m[1],'--image',name,'--output',d/'pkg'],check=True,env={k:v for k,v in os.environ.items() if k!='LD_LIBRARY_PATH'})
     with mail.open('r+b') as f:f.write((d/'pkg').read_bytes());f.flush();os.fsync(f.fileno())
     sent=True
  finally:
   if q.poll() is None:q.terminate()
   q.wait(timeout=8)
 print('\n'.join(l[:165] for l in text.splitlines() if 'OCTICKET' not in l)[-1200:])
 with card.open('rb') as f:f.seek(start);assert f.read(len(new))==new
 assert all(x+'-REFUSED' in text for x in ['SHORT','STALE','NONCE'])
 assert pre==others() and sent and 'OCSUCCESS' in text and 'BADSIG-REFUSED' in text and 'write/readback rc=0' in text and 'WARNING: CPU' not in text
 assert 'Key was rejected' in text and 'ticket: Cannot send after socket shutdown' in text
 assert all("error writing '/dev/mmcblk0p%d': I/O error" % i in text for i in [10,11])
 print('Non-boot_a SHA256 before and after:',pre.hex())
 print('PASS test-only init and virtual DT: signed boot_a exact, all outside bytes preserved, replay refused')