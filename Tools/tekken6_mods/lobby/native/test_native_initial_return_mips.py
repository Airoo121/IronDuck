"""Owned initial Setting cancellation after confirmed SDK group restoration."""
import ctypes as ct,hashlib,json,struct,unittest
from test_native_ownership_mips import OwnershipTest,Pair,ROOT,LOBBY,CHILD,CONNECTION,CONTEXT,GROUP,HERE,P,U,I
from unicorn.mips_const import UC_MIPS_REG_A0,UC_MIPS_REG_V0
class InitialReturnTest(unittest.TestCase):
    module_path=HERE/'native_initial_return-mips.elf'
    word=OwnershipTest.word
    def setUp(self):
        OwnershipTest.setUp(self);self.statuses=[1]*60
        self.m.uc.mem_map(0x08B8F000,0x1000);self.m.uc.mem_map(0x08BC0000,0x1000)
        self.m.uc.mem_map(0x08A09000,0x2000)
        self.m.uc.mem_write(0x08A09DB8,struct.pack('<II',0x03E00008,0x00001021))
        self.m.uc.mem_write(0x08A0A76C,struct.pack('<II',0x03E00008,0x24020003))
        self.word(0x08BC0B10+44,0x08A09DB8);self.word(0x08B8FC20,8);self.word(CHILD+68,8)
        self.known=Pair()
        self.assertEqual(self.m.call('t6_native_accepted_pair',(I,[U,U,P]),ROOT,CHILD,ct.byref(self.known)),0)
        self.assertEqual(self.m.call('t6_gate_arm',(I,[U]),CHILD),0)
        self.assertEqual(self.m.call('t6_gate_return',(I,[])),0)
        self.calls=[]
    def psp(self,uc,address,size,user):
        if address==0x08A09DB8:self.calls.append(address);return
        OwnershipTest.psp(self,uc,address,size,user)
    def read(self,a):return struct.unpack('<I',self.m.uc.mem_read(a,4))[0]
    def call(self,name='cancel'):
        return self.m.call('t6_initial_return_'+name,(I,[P]),ct.byref(self.known))
    def test_cancel_selects_native_lobby_without_freeing_resources_or_references(self):
        self.word(CHILD+104,0x0910f000);self.word(CHILD+108,0x0910f080)
        self.assertEqual(self.call(),0)
        self.assertEqual((self.read(LOBBY+580),self.read(LOBBY+600),self.read(LOBBY+604)),(4,CHILD,71))
        self.assertEqual((self.read(CHILD+104),self.read(CHILD+108),self.read(CHILD+92)),(0x0910f000,0x0910f080,1))
    def test_repeated_cancel_notifies_only_once(self):
        self.assertEqual(self.call(),0);self.assertEqual(self.call(),0)
        self.assertEqual(self.calls.count(0x08A09DB8),1)
    def test_private_sdk_group_is_not_mistaken_for_main_return(self):
        self.parameter_group=b'P1234567';self.m.uc.mem_write(CONNECTION+48,self.parameter_group)
        before=bytes(self.m.uc.mem_read(ROOT,0x10000));self.assertEqual(self.call(),1)
        self.assertEqual(bytes(self.m.uc.mem_read(ROOT,0x10000)),before)
    def test_cached_main_name_alone_does_not_allow_cancellation(self):
        self.parameter_group=b'P1234567';self.assertEqual(self.call(),1)
        self.assertEqual(self.read(CHILD+92),0)
    def test_sdk_disconnect_or_pending_native_callback_waits(self):
        self.statuses=[0];self.assertEqual(self.call(),1)
        self.word(CONNECTION+8,1);self.calls=[];self.assertEqual(self.call(),1);self.assertEqual(self.calls,[])
    def test_stale_child_reference_is_rejected_before_sdk_or_writes(self):
        self.word(LOBBY+604,72);self.assertEqual(self.call(),-2);self.assertEqual(self.calls,[])
    def test_changed_root_during_sdk_query_does_not_mutate_old_ui(self):
        self.mutate=lambda:self.word(ROOT+16,52)
        self.assertEqual(self.call(),-2);self.assertEqual(self.read(CHILD+92),0)
        self.assertEqual(self.read(LOBBY+580),10)
    def test_live_child_is_not_declared_detached_merely_because_it_is_cancelled(self):
        self.assertEqual(self.call(),0);self.assertEqual(self.call('detached'),1)
        self.assertEqual(self.m.call('t6_gate_reset',(I,[])),-6)
    def test_native_exit_and_detachment_allow_guard_release(self):
        self.assertEqual(self.call(),0)
        self.assertEqual(self.m.call('t6_setting_exit',(I,[U]),CHILD),3)
        self.word(LOBBY+600,0)
        self.assertEqual(self.call('detached'),0)
        self.assertEqual(self.m.call('t6_gate_reset',(I,[])),0)
    def test_replaced_root_is_not_treated_as_completed_owned_cleanup(self):
        self.word(LOBBY+600,0);self.word(ROOT+152,LOBBY+128)
        self.assertEqual(self.call('detached'),-2)
    def test_corrupt_cancel_mode_does_not_change_native_lobby_state(self):
        self.word(CHILD+92,7);self.assertEqual(self.call(),-2)
        self.assertEqual(self.read(LOBBY+580),10)
    def test_no_snapshot_is_rejected_without_game_memory_access(self):
        self.assertEqual(self.m.call('t6_initial_return_cancel',(I,[P]),None),-1)

if __name__=='__main__':
    result=unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(InitialReturnTest))
    report={'tests':result.testsRun,'passed':result.wasSuccessful(),
            'elf_sha256':hashlib.sha256((HERE/'native_initial_return-mips.elf').read_bytes()).hexdigest(),
            'scope':'Compiled owned initial Setting cancellation after main restoration; SDK/scheduler are simulated',
            'live_initial_handover_recovery_verified':False,'iso_modified':False}
    (HERE/'native-initial-return-mips-test-report.json').write_text(json.dumps(report,indent=2)+'\n')
    raise SystemExit(0 if result.wasSuccessful() else 1)
