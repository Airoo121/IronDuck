"""Build freestanding target components; this script never patches an ISO."""
from pathlib import Path
import hashlib
import json
import os
import shutil
import subprocess

here = Path(__file__).resolve().parent
zig = os.environ.get('ZIG') or shutil.which('zig')  # 0.12.0
linker = os.environ.get('LLD') or shutil.which('ld.lld')
# Zig appends CPU features after Clang's driver options. Explicitly enabling
# noabicalls here prevents its default CPU feature set overriding -mno-abicalls.
flags = ['cc', '-target', 'mipsel-freestanding', '-mcpu=mips2+noabicalls', '-msoft-float',
         '-mno-abicalls', '-fno-pic', '-G0', '-ffreestanding', '-fno-builtin',
         '-fno-stack-protector', '-fno-unwind-tables', '-fno-asynchronous-unwind-tables',
         '-Os', '-Wall', '-Wextra', '-Werror']
for stem in ('protocol', 'transport', 'queue_guard', 'migration_gate', 'control_channel','group_observation',
             'runtime','runtime_test_ports','native_ownership','native_probe','native_connection','native_quiescence',
             'native_return','native_membership','native_lifecycle_probe','native_initial_return','native_adapter'):
    subprocess.run([str(zig), *flags, '-c', str(here / f'{stem}.c'),
                    '-o', str(here / f'{stem}-mips.o')], check=True)
for stem in ('network_abi', 'queue_hooks', 'migration_hooks','probe_abi','lifecycle_probe_abi','adapter_abi'):
    subprocess.run([str(zig), 'cc', '-target', 'mipsel-freestanding', '-mcpu=mips2+noabicalls',
                    '-msoft-float', '-mno-abicalls', '-fno-pic', '-c', str(here / f'{stem}.S'),
                    '-o', str(here / f'{stem}-mips.o')], check=True)
for stem, objects in (('protocol', ['protocol-mips.o']),
                      ('transport', ['transport-mips.o', 'network_abi-mips.o', 'queue_guard-mips.o']),
                      ('queue_guard', ['queue_guard-mips.o','queue_hooks-mips.o']),
                      ('migration_gate', ['migration_gate-mips.o','migration_hooks-mips.o']),
                      ('control_channel', ['control_channel-mips.o','protocol-mips.o',
                                           'transport-mips.o','queue_guard-mips.o','network_abi-mips.o']),
                      ('group_observation',['group_observation-mips.o']),
                      ('runtime',['runtime-mips.o','runtime_test_ports-mips.o','protocol-mips.o']),
                      ('native_ownership',['native_ownership-mips.o','group_observation-mips.o']),
                      ('native_probe',['native_probe-mips.o','native_ownership-mips.o',
                                        'group_observation-mips.o','probe_abi-mips.o']),
                      ('native_connection',['native_connection-mips.o','group_observation-mips.o',
                                             'migration_gate-mips.o']),
                      ('native_quiescence',['native_quiescence-mips.o','native_ownership-mips.o',
                                            'group_observation-mips.o','migration_gate-mips.o']),
                      ('native_return',['native_return-mips.o','migration_gate-mips.o']),
                      ('native_membership',['native_membership-mips.o','group_observation-mips.o']),
                      ('native_lifecycle_probe',['native_lifecycle_probe-mips.o','native_membership-mips.o',
                          'group_observation-mips.o','native_probe-mips.o','native_ownership-mips.o',
                          'probe_abi-mips.o','lifecycle_probe_abi-mips.o']),
                      ('native_initial_return',['native_initial_return-mips.o','group_observation-mips.o',
                          'migration_gate-mips.o','native_ownership-mips.o']),
                      ('native_adapter',['native_adapter-mips.o','runtime-mips.o','protocol-mips.o',
                          'control_channel-mips.o','transport-mips.o','queue_guard-mips.o','network_abi-mips.o',
                          'native_ownership-mips.o','native_membership-mips.o','group_observation-mips.o',
                          'native_connection-mips.o','native_quiescence-mips.o','migration_gate-mips.o',
                          'native_return-mips.o','native_initial_return-mips.o',
                          'adapter_abi-mips.o','queue_hooks-mips.o','migration_hooks-mips.o'])):
    subprocess.run([str(linker), '-m', 'elf32ltsmip', '--build-id=none',
                    '-T', str(here / f'{stem}.ld'), '-o', str(here / f'{stem}-mips.elf'),
                    *(str(here / obj) for obj in objects)], check=True)
report = {'purpose': 'Standalone MIPS components; ISO packaging and hook installation are separate operations',
          'processor': 'MIPS2 little endian; O32 C functions with explicit EABI32 network bridges',
          'files': {path.name: hashlib.sha256(path.read_bytes()).hexdigest()
                    for path in sorted(here.glob('*-mips.elf'))}, 'iso_modified': False}
(here / 'target-build.json').write_text(json.dumps(report, indent=2) + '\n')
print(json.dumps(report, indent=2))
