"""Execute actual SDK membership parser with yielding API snapshots simulated."""
from pathlib import Path
import ctypes as ct,hashlib,json,struct,unittest
from mips_harness import MipsModule
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_A0,UC_MIPS_REG_A1,UC_MIPS_REG_V0
HERE=Path(__file__).resolve().parent
P,I,U=ct.c_void_p,ct.c_int32,ct.c_uint32
CONNECTION=0x09100000;MAIN=b'T6ROOM01';PRIVATE=b'P1234567'
LOCAL=b'\x02\x01\x02\x03\x04\x05';PEER=b'\x02\x02\x03\x04\x05\x06'
class Observation(ct.Structure):
    _fields_=[('connected',I),('group',ct.c_ubyte*8),('group_length',U),
              ('peer_ready',U),('member_count',U),('members',(ct.c_ubyte*6)*32)]
def buf(raw):return (ct.c_ubyte*len(raw)).from_buffer_copy(raw)

class MembershipTest(unittest.TestCase):
    def setUp(self):
        self.m=MipsModule(HERE/getattr(self,'ELF','native_membership-mips.elf'))
        self.m.uc.mem_map(0x09100000,0x1000);self.m.uc.mem_map(0x08C19000,0x1000)
        self.m.uc.mem_map(0x08B89000,0x1000)
        for a in (0x08B89198,0x08B891A8,0x08C7F038):self.m.uc.mem_write(a,struct.pack('<II',0x03E00008,0))
        for a,v in ((CONNECTION,0x08BBEFB8),(CONNECTION+12,1),(0x08C19D4C,CONNECTION)):
            self.word(a,v)
        self.m.uc.mem_write(CONNECTION+48,MAIN);self.m.uc.mem_write(0x08C19D54,LOCAL)
        self.group=MAIN;self.state=1;self.error=0;self.query_error=0;self.list_error=0
        self.peers=[(PEER,1)];self.queries=0;self.list_calls=0;self.state_calls=0
        self.required_override=None;self.used_override=None;self.after_override=None
        self.bad_link=False;self.mutate_query=None;self.mutate_list=None;self.mutate_after=None
        self.m.uc.hook_add(UC_HOOK_CODE,self.native)
    def word(self,a,v):self.m.uc.mem_write(a,struct.pack('<I',v&0xffffffff))
    def native(self,uc,address,size,user):
        a0=uc.reg_read(UC_MIPS_REG_A0);a1=uc.reg_read(UC_MIPS_REG_A1);result=0
        if address==0x08B89198:
            self.state_calls+=1;self.word(a0,self.state);result=self.error
        elif address==0x08C7F038:
            data=bytearray(148);data[4:12]=self.group;uc.mem_write(a0,bytes(data))
        elif address==0x08B891A8:
            if not a1:
                self.queries+=1;value=len(self.peers)*152;result=self.query_error
                if self.queries==1:
                    if self.required_override is not None:value=self.required_override
                    if self.mutate_query:self.mutate_query()
                else:
                    if self.after_override is not None:value=self.after_override
                    if self.mutate_after:self.mutate_after()
                self.word(a0,value)
            else:
                self.list_calls+=1;capacity=struct.unpack('<I',uc.mem_read(a0,4))[0]
                rows=self.peers[:capacity//152];data=bytearray(capacity)
                for i,(mac,recv) in enumerate(rows):
                    struct.pack_into('<I',data,i*152,a1+(i+1)*152 if i+1<len(rows) else 0)
                    data[i*152+132:i*152+138]=mac
                    struct.pack_into('<Q',data,i*152+144,recv)
                if self.bad_link and data:struct.pack_into('<I',data,0,0xdeadbeef)
                uc.mem_write(a1,bytes(data));value=len(rows)*152
                if self.used_override is not None:value=self.used_override
                self.word(a0,value);result=self.list_error
                if self.mutate_list:self.mutate_list()
        else:return
        uc.reg_write(UC_MIPS_REG_V0,result&0xffffffff)
    def observe(self,local=LOCAL,peer=PEER):
        o=Observation();ct.memset(ct.addressof(o),0xa5,ct.sizeof(o));before=bytes(o)
        r=self.m.call('t6_membership_observe',(I,[P,P,P]),buf(local),None if peer is None else buf(peer),ct.byref(o))
        if r!=0:self.assertEqual(bytes(o),before)
        return r,o
    def test_actual_peer_membership_sets_readiness_and_group(self):
        r,o=self.observe();self.assertEqual(r,0)
        self.assertEqual((o.connected,o.peer_ready,o.member_count),(1,1,1))
        self.assertEqual(bytes(o.group),MAIN);self.assertEqual(bytes(o.members[0]),PEER)
        self.assertEqual((self.queries,self.list_calls),(2,1))
    def test_discovery_without_accepted_peer_never_sets_readiness(self):
        r,o=self.observe(peer=None);self.assertEqual((r,o.connected,o.member_count,o.peer_ready),(0,1,1,0))
    def test_empty_sdk_list_does_not_fabricate_native_cached_peer(self):
        self.peers=[];r,o=self.observe();self.assertEqual(r,0)
        self.assertEqual((o.member_count,o.peer_ready),(0,0));self.assertEqual(self.list_calls,0)
    def test_departed_peer_with_zero_last_receive_is_not_ready(self):
        self.peers=[(PEER,0)];r,o=self.observe();self.assertEqual(r,0)
        self.assertEqual((o.member_count,o.peer_ready),(0,0))
    def test_high_last_receive_word_is_also_live(self):
        self.peers=[(PEER,1<<32)];self.assertEqual(self.observe()[1].peer_ready,1)
    def test_unexpected_live_member_is_reported_for_coordinator_to_return(self):
        other=b'\x02\x09\x08\x07\x06\x05';self.peers=[(PEER,1),(other,1)]
        r,o=self.observe();self.assertEqual(r,0);self.assertEqual(o.member_count,2)
        self.assertEqual(bytes(o.members[1]),other)
    def test_duplicate_active_mac_is_rejected(self):
        self.peers=[(PEER,1),(PEER,2)];self.assertEqual(self.observe()[0],-1)
    def test_invalid_active_mac_is_rejected(self):
        for mac in (bytes(6),b'\xff'*6,b'\x03\x01\x02\x03\x04\x05'):
            self.peers=[(mac,1)];self.assertEqual(self.observe()[0],-1)
    def test_invalid_departed_row_does_not_become_a_member(self):
        self.peers=[(bytes(6),0),(PEER,1)];r,o=self.observe()
        self.assertEqual((r,o.member_count,o.peer_ready),(0,1,1))
    def test_capacity_excess_is_rejected_before_normal_sdk_call(self):
        self.required_override=33*152;self.assertEqual(self.observe()[0],-1)
        self.assertEqual(self.list_calls,0)
    def test_negative_or_unaligned_required_size_is_rejected(self):
        for n in (-152,1,153):
            self.queries=0;self.required_override=n;self.assertEqual(self.observe()[0],-1)
        self.assertEqual(self.list_calls,0)
    def test_written_size_cannot_exceed_checked_capacity(self):
        self.used_override=304;self.assertEqual(self.observe()[0],-1)
    def test_written_size_must_have_whole_rows(self):
        self.used_override=151;self.assertEqual(self.observe()[0],-1)
    def test_membership_growth_during_yield_does_not_publish_truncated_list(self):
        self.after_override=304;self.assertEqual(self.observe()[0],1)
    def test_membership_shrink_during_yield_waits_for_next_sample(self):
        self.after_override=0;self.assertEqual(self.observe()[0],1)
    def test_bad_linked_row_layout_is_rejected(self):
        self.bad_link=True;self.assertEqual(self.observe()[0],-1)
    def test_sdk_disconnected_and_native_disconnected_is_reliable(self):
        self.state=0;self.word(CONNECTION+12,0);r,o=self.observe()
        self.assertEqual((r,o.connected,o.member_count),(0,0,0));self.assertEqual(self.queries,0)
    def test_sdk_disconnected_but_native_callback_pending_is_ignored(self):
        self.state=0;self.word(CONNECTION+8,2);self.assertEqual(self.observe()[0],1)
    def test_sdk_disconnected_after_native_destruction_is_reliable(self):
        self.state=0;self.word(0x08C19D4C,0);self.assertEqual(self.observe()[1].connected,0)
    def test_scanning_sdk_state_reports_unreliable_sample(self):
        self.state=2;r,o=self.observe();self.assertEqual((r,o.connected,o.peer_ready),(0,-1,0))
    def test_native_connection_swap_during_query_is_ignored(self):
        self.mutate_query=lambda:self.word(0x08C19D4C,CONNECTION+128)
        self.assertEqual(self.observe()[0],1);self.assertEqual(self.list_calls,0)
    def test_intentional_disconnect_marker_during_list_is_ignored(self):
        self.mutate_list=lambda:self.word(0x08C19D50,2);self.assertEqual(self.observe()[0],1)
    def test_group_change_during_list_is_ignored(self):
        def change():
            self.group=PRIVATE;self.m.uc.mem_write(CONNECTION+48,PRIVATE)
        self.mutate_list=change;self.assertEqual(self.observe()[0],1)
    def test_cached_requested_name_does_not_replace_actual_group(self):
        self.m.uc.mem_write(CONNECTION+48,PRIVATE);self.assertEqual(self.observe()[0],1)
        self.assertEqual(self.queries,0)
    def test_sdk_errors_preserve_output_and_sampling_lock_is_released(self):
        self.query_error=-88;self.assertEqual(self.observe()[0],-88)
        self.query_error=0;self.assertEqual(self.observe()[0],0)
    def test_invalid_local_identity_does_not_call_sdk(self):
        self.assertEqual(self.observe(local=PEER)[0],-1);self.assertEqual(self.state_calls,0)
    def test_thirty_two_live_peers_fit_without_overflow(self):
        self.peers=[(bytes((2,0,0,0,0,i+1)),1)for i in range(32)]
        r,o=self.observe();self.assertEqual((r,o.member_count,o.peer_ready),(0,32,0))

if __name__=='__main__':
    result=unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(MembershipTest))
    report={'tests':result.testsRun,'passed':result.wasSuccessful(),
            'elf_sha256':hashlib.sha256((HERE/'native_membership-mips.elf').read_bytes()).hexdigest(),
            'scope':'Compiled SDK membership observation; yielding network API and callbacks are simulated',
            'live_private_membership_verified':False,'iso_modified':False}
    (HERE/'native-membership-mips-test-report.json').write_text(json.dumps(report,indent=2)+'\n')
    raise SystemExit(0 if result.wasSuccessful() else 1)
