# SPDX-License-Identifier: GPL-2.0-only
"""Offline only. Sign one explicitly approved boot_a transition; never deploy."""
import argparse, hashlib, os, subprocess, struct, pathlib
P = pathlib.Path
ap = argparse.ArgumentParser()
for k in ('key','ticket','old','new','image','output'):
    ap.add_argument('--'+k,required=True)
a=ap.parse_args()
os.umask(0o077)
t=bytes.fromhex(a.ticket)
x=P(a.image).read_bytes()
if len(t)!=80 or t[:16]!=b'OCTAVE-boot_a-1\0' or t[48:].hex()!=a.old or not any(t[16:48]):
    ap.error('invalid ticket or wrong installed image')
if len(x)!=16777216 or hashlib.sha256(x).hexdigest()!=a.new or a.new==a.old:
    ap.error('wrong image length, digest or unchanged image')
if x[:8]!=b'ANDROID!' or struct.unpack_from('<I',x,36)[0]!=2048 or x[2048:2052]!=bytes.fromhex('88168858'):
    ap.error('not a PRQ boot package')
if P(a.key).stat().st_mode & 0o077:
    ap.error('signing key must be private')
sig=subprocess.check_output(['openssl','dgst','-sha256','-sign',a.key],input=t+x)
if len(sig)!=384: ap.error('wrong key size')
with P(a.output).open('xb') as f: f.write(t+x+sig)
print('signed bundle sha256',hashlib.sha256(t+x+sig).hexdigest())
