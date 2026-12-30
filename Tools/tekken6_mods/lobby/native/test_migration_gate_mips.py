"""Execute migration gates with simulated native calls, not actual matchmaking."""
from pathlib import Path
import ctypes as ct
import hashlib,json,struct,unittest
from mips_harness import MipsModule
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import (UC_MIPS_REG_A0, UC_MIPS_REG_V0,UC_MIPS_REG_V1,
                               UC_MIPS_REG_SP,UC_MIPS_REG_RA,UC_MIPS_REG_PC)

HERE=Path(__file__).resolve().parent
CHILD=0x09100000
U,I=ct.c_uint32,ct.c_int32
ORIGINAL={'entry':0x08A0BDA0,'update':0x08A10368,'draw':0x08A0A5D8,
          'exit':0x08A0A76C,'alive':0x08A0054C,'matching':0x08A01E98,
          'service':0x08A02390,'packet':0x089BC078}

class MigrationGateTest(unittest.TestCase):
    def setUp(self):
        self.m=MipsModule(HERE/'migration_gate-mips.elf')
        self.m.uc.mem_map(CHILD,0x1000)
        self.m.uc.mem_write(CHILD,struct.pack('<I',0x08BC0B10))
        self.m.uc.mem_map(0x089BC000,0x1000)
        self.m.uc.mem_map(0x08A00000,0x20000)
        self.calls=[];self.create_ui=True
        for address in ORIGINAL.values():self.m.uc.mem_write(address,struct.pack('<II',0x03E00008,0))
        self.m.uc.hook_add(UC_HOOK_CODE,self.native,begin=0x089BC000,end=0x08A20000)

    def native(self,uc,address,size,data):
        if address not in ORIGINAL.values():return
        child=uc.reg_read(UC_MIPS_REG_A0)
        self.calls.append((address,child))
        if address==ORIGINAL['entry'] and self.create_ui:
            uc.mem_write(child+104,struct.pack('<II',0x09200000,0x09210000))
        if address==ORIGINAL['exit']:
            uc.mem_write(child+104,bytes(8))
        uc.reg_write(UC_MIPS_REG_V0,77)

    def call(self,name,*args):
        return self.m.call('t6_'+name,(I,[U]*len(args)),*args)

    def armed(self,moving=False):
        self.assertEqual(self.call('gate_arm',CHILD),0)
        if moving:self.assertEqual(self.call('gate_moving',CHILD),0)

    def ready(self):
        self.armed(True)
        self.assertEqual(self.call('gate_ready',CHILD),0)

    def test_unarmed_wrappers_retain_original_calls_and_results(self):
        for operation in ('entry','update','draw','exit'):
            self.assertEqual(self.call('setting_'+operation,CHILD),77)
        for operation in ('alive','matching','service'):
            self.assertEqual(self.call(operation+'_update',CHILD),77)
        self.assertEqual(self.call('packet_frame_update'),77)
        self.assertEqual(len(self.calls),8)

    def test_wait_holds_selection_but_keeps_native_lobby_consumers_running(self):
        self.armed()
        for operation in ('entry','update','draw'):
            self.assertEqual(self.call('setting_'+operation,CHILD),0)
        for operation in ('alive','matching','service'):
            self.assertEqual(self.call(operation+'_update',CHILD),77)
        self.assertEqual([a for a,c in self.calls],[ORIGINAL[n] for n in ('alive','matching','service')])
        self.assertEqual(self.call('packet_frame_update'),77)
        self.assertEqual(self.calls[-1][0],ORIGINAL['packet'])
        self.assertEqual(self.call('gate_hold_tasks'),0)
        self.assertEqual(self.call('gate_suppress_errors'),0)

    def test_moving_suppresses_only_intentional_health_errors(self):
        self.armed(True)
        self.assertEqual(self.call('gate_suppress_errors'),1)
        self.assertEqual(self.call('setting_draw',CHILD),0)
        self.assertEqual(self.calls,[])
        for operation in ('alive','matching','service'):
            self.assertEqual(self.call(operation+'_update',CHILD),0)
        self.assertEqual(self.call('packet_frame_update'),0)
        self.assertEqual(self.calls,[])

    def test_ready_runs_native_entry_once_then_resumes_normal_update(self):
        self.ready()
        self.assertEqual(self.call('setting_draw',CHILD),0)
        self.assertEqual(self.call('setting_update',CHILD),0)
        self.assertEqual(self.calls,[(ORIGINAL['entry'],CHILD)])
        self.assertEqual(self.call('gate_phase'),4)
        self.assertEqual(self.call('gate_hold_tasks'),0)
        self.assertEqual(self.call('setting_entry',CHILD),0)
        self.assertEqual(self.call('setting_draw',CHILD),77)
        self.assertEqual(self.call('setting_update',CHILD),77)
        self.assertEqual([a for a,c in self.calls].count(ORIGINAL['entry']),1)

    def test_abort_before_entry_uses_original_null_safe_exit(self):
        self.armed(True)
        self.assertEqual(self.call('gate_return'),0)
        self.assertEqual(self.call('setting_exit',CHILD),77)
        self.assertEqual(self.call('gate_hold_tasks'),1)
        self.assertEqual(self.call('gate_reset'),0)
        self.assertEqual(self.call('gate_hold_tasks'),0)
        self.assertEqual(self.calls,[(ORIGINAL['exit'],CHILD)])

    def test_normal_child_exit_retains_private_phase_for_fight_and_rematch(self):
        self.ready();self.call('setting_update',CHILD)
        self.call('setting_exit',CHILD)
        self.assertEqual(self.call('gate_phase'),4)
        self.assertEqual(self.call('packet_frame_update'),77)
        self.assertEqual(self.call('gate_return'),0)
        self.assertEqual(self.call('packet_frame_update'),0)
        self.assertEqual(self.call('gate_reset'),0)

    def test_wrong_child_and_early_ready_cannot_start_selection(self):
        self.armed()
        self.assertLess(self.call('gate_ready',CHILD),0)
        self.assertEqual(self.call('setting_update',CHILD),0)
        self.assertEqual(self.calls,[])
        self.assertLess(self.call('gate_moving',CHILD+128),0)
        self.assertLess(self.call('gate_reset'),0)

    def test_preexisting_or_wrong_type_resource_is_not_taken_over(self):
        self.m.uc.mem_write(CHILD+104,struct.pack('<I',0x09200000))
        self.assertEqual(self.call('gate_arm',CHILD),-2)
        self.m.uc.mem_write(CHILD,struct.pack('<I',0xDEADBEEF))
        self.assertEqual(self.call('gate_arm',CHILD),-1)
        self.assertEqual(self.call('gate_hold_tasks'),0)

    def test_failed_native_ui_allocation_never_calls_unsafe_draw(self):
        self.ready();self.create_ui=False
        self.assertEqual(self.call('setting_update',CHILD),-8)
        self.assertEqual(self.call('setting_draw',CHILD),0)
        self.assertEqual(self.call('gate_hold_tasks'),1)
        self.call('setting_exit',CHILD)
        self.assertEqual(self.call('gate_reset'),0)

    def test_old_child_exit_does_not_release_new_owned_child(self):
        self.armed()
        self.call('setting_exit',CHILD+128)
        self.assertLess(self.call('gate_reset'),0)
        self.assertEqual(self.call('setting_update',CHILD),0)

    def health_hook(self,root,event):
        address=0x08A074B0 if root else 0x08A07A38
        self.m.uc.mem_write(address,struct.pack('<II',0x03E00008,0))
        self.m.uc.mem_write(self.m.STACK+6,bytes([event]))
        def load_event(uc,pc,size,data):
            if pc==self.m.symbols['t6_root_health_hook' if root else 't6_parent_health_hook']:
                uc.mem_write(self.m.STACK+6,bytes([event]))
        handle=self.m.uc.hook_add(UC_HOOK_CODE,load_event)
        result=self.m.call('t6_root_health_hook' if root else 't6_parent_health_hook',(I,[]))
        self.m.uc.hook_del(handle)
        self.assertEqual(self.m.uc.reg_read(UC_MIPS_REG_SP),self.m.STACK)
        return result if root else self.m.uc.reg_read(UC_MIPS_REG_V1)

    def test_health_hooks_preserve_classification_outside_move(self):
        self.assertEqual(self.health_hook(True,7),0)
        self.assertEqual(self.health_hook(True,6),1)
        self.assertEqual(self.health_hook(False,6),6)
        self.assertEqual(self.m.uc.reg_read(UC_MIPS_REG_A0),self.m.STACK)

    def test_health_hooks_consume_event_normally_but_neutralize_move_errors(self):
        self.armed(True)
        self.assertEqual(self.health_hook(True,7),1)
        self.assertEqual(self.health_hook(False,6),0)

if __name__=='__main__':
    result=unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(MigrationGateTest))
    report={'tests':result.testsRun,'passed':result.wasSuccessful(),
            'elf_sha256':hashlib.sha256((HERE/'migration_gate-mips.elf').read_bytes()).hexdigest(),
            'scope':'Compiled MIPS UI/task/error gates with simulated native continuations',
            'live_game_verified':False,'iso_modified':False}
    (HERE/'migration-gate-mips-test-report.json').write_text(json.dumps(report,indent=2)+'\n')
    raise SystemExit(0 if result.wasSuccessful() else 1)
