"""Run the coordinator's linked MIPS/O32 code through the host fault scenarios.

Only the CPU/ABI are emulated here. PSP networking and Tekken adapters are not.
"""
from pathlib import Path
import ast
import ctypes as ct
import hashlib
import json
import struct
import sys
import unittest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1] / 'pythonlibs'))
from unicorn import Uc, UC_ARCH_MIPS, UC_MODE_MIPS32, UC_MODE_LITTLE_ENDIAN
from unicorn.mips_const import (UC_MIPS_REG_A0, UC_MIPS_REG_A1, UC_MIPS_REG_A2,
    UC_MIPS_REG_A3, UC_MIPS_REG_V0, UC_MIPS_REG_SP, UC_MIPS_REG_RA, UC_MIPS_REG_PC,
    UC_MIPS_REG_GP, UC_MIPS_REG_FP, UC_MIPS_REG_S0, UC_MIPS_REG_S1,
    UC_MIPS_REG_S2, UC_MIPS_REG_S3, UC_MIPS_REG_S4, UC_MIPS_REG_S5,
    UC_MIPS_REG_S6, UC_MIPS_REG_S7)

blob = (HERE / 'protocol-mips.elf').read_bytes()
assert blob[:6] == b'\x7fELF\x01\x01'
assert struct.unpack_from('<H', blob, 18)[0] == 8
phoff, shoff, flags = struct.unpack_from('<3I', blob, 28)
assert flags & 0xF0000000 == 0x10000000, 'MIPS2 required'
assert flags & 0xF000 == 0x1000, 'O32 required'
phsize, phcount, shsize, shcount = struct.unpack_from('<4H', blob, 42)
sections = [struct.unpack_from('<10I', blob, shoff + i * shsize) for i in range(shcount)]
symbols = {}
for section in sections:
    if section[1] != 2:
        continue
    strings = sections[section[6]]
    table = blob[strings[4]:strings[4] + strings[5]]
    for offset in range(section[4], section[4] + section[5], section[9]):
        name, value, size, info, other, index = struct.unpack_from('<IIIBBH', blob, offset)
        if name and index and info & 15 == 2:
            symbols[table[name:table.index(0, name)].decode()] = value

uc = Uc(UC_ARCH_MIPS, UC_MODE_MIPS32 | UC_MODE_LITTLE_ENDIAN)
uc.mem_map(0x08C60000, 0x20000)
for index in range(phcount):
    kind, offset, address, physical, size, memory_size, permissions, alignment = struct.unpack_from('<8I', blob, phoff + index * phsize)
    if kind == 1:
        assert 0x08C60000 <= address and address + memory_size <= 0x08C80000
        uc.mem_write(address, blob[offset:offset + size])
uc.mem_map(0x09000000, 0x20000)
uc.mem_map(0x09FF0000, 0x10000)
RETURN = 0x08C6FFF0
STACK = 0x09FFF000
ARENA = 0x09000000
preserved = [UC_MIPS_REG_S0, UC_MIPS_REG_S1, UC_MIPS_REG_S2, UC_MIPS_REG_S3,
             UC_MIPS_REG_S4, UC_MIPS_REG_S5, UC_MIPS_REG_S6, UC_MIPS_REG_S7,
             UC_MIPS_REG_GP, UC_MIPS_REG_FP]

def owner_pointer(argument):
    if argument is None:
        return None
    owner = getattr(argument, '_obj', argument)
    while getattr(owner, '_b_base_', None) is not None:
        owner = owner._b_base_
    pointer = ct.cast(argument, ct.c_void_p).value
    return owner, ct.addressof(owner), ct.sizeof(owner), pointer

