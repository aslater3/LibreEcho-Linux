#!/bin/bash
# Run only in an isolated ARM64 QEMU build, never a flash staging directory.
set -euo pipefail
here=$(realpath "$(dirname "$0")")
cd "${1:?prepared test directory}"
grep -qx 'CONFIG_LOCALVERSION="-octave-pcm-test-only"' out/.config
grep -qx 'CONFIG_INITRAMFS_SOURCE=""' out/.config
test ! -e octave.dtb && test ! -e src/.git || exit 1
mkdir -p src/sound/{octtest,mic}
cp "$here/../hdmio/"{silent-ring.h,contract.h,cutoff.h,virt-cutoff.c} src/sound/octtest/
cp "$here"/{tone.h,octave_pcm.h,octave_pcm.c,virt_fixture.c} src/sound/octtest/
cp "$here/../mic/octave_v209.h" src/sound/mic/
printf 'obj-y := octave_pcm.o virt_fixture.o virt-cutoff.o\n' > src/sound/octtest/Makefile
grep -qxF 'obj-y += octtest/' src/sound/Makefile || printf '\nobj-y += octtest/\n' >> src/sound/Makefile
export PATH=$PWD/tools/usr/bin:$PATH LD_LIBRARY_PATH=$PWD/tools/usr/lib/x86_64-linux-gnu
export ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-
export HOSTCFLAGS="-I$PWD/tools/usr/include -I$PWD/tools/usr/include/x86_64-linux-gnu" HOSTLDFLAGS="-L$PWD/tools/usr/lib/x86_64-linux-gnu"
make -s -C src O="$PWD/out" -j12 Image
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
mkdir "$work/dev"
"${ZIG:-zig}" cc -target aarch64-linux-musl -static -Os -Wall -Wextra -Werror "$here/virt_init.c" -o "$work/init"
(cd "$work" && printf 'dev\ninit\n' | cpio --quiet -o -H newc --owner=0:0 >rd)
export LD_LIBRARY_PATH="$PWD/qemu/usr/lib/x86_64-linux-gnu:$LD_LIBRARY_PATH"
python3 - "$work/rd" <<'PY'
import subprocess as sp, sys, time
from pathlib import Path
log=Path('duplex.log')
with log.open('wb') as f:
    proc=sp.Popen(['qemu/usr/bin/qemu-system-aarch64','-machine','virt','-cpu','cortex-a53',
        '-smp','4','-m','1017M','-nodefaults','-display','none','-nic','none','-serial','stdio',
        '-no-reboot','-kernel','out/arch/arm64/boot/Image','-initrd',sys.argv[1],
        '-device','virtio-rng-device'], stdout=f,stderr=sp.STDOUT)
    try:
        for _ in range(300):
            time.sleep(.1)
            text=log.read_text(errors='replace')
            if proc.poll() is not None or any(k in text for k in ('PASS OCTAVE','FAIL line','Kernel panic','Oops:')): break
    finally:
        if proc.poll() is None: proc.terminate()
        proc.wait(timeout=5)
print('\n'.join(text.splitlines()[-12:]))
if any(text.count(f'verified tone slot {s}') != 1 for s in range(1,5)):
    sys.exit('tone verification failed')
if text.count('OCTAVE cutoff PASS:') != 1 or 'OCTAVE coherent ring PASS: 3072 bytes pinned' not in text or 'PASS OCTAVE duplex virtual only' not in text or text.count('verified 2560 ordered frames')!=2 or any(k in text for k in ('WARNING: CPU','Oops:','Kernel panic','FAIL line')):
    sys.exit('duplex test failed')
PY