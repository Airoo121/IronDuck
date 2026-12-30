"""Native pool generation tracking on compiled MIPS code; not game integration."""
from pathlib import Path
import ctypes as ct
import hashlib
import json
import struct
import unittest
from mips_harness import MipsModule
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import (UC_MIPS_REG_AT, UC_MIPS_REG_V0, UC_MIPS_REG_V1,
    UC_MIPS_REG_A0, UC_MIPS_REG_A1, UC_MIPS_REG_A2, UC_MIPS_REG_A3,
    UC_MIPS_REG_T0, UC_MIPS_REG_T1, UC_MIPS_REG_T2, UC_MIPS_REG_T3,
    UC_MIPS_REG_T4, UC_MIPS_REG_T5, UC_MIPS_REG_T6, UC_MIPS_REG_T7,
    UC_MIPS_REG_T8, UC_MIPS_REG_T9, UC_MIPS_REG_RA, UC_MIPS_REG_SP,
    UC_MIPS_REG_S1, UC_MIPS_REG_HI, UC_MIPS_REG_LO, UC_MIPS_REG_PC)

HERE = Path(__file__).resolve().parent
POOL = 0x09100000
U, I = ct.c_uint32, ct.c_int32

class QueueGuardTest(unittest.TestCase):
    def setUp(self):
        self.m = MipsModule(getattr(self,'module_path',HERE/'queue_guard-mips.elf'))
        self.m.uc.mem_map(POOL, 0x3000)
        self.m.uc.mem_write(POOL, b'\xA5'*0x3000)
        self.assertEqual(self.call('bind', POOL), 0)

    def call(self, name, *args):
        signed = name in ('bind', 'advance', 'record', 'error','drain')
        return self.m.call('t6_queue_'+name, (I if signed else U, [U]*len(args)), *args)

    def node(self, index): return POOL+0xF8+index*0x4C
    def state(self, index):
        return struct.unpack('<I', self.m.uc.mem_read(self.node(index)+8, 4))[0]

    def test_all_sixty_slots_birth_reuse_and_bounds(self):
        for i in range(60):
            node=self.node(i)
            self.assertEqual(self.call('record',node),0)
            self.assertEqual(self.call('admit',node),1)
        self.assertEqual(self.call('advance'),0)
        for i in range(60):
            node=self.node(i)
            self.assertEqual(self.call('admit',node),0)
            self.assertEqual(self.state(i),4)
            self.assertEqual(self.call('record',node),0)
            self.assertEqual(self.call('admit',node),1)
        self.assertEqual(bytes(self.m.uc.mem_read(POOL,8)),b'\xA5'*8)
        self.assertEqual(bytes(self.m.uc.mem_read(POOL+0x23A8,32)),b'\xA5'*32)

    def test_unknown_old_nodes_cancel_without_freeing(self):
        node=self.node(3)
        self.assertEqual(self.call('admit',node),0)
        self.assertEqual(self.state(3),4)
        self.assertEqual(bytes(self.m.uc.mem_read(node+12,16)),b'\xA5'*16)

    def test_packet_built_before_transition_cannot_get_new_stamp(self):
        self.assertEqual(self.call('packet_current'),0)
        self.assertEqual(self.call('begin_packet'),1)
        self.assertEqual(self.call('packet_current'),1)
        self.call('advance')
        self.assertEqual(self.call('packet_current'),0)
        self.assertEqual(self.call('begin_packet'),2)
        self.assertEqual(self.call('packet_current'),1)

    def test_rebinding_discards_births_and_packet_state(self):
        self.call('record',self.node(0));self.call('begin_packet')
        self.call('bind',POOL)
        self.assertEqual(self.call('packet_current'),0)
        self.assertEqual(self.call('admit',self.node(0)),0)
    def test_drain_cancels_old_and_new_tx_via_native_state_without_freeing_slots(self):
        old=self.node(0);new=self.node(1)
        self.call('record',old)
        self.assertEqual(self.call('drain',1),0)
        self.assertEqual(self.call('filter_enabled'),1)
        self.call('record',new)
        for node in (old,new):
            before=bytes(self.m.uc.mem_read(node+12,16))
            self.assertEqual(self.call('admit',node),0)
            self.assertEqual(struct.unpack('<I',self.m.uc.mem_read(node+8,4))[0],4)
            self.assertEqual(bytes(self.m.uc.mem_read(node+12,16)),before)
        self.assertEqual(bytes(self.m.uc.mem_read(POOL+8,8)),b'\xA5'*8)
        self.assertEqual(self.call('drain',0),0)
        self.call('record',new);self.assertEqual(self.call('admit',new),1)
    def test_rebind_clears_drain_and_invalid_switch_does_not_write_pool(self):
        self.call('drain',1);self.call('bind',POOL)
        self.assertEqual(self.m.uc.mem_read(self.m.symbols['t6_queue_draining'],4),bytes(4))
        before=bytes(self.m.uc.mem_read(POOL,0x3000))
        self.assertEqual(self.call('drain',2),-7)
        self.assertEqual(bytes(self.m.uc.mem_read(POOL,0x3000)),before)

    def test_invalid_message_is_never_dereferenced_and_latches_fault(self):
        for address in (0,POOL+0xF4,self.node(0)+1,self.node(60),0xFFFFFFFF):
            self.call('bind',POOL)
            before=bytes(self.m.uc.mem_read(POOL,0x3000))
            self.assertEqual(self.call('admit',address),0)
            self.assertLess(self.call('error'),0)
            self.assertEqual(bytes(self.m.uc.mem_read(POOL,0x3000)),before)
            self.assertEqual(self.call('packet_current'),0)

    def test_invalid_pool_and_integer_exhaustion_fail_closed(self):
        for address in (0,0x087FFFFC,0x09FFFFFF,POOL+1):
            self.assertLess(self.call('bind',address),0)
        self.call('bind',POOL)
        self.m.uc.mem_write(self.m.symbols['generation'],struct.pack('<I',0xFFFFFFFF))
        self.assertEqual(self.call('advance'),-3)
        self.assertEqual(self.call('packet_current'),0)

    def trampoline(self, name, setup, destinations, changed):
        self.m.uc.mem_map(0x089C0000,0x1000)
        registers=[UC_MIPS_REG_AT,UC_MIPS_REG_V0,UC_MIPS_REG_V1,
                   UC_MIPS_REG_A0,UC_MIPS_REG_A1,UC_MIPS_REG_A2,UC_MIPS_REG_A3,
                   UC_MIPS_REG_T0,UC_MIPS_REG_T1,UC_MIPS_REG_T2,UC_MIPS_REG_T3,
                   UC_MIPS_REG_T4,UC_MIPS_REG_T5,UC_MIPS_REG_T6,UC_MIPS_REG_T7,
                   UC_MIPS_REG_T8,UC_MIPS_REG_T9,UC_MIPS_REG_S1,
                   *self.m.saved,UC_MIPS_REG_HI,UC_MIPS_REG_LO]
        before={reg:0x11220000+reg*8 for reg in registers}
        before.update(setup)
        before[UC_MIPS_REG_RA]=self.m.RETURN
        before[UC_MIPS_REG_SP]=self.m.STACK
        for reg,value in before.items(): self.m.uc.reg_write(reg,value)
        visited=[]
        for address in destinations:
            self.m.uc.mem_write(address,struct.pack('<II',0x03E00008,0))
        def destination(uc,address,size,data):
            if address in destinations: visited.append(address)
        self.m.uc.hook_add(UC_HOOK_CODE,destination,begin=0x089C0000,end=0x089C0FFF)
        self.m.uc.emu_start(self.m.symbols[name],self.m.RETURN,timeout=5000000,count=1000000)
        self.assertEqual(self.m.uc.reg_read(UC_MIPS_REG_PC),self.m.RETURN)
        for reg,value in before.items():
            self.assertEqual(self.m.uc.reg_read(reg),changed.get(reg,value),(name,reg))
        return visited

    def test_birth_hook_records_before_native_publication_preserves_registers(self):
        queue=0x09010000
        self.m.uc.mem_write(queue+36,struct.pack('<I',0x12345678))
        visited=self.trampoline('t6_native_birth_hook',
                               {UC_MIPS_REG_A0:1,UC_MIPS_REG_A1:queue,
                                UC_MIPS_REG_V1:self.node(4)},[0x089C0740],
                               {UC_MIPS_REG_V0:0x12345678})
        self.assertEqual(visited,[0x089C0740])
        self.assertEqual(self.state(4),1)
        self.assertEqual(self.call('admit',self.node(4)),1)

    def test_message_hook_preserves_original_path_for_current_node(self):
        self.call('record',self.node(5));self.call('advance')
        self.call('record',self.node(5))
        self.m.uc.mem_write(self.node(5)+8,struct.pack('<I',2))
        visited=self.trampoline('t6_native_message_hook',{UC_MIPS_REG_S1:self.node(5)},
                               [0x089C0114,0x089C0124],
                               {UC_MIPS_REG_A0:1,UC_MIPS_REG_V0:2})
        self.assertEqual(visited,[0x089C0114])

    def test_message_hook_skips_old_node_through_native_iteration(self):
        self.call('record',self.node(5));self.call('advance')
        visited=self.trampoline('t6_native_message_hook',{UC_MIPS_REG_S1:self.node(5)},
                               [0x089C0114,0x089C0124],{})
        self.assertEqual(visited,[0x089C0124])
        self.assertEqual(self.state(5),4)

    def test_first_main_generation_keeps_existing_native_message_path(self):
        self.m.uc.mem_write(self.node(7)+8,struct.pack('<I',2))
        visited=self.trampoline('t6_native_message_hook',{UC_MIPS_REG_S1:self.node(7)},
                               [0x089C0114,0x089C0124],
                               {UC_MIPS_REG_A0:1,UC_MIPS_REG_V0:2})
        self.assertEqual(visited,[0x089C0114])

    def test_packet_begin_hook_preserves_call_arguments_and_tail_calls_original(self):
        visited=self.trampoline('t6_native_packet_begin_hook',{UC_MIPS_REG_A0:self.node(9)},
                               [0x089C0400],{})
        self.assertEqual(visited,[0x089C0400])
        self.assertEqual(self.call('packet_current'),1)

    def prepare_deque(self, nodes):
        peer,entries=0x09010000,0x09011000
        self.m.uc.mem_write(peer+0x28,struct.pack('<4I',entries,entries,entries+0x200,0x09012000))
        self.m.uc.mem_write(peer+0x38,struct.pack('<I',entries+4*len(nodes)))
        self.m.uc.mem_write(entries,struct.pack('<'+'I'*len(nodes),*nodes))
        return peer

    def test_prepare_cancels_stale_messages_before_native_header_count(self):
        self.call('record',self.node(0));self.call('advance')
        self.call('record',self.node(1))
        for i in (0,1):self.m.uc.mem_write(self.node(i)+8,struct.pack('<I',1))
        peer=self.prepare_deque([self.node(0),self.node(1)])
        # The argument arena is rewritten by ordinary harness calls; execute
        # preparation directly using the persistent fixture memory.
        self.m.uc.reg_write(UC_MIPS_REG_A0,peer)
        self.m.uc.reg_write(UC_MIPS_REG_SP,self.m.STACK)
        self.m.uc.reg_write(UC_MIPS_REG_RA,self.m.RETURN)
        self.m.uc.emu_start(self.m.symbols['t6_queue_prepare_packet'],self.m.RETURN,count=100000)
        self.assertEqual(self.m.uc.reg_read(UC_MIPS_REG_PC),self.m.RETURN)
        self.assertEqual(self.m.uc.reg_read(UC_MIPS_REG_V0),1)
        self.assertEqual(self.state(0),4)
        self.assertEqual(self.state(1),1)
        # Static disassembly of 089C0400 counts state1 and state2 with age>=61.
        # The original Windows Unicorn translator cannot execute its BEQL
        # instructions reliably; use that equation for the expected header,
        # and reserve native sender execution for the actual PPSSPP test.
        eligible=0
        for i in (0,1):
            node=self.node(i)
            state,age=struct.unpack('<II',self.m.uc.mem_read(node+8,8))
            if state==1 or (state==2 and age>=61): eligible+=1
        self.assertEqual(eligible,1)

    def test_prepare_invalid_iterator_fails_without_dereferencing_unmapped_ram(self):
        self.call('advance')
        peer=self.prepare_deque([self.node(0)])
        self.m.uc.mem_write(peer+0x28,struct.pack('<I',0xFFFFFFFF))
        self.m.uc.reg_write(UC_MIPS_REG_A0,peer)
        self.m.uc.reg_write(UC_MIPS_REG_SP,self.m.STACK)
        self.m.uc.reg_write(UC_MIPS_REG_RA,self.m.RETURN)
        self.m.uc.emu_start(self.m.symbols['t6_queue_prepare_packet'],self.m.RETURN,count=100000)
        self.assertEqual(self.m.uc.reg_read(UC_MIPS_REG_PC),self.m.RETURN)
        self.assertEqual(self.m.uc.reg_read(UC_MIPS_REG_V0),0)
        self.assertEqual(self.call('error'),-6)

if __name__=='__main__':
    result=unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(QueueGuardTest))
    report={'tests':result.testsRun,'passed':result.wasSuccessful(),
            'elf_sha256':hashlib.sha256((HERE/'queue_guard-mips.elf').read_bytes()).hexdigest(),
            'scope':'Compiled MIPS generation logic with simulated native sixty-slot pool',
            'native_hook_execution_verified':'MIPS trampolines with simulated original continuations',
            'original_count_check':'Header count equation checked from exact native disassembly; original BEQL sender execution still requires PPSSPP testing',
            'live_native_queue_verified':False,'iso_modified':False}
    (HERE/'queue-guard-mips-test-report.json').write_text(json.dumps(report,indent=2)+'\n')
    raise SystemExit(0 if result.wasSuccessful() else 1)
