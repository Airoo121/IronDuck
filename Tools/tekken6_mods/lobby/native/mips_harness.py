"""Bounded MIPS2 CPU/ABI harness for standalone target components."""
from pathlib import Path
import ctypes as ct
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'pythonlibs'))
from unicorn import Uc, UC_ARCH_MIPS, UC_MODE_MIPS32, UC_MODE_LITTLE_ENDIAN
from unicorn.mips_const import (UC_MIPS_REG_A0, UC_MIPS_REG_A1, UC_MIPS_REG_A2,
    UC_MIPS_REG_A3, UC_MIPS_REG_T0, UC_MIPS_REG_T1, UC_MIPS_REG_T2,
    UC_MIPS_REG_V0, UC_MIPS_REG_SP, UC_MIPS_REG_RA, UC_MIPS_REG_PC,
    UC_MIPS_REG_GP, UC_MIPS_REG_FP, UC_MIPS_REG_S0, UC_MIPS_REG_S1,
    UC_MIPS_REG_S2, UC_MIPS_REG_S3, UC_MIPS_REG_S4, UC_MIPS_REG_S5,
    UC_MIPS_REG_S6, UC_MIPS_REG_S7)

class MipsModule:
    ARENA = 0x09000000
    STACK = 0x09FFF000
    RETURN = 0x08C6FFF0
    saved = [UC_MIPS_REG_S0, UC_MIPS_REG_S1, UC_MIPS_REG_S2, UC_MIPS_REG_S3,
             UC_MIPS_REG_S4, UC_MIPS_REG_S5, UC_MIPS_REG_S6, UC_MIPS_REG_S7,
             UC_MIPS_REG_GP, UC_MIPS_REG_FP]
    args = [UC_MIPS_REG_A0, UC_MIPS_REG_A1, UC_MIPS_REG_A2, UC_MIPS_REG_A3,
            UC_MIPS_REG_T0, UC_MIPS_REG_T1, UC_MIPS_REG_T2]

    def __init__(self, path):
        blob = Path(path).read_bytes()
        assert blob[:6] == b'\x7fELF\x01\x01'
        assert struct.unpack_from('<H', blob, 18)[0] == 8
        phoff, shoff, flags = struct.unpack_from('<3I', blob, 28)
        assert flags & 0xF0000000 == 0x10000000
        assert flags & 0xF000 == 0x1000
        phsize, phcount, shsize, shcount = struct.unpack_from('<4H', blob, 42)
        sections = [struct.unpack_from('<10I', blob, shoff + i * shsize) for i in range(shcount)]
        self.symbols = {}
        for section in sections:
            if section[1] != 2: continue
            strings = sections[section[6]]
            table = blob[strings[4]:strings[4] + strings[5]]
            for offset in range(section[4], section[4] + section[5], section[9]):
                name, value, size, info, other, index = struct.unpack_from('<IIIBBH', blob, offset)
                if name and index:
                    self.symbols[table[name:table.index(0, name)].decode()] = value
        self.uc = Uc(UC_ARCH_MIPS, UC_MODE_MIPS32 | UC_MODE_LITTLE_ENDIAN)
        self.uc.mem_map(0x08C60000, 0x40000)
        for index in range(phcount):
            kind, offset, address, physical, size, memory_size, permissions, alignment = struct.unpack_from('<8I', blob, phoff + index * phsize)
            if kind == 1:
                assert 0x08C60000 <= address and address + memory_size <= 0x08CA0000
                self.uc.mem_write(address, blob[offset:offset + size])
        self.uc.mem_map(self.ARENA, 0x20000)
        self.uc.mem_map(0x09FF0000, 0x10000)
        self.calls = 0

    @staticmethod
    def owner(argument):
        if argument is None: return None
        owner = getattr(argument, '_obj', argument)
        while getattr(owner, '_b_base_', None) is not None: owner = owner._b_base_
        pointer = ct.cast(argument, ct.c_void_p).value
        return owner, ct.addressof(owner), ct.sizeof(owner), pointer

    def call(self, name, signature, *arguments, eabi=False):
        result_type, types = signature
        assert len(arguments) == len(types)
        owners, pointers = {}, {}
        for index, (argument, kind) in enumerate(zip(arguments, types)):
            if kind is ct.c_void_p:
                parsed = self.owner(argument)
                if parsed:
                    owner, base, size, pointer = parsed
                    owners.setdefault(base, {'object': owner, 'size': size})
                    pointers[index] = base, pointer - base
                else: pointers[index] = None
        self.uc.mem_write(self.ARENA, b'\xA5' * 0x20000)
        next_address = self.ARENA + 64
        for base, item in owners.items():
            item['address'] = next_address
            self.uc.mem_write(next_address, ct.string_at(base, item['size']))
            next_address += ((item['size'] + 15) & ~15) + 128
        assert next_address < self.ARENA + 0x20000
        values = []
        for index, (argument, kind) in enumerate(zip(arguments, types)):
            if kind is ct.c_void_p:
                pointer = pointers[index]
                values.append(0 if pointer is None else owners[pointer[0]]['address'] + pointer[1])
            else: values.append(int(getattr(argument, 'value', argument)) & 0xFFFFFFFF)
        self.uc.mem_write(self.STACK - 0x8000, bytes(0x8000))
        self.uc.reg_write(UC_MIPS_REG_SP, self.STACK)
        self.uc.reg_write(UC_MIPS_REG_RA, self.RETURN)
        for index, register in enumerate(self.saved): self.uc.reg_write(register, 0x11110000 + index * 0x101)
        for index, register in enumerate(self.args):
            self.uc.reg_write(register, values[index] if index < len(values) and (index < 4 or eabi) else 0xBADC0DE)
        if not eabi:
            for index in range(4, len(values)):
                self.uc.mem_write(self.STACK + 16 + (index - 4) * 4, struct.pack('<I', values[index]))
        self.uc.emu_start(self.symbols[name], self.RETURN, timeout=5000000, count=1000000)
        assert self.uc.reg_read(UC_MIPS_REG_PC) == self.RETURN, (name, 'function did not complete')
        assert self.uc.reg_read(UC_MIPS_REG_SP) == self.STACK, (name, 'stack not restored')
        for index, register in enumerate(self.saved):
            assert self.uc.reg_read(register) == 0x11110000 + index * 0x101, (name, 'callee-saved register')
        for base, item in owners.items():
            address, size = item['address'], item['size']
            assert bytes(self.uc.mem_read(address - 32, 32)) == b'\xA5' * 32, (name, 'leading guard')
            assert bytes(self.uc.mem_read(address + size, 32)) == b'\xA5' * 32, (name, 'trailing guard')
            ct.memmove(base, bytes(self.uc.mem_read(address, size)), size)
        self.calls += 1
        result = self.uc.reg_read(UC_MIPS_REG_V0)
        return result - 0x100000000 if result_type is ct.c_int32 and result >= 0x80000000 else result
