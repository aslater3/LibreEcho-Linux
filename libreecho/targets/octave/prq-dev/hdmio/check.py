#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Offline host tests and isolated ARM64 object compile; no Kbuild writes."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

here = Path(__file__).resolve().parent
out = Path(os.environ['OCTAVE_KERNEL_OUT']).resolve()
tools = Path(os.environ['OCTAVE_TOOLS']).resolve()
env = os.environ.copy()
env['PATH'] = str(tools / 'usr/bin') + ':' + env['PATH']
env['LD_LIBRARY_PATH'] = str(tools / 'usr/lib/x86_64-linux-gnu')

def run(args, **kwargs):
    print('+', shlex.join(map(str, args)), flush=True)
    subprocess.run(list(map(str, args)), check=True, **kwargs)

# All generated files stay under the authorized diagnostic directory.
with tempfile.TemporaryDirectory(prefix='.check-', dir=here) as tmp:
    tmp = Path(tmp)
    run(['gcc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
         '-o', tmp / 'test', here / 'test-contract.c'])
    run([tmp / 'test'])
    run(['gcc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
         '-fno-sanitize-recover=all', '-o', tmp / 'clock-test', here / 'test-clock.c'])
    run([tmp / 'clock-test'])
    run(['gcc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
         '-fno-sanitize-recover=all', '-o', tmp / 'trial-test', here / 'test-trial.c'])
    run([tmp / 'trial-test'])
    run(['gcc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
         '-fno-sanitize-recover=all', '-o', tmp / 'stop-test', here / 'test-stop.c'])
    run([tmp / 'stop-test'])
    run(['gcc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
         '-fno-sanitize-recover=all', '-o', tmp / 'watch-test', here / 'test-watch.c'])
    run([tmp / 'watch-test'])
    run(['gcc', '-Wall', '-Wextra', '-Werror', '-fsanitize=undefined',
         '-fno-sanitize-recover=all', '-o', tmp / 'pad-test', here / 'test-padclock.c'])
    run([tmp / 'pad-test'])
    run(['gcc', '-Wall', '-Wextra', '-Werror', '-fsanitize=undefined',
         '-fno-sanitize-recover=all', '-o', tmp / 'serial-test', here / 'test-serial.c'])
    run([tmp / 'serial-test'])
    run(['gcc', '-Wall', '-Wextra', '-Werror', '-fsanitize=undefined',
         '-fno-sanitize-recover=all', '-o', tmp / 'sgen-test', here / 'test-sgen.c'])
    run(['timeout', '5', tmp / 'sgen-test'])
    run(['gcc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
         '-fno-sanitize-recover=all', '-o', tmp / 'route-test', here / 'test-route.c'])
    run([tmp / 'route-test'])
    run(['gcc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
         '-fno-sanitize-recover=all', '-o', tmp / 'i2s64-test', here / 'test-i2s64.c'])
    run([tmp / 'i2s64-test'])
    run(['gcc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
         '-fno-sanitize-recover=all', '-o', tmp / 'wide-test', here / 'test-wide.c'])
    run([tmp / 'wide-test'])
    # Reuse the real generated kernel command, relocating every output and
    # replacing only source/object identity. Never invoke make in shared trees.
    record = out / 'certs/.system_keyring.o.cmd'
    cmd = record.read_text().splitlines()[0].split(' := ', 1)[1].split(';', 1)[0]
    args = shlex.split(cmd)
    clean = []
    skip = False
    for arg in args:
        if skip:
            skip = False
            continue
        if arg == '-o':
            skip = True
            continue
        if arg.startswith('-Wp,-MMD,') or arg.startswith('-DKBUILD_'):
            continue
        if arg.endswith('/certs/system_keyring.c'):
            continue
        clean.append(arg)
    clean += ['-DMODULE', '-DKBUILD_MODNAME="octave_hdmio"',
              '-DKBUILD_BASENAME="octave_hdmio"', '-Werror',
              '-o', str(tmp / 'octave-hdmio.o'), str(here / 'octave-hdmio.c')]
    run(clean, cwd=out, env=env)
    run(clean[:-2] + [str(tmp / 'shutdown.o'), str(here / 'shutdown.c')], cwd=out, env=env)
    run(clean[:-2] + [str(tmp / 'watch.o'), str(here / 'watch.c')], cwd=out, env=env)
    run(clean[:-2] + [str(tmp / 'i2s64.o'), str(here / 'i2s64.c')], cwd=out, env=env)
    audit = tmp / 'clock-audit.o'
    builtin = [arg for arg in clean[:-2] if arg != '-DMODULE']
    run(builtin + [str(audit), str(here / 'clock-audit.c')], cwd=out, env=env)
    nm = tools / 'usr/bin/aarch64-linux-gnu-nm'
    symbols = subprocess.check_output([nm, '-u', audit], env=env, text=True)
    imports = {line.split()[-1] for line in symbols.splitlines()}
    required = {'clk_get_parent', 'clk_get_rate', 'clk_is_match', 'clk_put',
                'of_clk_get_by_name', 'of_device_is_available',
                'of_device_is_compatible', 'of_find_node_opts_by_path',
                'of_machine_compatible_match', 'of_property_match_string', '_printk'}
    if not required <= imports or imports - required - {'__stack_chk_fail', 'of_node_put'}:
        raise RuntimeError(f'unexpected snapshot dependencies: {sorted(imports)}')
    sections = subprocess.check_output([tools / 'usr/bin/aarch64-linux-gnu-readelf',
                                        '-SW', audit], env=env, text=True)
    if '.initcall7.init' not in sections:
        raise RuntimeError('missing late initcall')
    print('PASS built-in snapshot: late initcall and read-only dependency allowlist')
    run([tools / 'usr/bin/aarch64-linux-gnu-readelf', '-h', tmp / 'octave-hdmio.o'], env=env)
    run([tools / 'usr/bin/aarch64-linux-gnu-nm', '-u', tmp / 'octave-hdmio.o'], env=env)
print('PASS: sanitized host contract and ARM64 kernel object; NOT module link or hardware evidence')
