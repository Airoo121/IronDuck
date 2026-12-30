"""Diagnostic observer ABI/ownership/ring checks; game execution is simulated."""
from pathlib import Path
import ctypes as ct,hashlib,json,struct,unittest
from test_native_membership_mips import MembershipTest,MAIN,LOCAL
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_A0,UC_MIPS_REG_V0
HERE=Path(__file__).resolve().parent
I,U=ct.c_int32,ct.c_uint32
ROOT,PARENT,CONTEXT,CHILD=0x09101000,0x09102000,0x09103000,0x09104000
RECORD=0x08C7E100
class Event(ct.Structure):
    _fields_=[(n,U)for n in ('time','root','parent','desired','child','child_type','output','origin',
                            'connection','native_state','native_operation','packet_active')]
class Record(ct.Structure):
    _fields_=[(n,U)for n in ('magic','version','frame_ticks','root_updates','rematch_updates','destructors',
                           'root','root_serial','parent','parent_serial','context','desired','child',
                           'child_serial','child_type','output','origin','connection','native_state','native_operation')]
    _fields_ += [('sample_result',I),('connected',I),('member_count',U),('peer_ready',U),('group',ct.c_ubyte*8)]
    _fields_ += [(n,U)for n in ('group_length','last_time','event_count','event_next')]
    _fields_ += [('last_native_result',I),('validation_errors',U),('states',U*15),('events',Event*24)]