class Function:
    def __init__(self, name):
        self.name, self.restype, self.argtypes = name, ct.c_uint32, []

    def __call__(self, *arguments):
        assert len(arguments) == len(self.argtypes), self.name
        owners = {}
        pointer_arguments = {}
        for index, (argument, kind) in enumerate(zip(arguments, self.argtypes)):
            if kind is ct.c_void_p:
                parsed = owner_pointer(argument)
                if parsed:
                    owner, base, size, pointer = parsed
                    owners.setdefault(base, {'object': owner, 'size': size})
                    pointer_arguments[index] = base, pointer - base
                else:
                    pointer_arguments[index] = None
        uc.mem_write(ARENA, b'\xA5' * 0x20000)
        next_address = ARENA + 64
        for base, item in owners.items():
            item['address'] = next_address
            uc.mem_write(next_address, ct.string_at(base, item['size']))
            next_address += ((item['size'] + 15) & ~15) + 128
        assert next_address < ARENA + 0x20000
        values = []
        for index, (argument, kind) in enumerate(zip(arguments, self.argtypes)):
            if kind is ct.c_void_p:
                parsed = pointer_arguments[index]
                values.append(0 if parsed is None else owners[parsed[0]]['address'] + parsed[1])
            else:
                values.append(int(getattr(argument, 'value', argument)) & 0xFFFFFFFF)
        uc.mem_write(STACK - 0x8000, bytes(0x8000))
        uc.reg_write(UC_MIPS_REG_SP, STACK)
        uc.reg_write(UC_MIPS_REG_RA, RETURN)
        for index, register in enumerate(preserved):
            uc.reg_write(register, 0x11110000 + index * 0x101)
        for index, register in enumerate((UC_MIPS_REG_A0, UC_MIPS_REG_A1, UC_MIPS_REG_A2, UC_MIPS_REG_A3)):
            uc.reg_write(register, values[index] if index < len(values) else 0)
        for index in range(4, len(values)):
            uc.mem_write(STACK + 16 + (index - 4) * 4, struct.pack('<I', values[index]))
        uc.emu_start(symbols[self.name], RETURN, timeout=5000000, count=1000000)
        assert uc.reg_read(UC_MIPS_REG_PC) == RETURN, (self.name, 'function did not complete')
        assert uc.reg_read(UC_MIPS_REG_SP) == STACK, (self.name, 'stack not restored')
        for index, register in enumerate(preserved):
            assert uc.reg_read(register) == 0x11110000 + index * 0x101, (self.name, 'callee-saved register changed')
        for base, item in owners.items():
            address, size = item['address'], item['size']
            assert bytes(uc.mem_read(address - 32, 32)) == b'\xA5' * 32, (self.name, 'leading guard')
            assert bytes(uc.mem_read(address + size, 32)) == b'\xA5' * 32, (self.name, 'trailing guard')
            ct.memmove(base, bytes(uc.mem_read(address, size)), size)
        result = uc.reg_read(UC_MIPS_REG_V0)
        return result - 0x100000000 if self.restype is ct.c_int32 and result >= 0x80000000 else result

class MipsLibrary:
    def __init__(self):
        self.functions = {}
    def __getattr__(self, name):
        if name not in symbols:
            raise AttributeError(name)
        return self.functions.setdefault(name, Function(name))

source = HERE / 'test_protocol_native.py'
tree = ast.parse(source.read_text())
nodes = [node for node in tree.body if not (isinstance(node, ast.Assign)
          and any(isinstance(target, ast.Name) and target.id == 'LIB' for target in node.targets))]
environment = {'__file__': str(source), '__name__': 'mips_protocol_tests', 'LIB': MipsLibrary()}
exec(compile(ast.Module(body=nodes, type_ignores=[]), str(source), 'exec'), environment)
suite = unittest.TestSuite()
for name in ('NativeScenarios', 'NativeSpecific'):
    suite.addTests(unittest.defaultTestLoader.loadTestsFromTestCase(environment[name]))
result = unittest.TextTestRunner(verbosity=2).run(suite)
report = {'scope': 'Actual linked MIPS2/O32 coordinator code in Unicorn CPU emulator; no PSP networking/Tekken integration',
          'tests_run': result.testsRun, 'failures': len(result.failures), 'errors': len(result.errors),
          'callee_saved_register_and_stack_checks': True, 'per_argument_memory_guards': True,
          'elf_sha256': hashlib.sha256(blob).hexdigest(), 'context_bytes': 5888,
          'not_validated': ['native game hooks', 'standard PPSSPP relay transport', 'PC/Android private matches',
                            'rematches/return in game', 'third-client noninterruption']}
(HERE / 'protocol-mips-test-report.json').write_text(json.dumps(report, indent=2) + '\n')
raise SystemExit(0 if result.wasSuccessful() else 1)
