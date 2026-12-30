"""Execute owned return control; native scheduler/cleanup/SDK are simulated."""
from pathlib import Path
import ctypes as ct,hashlib,json,struct,unittest
from mips_harness import MipsModule
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_A0,UC_MIPS_REG_V0
HERE=Path(__file__).resolve().parent
I,U=ct.c_int32,ct.c_uint32
ROOT,PARENT,CONTEXT,CHILD,SETTING=0x09100000,0x09101000,0x09102000,0x09103000,0x09104000
TYPES=(0x08BC2428,0x08BC2360,0x08BC2298,0x08BC2068,0x08BC1FA0,0x08BC1ED8,
       0x08BC1E10,0x08BC1BB0,0x08BC1AE8,0x08BC1908,0x08BC1798)

class ReturnTest(unittest.TestCase):
    def setUp(self):
        self.m=MipsModule(HERE/'native_return-mips.elf')
        for base,size in ((0x09100000,0x5000),(0x08C19000,0x1000),(0x08B89000,0x1000),
                          (0x08B8F000,0x1000),(0x08BC1000,0x2000),(0x08A10000,0x2000),
                          (0x08A0A000,0x2000)):
            self.m.uc.mem_map(base,size)
        for address in (0x08A11388,0x08A10B84,0x08A118A0,0x08B89198,
                        0x08A0BDA0,0x08A0A76C):
            self.m.uc.mem_write(address,struct.pack('<II',0x03E00008,0))
        for vt in TYPES:self.word(vt+44,0x08A118A0)
        for a,v in ((ROOT,0x08BBFF48),(ROOT+16,41),(ROOT+132,CONTEXT),
                    (ROOT+152,PARENT),(ROOT+156,43),(PARENT,0x08BC1558),
                    (PARENT+16,43),(PARENT+96,CONTEXT),(PARENT+356,0x08BC168C),
                    (PARENT+328,10),(PARENT+348,CHILD),(PARENT+352,47),
                    (CHILD,TYPES[-1]),(CHILD+16,47),(CHILD+96,PARENT),
                    (CHILD+68,8),(0x08B8FC20,8),(SETTING,0x08BC0B10),
                    (CONTEXT,1013),(CONTEXT+4,1000)):
            self.word(a,v)
        self.calls=[];self.sdk_state=0;self.sdk_error=0;self.dispatch_result=0
        self.mutate_dispatch=None;self.mutate_sdk=None;self.terminal=False
        self.m.uc.hook_add(UC_HOOK_CODE,self.native)
        self.private()
        self.assertEqual(self.call('bind',ROOT,PARENT),0)
    def word(self,a,v):self.m.uc.mem_write(a,struct.pack('<I',v))
    def read(self,a):return struct.unpack('<I',self.m.uc.mem_read(a,4))[0]
    def call(self,name,*args):return self.m.call('t6_return_'+name,(I,[U]*len(args)),*args)
    def private(self):
        self.assertEqual(self.m.call('t6_gate_arm',(I,[U]),SETTING),0)
        self.assertEqual(self.m.call('t6_gate_moving',(I,[U]),SETTING),0)
        self.assertEqual(self.m.call('t6_gate_ready',(I,[U]),SETTING),0)
        self.assertEqual(self.m.call('t6_setting_update',(I,[U]),SETTING),0)
        self.assertEqual(self.m.call('t6_setting_exit',(I,[U]),SETTING),0)
        self.calls=[]
    def native(self,uc,address,size,user):
        if address not in (0x08A11388,0x08A10B84,0x08A118A0,0x08B89198,
                           0x08A0BDA0,0x08A0A76C):return
        arg=uc.reg_read(UC_MIPS_REG_A0);result=0
        self.calls.append((address,arg))
        if address==0x08A0BDA0:self.word(SETTING+104,0x09104500)
        elif address==0x08A11388:result=7
        elif address==0x08A10B84:
            result=self.dispatch_result
            if self.terminal:
                self.word(PARENT+328,11);self.word(PARENT+348,0)
                self.word(CONTEXT,1000);self.word(CONTEXT+4,1003);result=3
            if self.mutate_dispatch:self.mutate_dispatch()
        elif address==0x08B89198:
            uc.mem_write(arg,struct.pack('<i',self.sdk_state));result=self.sdk_error
            if self.mutate_sdk:self.mutate_sdk()
        uc.reg_write(UC_MIPS_REG_V0,result&0xffffffff)
    def begin(self):self.assertEqual(self.call('begin'),0)
    def update(self,parent=PARENT):return self.call('update',parent)
    def gate(self):return self.m.call('t6_gate_phase',(U,[]))
    def test_private_return_cancels_owned_child_once_and_keeps_scheduler_references(self):
        self.begin();self.begin()
        self.assertEqual((self.read(PARENT+328),self.read(PARENT+348),self.read(PARENT+352)),(2,CHILD,47))
        self.assertEqual(self.read(CHILD+92),1);self.assertEqual(self.gate(),5)
        self.assertEqual(sum(a==0x08A118A0 for a,p in self.calls),1)
    def test_all_final_native_child_types_use_their_normal_cancel_notification(self):
        # Every final constructor type is checked against the exact baseline.
        b=(HERE.parent/'tekken6-test37-eboot.bin').read_bytes()
        for vt in TYPES:
            self.assertEqual(struct.unpack_from('<I',b,vt+44-0x08803000)[0],0x08A118A0)
    def test_already_cancelled_child_is_not_notified_twice(self):
        self.word(CHILD+92,1);self.begin()
        self.assertFalse(any(a==0x08A118A0 for a,p in self.calls))
    def test_no_child_allows_native_disconnecting_constructor_without_manual_allocation(self):
        self.word(PARENT+348,0);self.begin();self.assertEqual(self.read(PARENT+328),2)
        self.assertFalse(any(a==0x08A118A0 for a,p in self.calls))
    def test_inactive_child_uses_native_desired_state_without_writing_its_cancel_flag(self):
        self.word(CHILD+68,0);self.begin();self.assertEqual(self.read(CHILD+92),0)
    def test_recycled_child_is_rejected_without_holding_global_gate(self):
        self.word(CHILD+16,48);self.assertEqual(self.call('begin'),-2)
        self.assertEqual((self.gate(),self.read(PARENT+328),self.read(CHILD+92)),(4,10,0))
    def test_unknown_child_or_shared_base_type_is_rejected_without_writes(self):
        for vt in (0x08BC18B8,0x08BC0B10,0xdeadbeef):
            self.word(CHILD,vt);self.assertEqual(self.call('begin'),-2)
            self.assertEqual(self.gate(),4);self.assertEqual(self.read(CHILD+92),0)
    def test_known_child_with_changed_callback_is_rejected(self):
        self.word(TYPES[-1]+44,0x08A118A4);self.assertEqual(self.call('begin'),-2)
    def test_child_owned_by_different_parent_is_rejected(self):
        self.word(CHILD+96,PARENT+512);self.assertEqual(self.call('begin'),-2)
    def test_recycled_parent_is_rejected(self):
        self.word(PARENT+16,44);self.assertEqual(self.call('begin'),-2)
    def test_root_reference_change_is_rejected(self):
        self.word(ROOT+152,PARENT+512);self.assertEqual(self.call('begin'),-2)
    def test_other_live_parent_callback_preserves_original_behavior(self):
        self.assertEqual(self.update(PARENT+512),7)
        self.assertEqual(self.calls[-1],(0x08A11388,PARENT+512))
    def test_bound_but_not_returning_parent_preserves_original_behavior(self):
        self.assertEqual(self.update(),7);self.assertEqual(self.gate(),4)
    def test_owned_return_runs_original_dispatch_without_destructive_or_preserving_network_calls(self):
        self.begin();self.assertEqual(self.update(),0)
        self.assertEqual(self.calls[-1],(0x08A10B84,PARENT))
    def test_full_cleanup_publishes_fresh_lobby_and_preserves_origin(self):
        self.begin();self.terminal=True;self.assertEqual(self.update(),3)
        self.assertEqual((self.read(CONTEXT),self.read(CONTEXT+4)),(1002,1003))
        self.assertEqual(self.call('state'),3)
    def test_native_adhocctl_termination_is_valid_only_after_full_owned_cleanup(self):
        self.begin();self.terminal=True;self.sdk_error=-2143220984
        self.word(0x08C19D4C,0x09104500)
        self.assertEqual(self.update(),0);self.assertEqual(self.call('state'),2)
        self.assertEqual(self.read(CONTEXT),1013)
        self.word(0x08C19D4C,0);self.word(0x08C19D78,1)
        self.assertEqual(self.update(),0);self.assertEqual(self.call('state'),2)
        self.word(0x08C19D78,0)
        self.assertEqual(self.update(),3);self.assertEqual(self.call('state'),3)
        self.assertEqual((self.read(CONTEXT),self.read(CONTEXT+4)),(1002,1003))
    def test_not_initialized_during_nonterminal_cleanup_cannot_publish(self):
        self.begin();self.sdk_error=-2143220984
        self.assertEqual(self.update(),0);self.assertEqual(self.call('state'),2)
        self.assertEqual(self.read(CONTEXT),1013)
    def test_sdk_still_connected_waits_and_restores_context_words(self):
        self.begin();self.terminal=True;self.sdk_state=1
        self.assertEqual(self.update(),0);self.assertEqual((self.read(CONTEXT),self.read(CONTEXT+4)),(1013,1000))
        self.assertEqual(self.call('state'),2)
    def test_connection_object_must_be_destroyed_before_fresh_lobby(self):
        self.begin();self.terminal=True;self.word(0x08C19D4C,0x09104500)
        self.assertEqual(self.update(),0);self.assertEqual(self.read(CONTEXT),1013)
    def test_packet_application_must_be_stopped_before_fresh_lobby(self):
        self.begin();self.terminal=True;self.word(0x08C19D78,1)
        self.assertEqual(self.update(),0);self.assertEqual(self.read(CONTEXT),1013)
    def test_sdk_error_cannot_publish_or_overwrite_pending_context(self):
        self.begin();self.terminal=True;self.sdk_error=-77
        self.assertEqual(self.update(),-77);self.assertEqual((self.read(CONTEXT),self.read(CONTEXT+4)),(1013,1000))
    def test_incomplete_terminal_state_is_not_accepted(self):
        self.begin();self.dispatch_result=3;self.assertEqual(self.update(),-2)
        self.assertEqual(self.read(CONTEXT),1013)
    def test_stale_ownership_after_dispatch_prevents_sdk_query(self):
        self.begin();self.terminal=True;self.mutate_dispatch=lambda:self.word(ROOT+16,42)
        self.assertEqual(self.update(),-2)
        self.assertFalse(any(a==0x08B89198 for a,p in self.calls))
    def test_root_changed_during_sdk_call_does_not_rewrite_foreign_context(self):
        self.begin();self.terminal=True;self.mutate_sdk=lambda:self.word(ROOT+132,CONTEXT+512)
        self.assertEqual(self.update(),-2);self.assertEqual(self.read(CONTEXT),1000)
        self.assertEqual(self.call('state'),2)
    def test_owner_forget_invalidates_references_without_touching_game_memory(self):
        self.begin();before=bytes(self.m.uc.mem_read(ROOT,0x5000))
        self.assertEqual(self.call('forget',ROOT+512),1);self.assertEqual(self.call('state'),2)
        self.assertEqual(self.call('forget',ROOT),0);self.assertEqual(self.call('state'),0)
        self.assertEqual(bytes(self.m.uc.mem_read(ROOT,0x5000)),before)
    def test_binding_wrong_parent_type_or_state_table_is_rejected(self):
        self.call('forget',ROOT);self.word(PARENT+356,0x08BC1680)
        self.assertEqual(self.call('bind',ROOT,PARENT),-2)
    def test_waiting_cleanup_cannot_rebind_a_new_parent(self):
        self.begin();self.assertEqual(self.call('bind',ROOT,PARENT),-2)
    def test_runtime_return_guard_can_be_armed_before_native_begin(self):
        self.assertEqual(self.m.call('t6_gate_return',(I,[])),0)
        self.begin();self.assertEqual(self.read(PARENT+328),2)
    def test_current_rematch_can_bind_after_a_remote_leave_armed_return(self):
        self.call('forget',ROOT);self.assertEqual(self.m.call('t6_gate_return',(I,[])),0)
        self.assertEqual(self.call('bind',ROOT,PARENT),0);self.begin()
    def test_normal_idle_gate_does_not_bind_a_return_owner(self):
        self.call('forget',ROOT);self.assertEqual(self.m.call('t6_gate_reset',(I,[])),0)
        self.assertEqual(self.call('bind',ROOT,PARENT),-2)

if __name__=='__main__':
    result=unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(ReturnTest))
    report={'tests':result.testsRun,'passed':result.wasSuccessful(),
            'elf_sha256':hashlib.sha256((HERE/'native_return-mips.elf').read_bytes()).hexdigest(),
            'scope':'Compiled owned rematch return control; native scheduler/full cleanup/SDK are simulated',
            'live_return_to_main_verified':False,'iso_modified':False}
    (HERE/'native-return-mips-test-report.json').write_text(json.dumps(report,indent=2)+'\n')
    raise SystemExit(0 if result.wasSuccessful() else 1)