class LifecycleTest(unittest.TestCase):
    ELF='native_lifecycle_probe-mips.elf'
    word=MembershipTest.word
    def setUp(self):
        MembershipTest.setUp(self)
        for base,size in ((0x09101000,0x4000),(0x08A07000,0x1000),(0x08A11000,0x1000),
                          (0x089BC000,0x1000),(0x08B88000,0x1000)):
            self.m.uc.mem_map(base,size)
        self.originals={0x08A072D8,0x08A071E8,0x08A07260,0x08A11388,0x089BC078,0x08B88EC0}
        for a in self.originals:self.m.uc.mem_write(a,struct.pack('<II',0x03E00008,0))
        for a,v in ((ROOT,0x08BBFF48),(ROOT+16,31),(ROOT+132,CONTEXT),(ROOT+152,PARENT),
                    (ROOT+156,33),(PARENT,0x08BC1558),(PARENT+16,33),(PARENT+96,CONTEXT),
                    (PARENT+356,0x08BC168C),(PARENT+328,4),(PARENT+348,CHILD),
                    (PARENT+352,35),(CHILD,0x08BC1FA0),(CHILD+16,35),(CHILD+96,PARENT),
                    (CONTEXT,1013),(CONTEXT+4,1003)):
            self.word(a,v)
        self.native_calls=[];self.native_result=13;self.time=1234;self.mutate_parent=None
        self.call('root_update',ROOT);self.native_calls=[]
    def native(self,uc,address,size,user):
        if address not in getattr(self,'originals',()):
            return MembershipTest.native(self,uc,address,size,user)
        arg=uc.reg_read(UC_MIPS_REG_A0);self.native_calls.append((address,arg))
        result=self.time if address==0x08B88EC0 else self.native_result
        if address==0x08A11388 and self.mutate_parent:self.mutate_parent()
        uc.reg_write(UC_MIPS_REG_V0,result&0xffffffff)
    def call(self,name,*args,eabi=False):
        return self.m.call('t6_lifecycle_'+name+('_eabi' if eabi else '_o32'),(I,[U]*len(args)),*args,eabi=eabi)
    def record(self):return Record.from_buffer_copy(bytes(self.m.uc.mem_read(RECORD,ct.sizeof(Record))))
    def test_record_layout_is_bounded_and_matches_emitted_binary(self):
        self.assertEqual(self.m.call('t6_lifecycle_record_size',(U,[])),ct.sizeof(Record))
        self.assertEqual(ct.sizeof(Record),1340)
        r=self.record();self.assertEqual((r.magic,r.version),(0x4c503654,1))
    def test_native_frame_result_preserved_and_real_sdk_discovery_sample_copied(self):
        self.assertEqual(self.call('frame',eabi=True),13)
        r=self.record();self.assertEqual((r.frame_ticks,r.sample_result,r.connected,r.member_count),(1,0,1,1))
        self.assertEqual(bytes(r.group),MAIN);self.assertEqual(r.peer_ready,0)
        self.assertEqual(sum(a==0x089BC078 for a,p in self.native_calls),1)
    def test_sdk_failure_does_not_change_native_frame_result(self):
        self.error=-66;self.assertEqual(self.call('frame',eabi=True),13)
        self.assertEqual(self.record().sample_result,-66)
    def test_discovery_sampling_is_bounded_to_one_in_sixty_frames(self):
        for i in range(60):self.call('frame',eabi=True)
        self.assertEqual((self.queries,self.list_calls),(2,1))
        self.assertEqual(sum(a==0x089BC078 for a,p in self.native_calls),60)
    def test_rematch_parent_capture_preserves_original_result_and_game_bytes(self):
        before=bytes(self.m.uc.mem_read(ROOT,0x4000))
        self.assertEqual(self.call('rematch_update',PARENT,eabi=True),13)
        self.assertEqual(bytes(self.m.uc.mem_read(ROOT,0x4000)),before)
        r=self.record();self.assertEqual((r.parent,r.desired,r.child_type,r.event_count),(PARENT,4,0x08BC1FA0,1))
        self.assertEqual(r.states[4],1);self.assertEqual(r.last_native_result,13)
    def test_before_and_after_state_changes_are_retained_in_order(self):
        def change():self.word(PARENT+328,12);self.word(PARENT+348,0);self.word(CONTEXT,1002)
        self.mutate_parent=change;self.call('rematch_update',PARENT,eabi=True);r=self.record()
        self.assertEqual(r.event_count,2)
        self.assertEqual((r.events[0].desired,r.events[1].desired),(4,12))
        self.assertEqual((r.events[0].output,r.events[1].output),(1013,1002))
    def test_repeated_stable_frames_do_not_fill_transition_ring(self):
        for i in range(5):self.time+=17;self.call('rematch_update',PARENT)
        self.assertEqual(self.record().event_count,1)
    def test_transition_ring_wraps_and_retains_latest_twenty_four(self):
        for i in range(35):
            self.word(CONTEXT,1000+i);self.call('rematch_update',PARENT)
        r=self.record();self.assertEqual((r.event_count,r.event_next),(24,11))
        chronological=[r.events[(r.event_next+i)%24].output for i in range(24)]
        self.assertEqual(chronological,list(range(1011,1035)))
    def test_recycled_child_is_not_dereferenced_as_current_and_original_still_runs(self):
        self.word(CHILD+16,36);self.assertEqual(self.call('rematch_update',PARENT),13)
        self.assertEqual(self.record().event_count,0);self.assertEqual(self.record().validation_errors,2)
    def test_bad_child_pointer_does_not_crash_observer(self):
        self.word(PARENT+348,0xffffffff);self.assertEqual(self.call('rematch_update',PARENT),13)
        self.assertEqual(self.record().event_count,0)
    def test_root_reuse_is_not_assumed_to_be_current_ownership(self):
        self.word(ROOT+16,32);self.call('rematch_update',PARENT)
        self.assertEqual(self.record().event_count,0)
    def test_root_destructor_clears_cache_before_subsequent_child_observation(self):
        self.assertEqual(self.call('root_destructor_a',ROOT,eabi=True),13)
        self.call('rematch_update',PARENT);r=self.record()
        self.assertEqual((r.destructors,r.event_count),(1,0))
    def test_both_original_destructor_paths_are_preserved(self):
        self.native_result=-3;self.assertEqual(self.call('root_destructor_b',ROOT,eabi=True),-3)
        self.assertTrue(any(a==0x08A07260 for a,p in self.native_calls))
    def test_old_rematch_snapshot_survives_native_parent_exit(self):
        self.call('rematch_update',PARENT);self.call('root_destructor_a',ROOT)
        r=self.record();self.assertEqual((r.event_count,r.events[0].parent,r.events[0].desired),(1,PARENT,4))

if __name__=='__main__':
    result=unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(LifecycleTest))
    report={'tests':result.testsRun,'passed':result.wasSuccessful(),
            'elf_sha256':hashlib.sha256((HERE/'native_lifecycle_probe-mips.elf').read_bytes()).hexdigest(),
            'scope':'Compiled read-only lifecycle observer and EABI bridges with simulated originals and SDK',
            'private_room_switching_enabled':False,'live_game_verified':False,'iso_modified':False}
    (HERE/'native-lifecycle-probe-mips-test-report.json').write_text(json.dumps(report,indent=2)+'\n')
    raise SystemExit(0 if result.wasSuccessful() else 1)
