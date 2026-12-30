"""Execute preserving native connection operations; SDK/events are simulated."""
from pathlib import Path
import ctypes as ct,hashlib,json,struct,unittest
from mips_harness import MipsModule
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_A0,UC_MIPS_REG_V0
HERE=Path(__file__).resolve().parent
P,U,I=ct.c_void_p,ct.c_uint32,ct.c_int32
CONNECTION=0x09100000;CHILD=0x09101000;MAIN=b'T6ROOM01';PRIVATE=b'P1234567'
class Observation(ct.Structure):
    _fields_=[('connected',I),('operation',U),('completed_kind',U),
              ('group',ct.c_ubyte*8),('group_length',U)]
def buf(raw):return (ct.c_ubyte*len(raw)).from_buffer_copy(raw)
class ConnectionTest(unittest.TestCase):
    def setUp(self):
        self.m=MipsModule(HERE/'native_connection-mips.elf')
        self.m.uc.mem_map(0x09100000,0x2000);self.m.uc.mem_map(0x08C19000,0x1000)
        self.m.uc.mem_map(0x08B89000,0x1000);self.m.uc.mem_map(0x089FE000,0x1000)
        self.word(CONNECTION,0x08BBEFB8);self.word(CONNECTION+12,1);self.word(0x08C19D4C,CONNECTION)
        self.word(CHILD,0x08BC0B10);self.m.uc.mem_write(CONNECTION+48,MAIN)
        self.sdk_state=1;self.group=MAIN;self.pending=None;self.auto_complete=False
        self.result=1;self.sdk_error=0;self.mutate=None;self.native_calls=[]
        self.originals={0x089FE060,0x089FE000,0x089FE2E4,0x08B89198,0x08C7F038}
        for address in self.originals:self.m.uc.mem_write(address,struct.pack('<II',0x03E00008,0))
        self.m.uc.hook_add(UC_HOOK_CODE,self.native)
        self.assertEqual(self.call('bind',CONNECTION),0)
        self.assertEqual(self.m.call('t6_gate_arm',(I,[U]),CHILD),0)
        self.assertEqual(self.m.call('t6_gate_moving',(I,[U]),CHILD),0)
    def word(self,address,value):self.m.uc.mem_write(address,struct.pack('<I',value))
    def native(self,uc,address,size,user):
        if address not in self.originals:return
        arg=uc.reg_read(UC_MIPS_REG_A0);result=0
        if address==0x08B89198:
            result=self.sdk_error;uc.mem_write(arg,struct.pack('<i',self.sdk_state))
            if self.mutate:self.mutate()
        elif address==0x08C7F038:
            data=bytearray(148);data[4:12]=self.group;uc.mem_write(arg,bytes(data))
        else:
            self.native_calls.append((address,arg))
            if address==0x089FE2E4:
                if self.auto_complete:self.complete()
            else:
                result=self.result
                if result==1:
                    self.pending='disconnect'if address==0x089FE060 else'join'
                    self.word(CONNECTION+8,2 if self.pending=='disconnect'else 1)
        uc.reg_write(UC_MIPS_REG_V0,result&0xFFFFFFFF)
    def complete(self):
        if not self.pending:return
        if self.pending=='disconnect':self.sdk_state=0
        else:
            self.sdk_state=1;self.group=bytes(self.m.uc.mem_read(CONNECTION+48,8))
        self.word(CONNECTION+8,0);self.word(CONNECTION+12,self.sdk_state);self.pending=None
    def call(self,name,*args):return self.m.call('t6_connection_'+name,(I,[U]*len(args)),*args)
    def join(self,group=PRIVATE,length=8,operation=2):
        return self.m.call('t6_connection_join',(I,[P,U,U]),buf(group),length,operation)
    def observe(self):
        o=Observation();ct.memset(ct.addressof(o),0xA5,ct.sizeof(o));before=bytes(o)
        result=self.m.call('t6_connection_observe',(I,[P]),ct.byref(o))
        if result!=0:self.assertEqual(bytes(o),before)
        return result,o
    def disconnected(self):
        self.assertEqual(self.call('disconnect',1),0);self.complete()
        code,o=self.observe();self.assertEqual(code,0);self.assertEqual(o.completed_kind,4)
    def test_disconnect_and_join_preserve_same_native_object_with_tagged_completion(self):
        self.disconnected();self.assertEqual(self.join(),0)
        self.auto_complete=True;code,o=self.observe();self.assertEqual(code,0)
        self.assertEqual((o.connected,o.operation,o.completed_kind),(1,2,5))
        self.assertEqual(bytes(o.group),PRIVATE)
        self.assertEqual(struct.unpack('<I',self.m.uc.mem_read(0x08C19D4C,4))[0],CONNECTION)
        self.assertEqual(struct.unpack('<I',self.m.uc.mem_read(0x08C19D50,4))[0],0)
        self.assertTrue(all(a in (0x089FE060,0x089FE000,0x089FE2E4)for a,o in self.native_calls))
    def test_disconnect_completion_is_reported_once(self):
        self.disconnected();code,o=self.observe();self.assertEqual(code,0);self.assertEqual(o.completed_kind,0)
    def test_join_completion_is_reported_once(self):
        self.disconnected();self.join();self.complete();self.observe()
        code,o=self.observe();self.assertEqual(code,0);self.assertEqual(o.completed_kind,0)
    def test_repeating_pending_disconnect_does_not_issue_second_native_call(self):
        self.assertEqual(self.call('disconnect',1),0);self.assertEqual(self.call('disconnect',1),0)
        self.assertEqual(sum(a==0x089FE060 for a,o in self.native_calls),1)
    def test_repeating_pending_join_requires_the_identical_group(self):
        self.disconnected();self.assertEqual(self.join(),0);self.assertEqual(self.join(),0)
        self.assertEqual(self.join(b'WRONG001'),-1)
        self.assertEqual(sum(a==0x089FE000 for a,o in self.native_calls),1)
    def test_join_before_disconnect_completion_cannot_modify_requested_group(self):
        self.call('disconnect',1);self.assertEqual(self.join(),-2)
        self.assertEqual(bytes(self.m.uc.mem_read(CONNECTION+48,8)),MAIN)
    def test_sdk_disconnected_but_native_callback_pending_is_not_completion(self):
        self.call('disconnect',1);self.sdk_state=0
        code,o=self.observe();self.assertEqual(code,0);self.assertEqual(o.connected,-1)
        self.assertEqual(o.completed_kind,0)
    def test_native_disconnected_but_sdk_connected_does_not_allow_join(self):
        self.disconnected();self.sdk_state=1;self.assertEqual(self.join(),1)
        self.assertEqual(bytes(self.m.uc.mem_read(CONNECTION+48,8)),MAIN)
    def test_requested_group_alone_is_not_join_completion(self):
        self.disconnected();self.join();code,o=self.observe();self.assertEqual(code,0)
        self.assertEqual(o.connected,-1);self.assertEqual(o.completed_kind,0)
    def test_sdk_joined_but_native_callback_pending_is_not_completion(self):
        self.disconnected();self.join();self.sdk_state=1;self.group=PRIVATE
        code,o=self.observe();self.assertEqual(code,0);self.assertEqual(o.completed_kind,0)
    def test_actual_join_name_is_reported_for_coordinator_mismatch_check(self):
        self.disconnected();self.join();self.complete();self.group=b'WRONG001'
        code,o=self.observe();self.assertEqual(code,0);self.assertEqual(bytes(o.group),b'WRONG001')
    def test_replaced_connection_is_rejected_before_native_calls(self):
        self.word(0x08C19D4C,CONNECTION+128);self.assertEqual(self.call('disconnect',1),-2)
        self.assertEqual(self.native_calls,[])
    def test_destructive_teardown_marker_is_rejected(self):
        self.word(0x08C19D50,2);self.assertEqual(self.call('disconnect',1),-2)
        self.assertEqual(self.native_calls,[])
    def test_connection_replacement_during_sdk_read_is_rejected_before_disconnect(self):
        self.mutate=lambda:self.word(0x08C19D4C,CONNECTION+128)
        self.assertEqual(self.call('disconnect',1),-2);self.assertEqual(self.native_calls,[])
    def test_wrong_type_pointer_is_rejected(self):
        self.word(CONNECTION,0xDEADBEEF);self.assertEqual(self.call('disconnect',1),-2)
    def test_failed_native_join_restores_the_previous_group(self):
        self.disconnected();self.result=0;self.assertEqual(self.join(),-2)
        self.assertEqual(bytes(self.m.uc.mem_read(CONNECTION+48,8)),MAIN)
    def test_no_guard_means_no_network_move(self):
        # Retain the valid bound connection while releasing the real compiled
        # gate. The original null-safe exit is simulated as a no-op callback.
        self.m.uc.mem_map(0x08A0A000,0x1000)
        self.m.uc.mem_write(0x08A0A76C,struct.pack('<II',0x03E00008,0x00001021))
        self.assertEqual(self.m.call('t6_setting_exit',(I,[U]),CHILD),0)
        self.assertEqual(self.m.call('t6_gate_reset',(I,[])),0)
        self.assertEqual(self.call('disconnect',1),-2)
        self.assertEqual(self.native_calls,[])
    def test_invalid_group_does_not_call_native_connect(self):
        self.disconnected();before=list(self.native_calls)
        for group,length in ((b'P12-4567',8),(b'12345678',0),(b'12345678',9),(b'P1\0abcde',2)):
            self.assertEqual(self.join(group,length),-1)
        self.assertEqual(self.native_calls,before)
    def test_stale_operation_number_cannot_reconnect(self):
        self.disconnected();self.assertEqual(self.join(operation=1),-2)
        self.assertEqual(self.join(operation=0),-2)
    def test_scan_or_intermediate_sdk_state_does_not_trigger_disconnect(self):
        self.sdk_state=2;self.assertEqual(self.call('disconnect',1),1)
        self.assertEqual(self.native_calls,[])
    def test_sdk_error_preserves_output_and_does_not_fabricate_callback(self):
        self.sdk_error=-77;self.assertEqual(self.observe()[0],-77)
    def test_bind_cannot_replace_an_in_flight_operation(self):
        self.call('disconnect',1);self.assertEqual(self.call('bind',CONNECTION),-2)

if __name__=='__main__':
    result=unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(ConnectionTest))
    report={'tests':result.testsRun,'passed':result.wasSuccessful(),
            'elf_sha256':hashlib.sha256((HERE/'native_connection-mips.elf').read_bytes()).hexdigest(),
            'scope':'Compiled preserving connection operations with real compiled gates and simulated SDK/callbacks',
            'live_private_group_migration_verified':False,'iso_modified':False}
    (HERE/'native-connection-mips-test-report.json').write_text(json.dumps(report,indent=2)+'\n')
    raise SystemExit(0 if result.wasSuccessful() else 1)
