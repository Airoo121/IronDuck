"""Actual MIPS control socket/protocol wiring with simulated PSP syscalls."""
from pathlib import Path
import ast,ctypes as ct,hashlib,json,struct,sys,unittest
from mips_harness import MipsModule
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_V0
HERE=Path(__file__).resolve().parent
sys.path.insert(0,str(HERE.parent))
from protocol import Packet,Kind,private_group

# Share only the native structure declarations; do not build/load a host DLL.
tree=ast.parse((HERE/'test_protocol_native.py').read_text())
classes=[n for n in tree.body if isinstance(n,ast.ClassDef) and n.name in
         ('Action','Received','Retired','Context')]
scope={'ct':ct};exec(compile(ast.Module(body=classes,type_ignores=[]),'structures','exec'),scope)
Context,Action=scope['Context'],scope['Action']
P,U,I=ct.c_void_p,ct.c_uint32,ct.c_int32
LOCAL=b'\x02\x11\x22\x33\x44\x55';PEER=b'\x02\x66\x77\x88\x99\xAA'
OTHER=b'\x02\x10\x20\x30\x40\x50';TOKEN=bytes(range(1,17));PORT=19374
WOULD_BLOCK=ct.c_int32(0x80410709).value
def buf(raw):return (ct.c_ubyte*len(raw)).from_buffer_copy(raw)

class ControlTest(unittest.TestCase):
    def setUp(self):
        self.m=MipsModule(HERE/'control_channel-mips.elf')
        self.m.uc.mem_map(0x08B89000,0x1000)
        self.calls=[];self.incoming=[];self.create_result=41;self.send_result=0;self.delete_result=0;self.recv_error=None;self.term_result=0
        for address in (0x08B89140,0x08B89148,0x08B89150,0x08B89158,0x08B89160):
            self.m.uc.mem_write(address,struct.pack('<II',0x03E00008,0))
        self.m.uc.hook_add(UC_HOOK_CODE,self.psp,begin=0x08B89140,end=0x08B89160)
        self.ctx=Context()
        self.assertEqual(self.m.call('t6_init',(I,[P,P,P,U,P,U]),ct.byref(self.ctx),
                                    buf(LOCAL),buf(b'T6ROOM01'),8,buf(PEER),1),0)

    def psp(self,uc,address,size,user):
        if address not in (0x08B89140,0x08B89148,0x08B89150,0x08B89158,0x08B89160):return
        args=[uc.reg_read(r)for r in self.m.args]
        record={'address':address,'args':args};result=0
        if address==0x08B89140:
            record['local']=bytes(uc.mem_read(args[0],6));result=self.create_result
        elif address==0x08B89148:result=self.delete_result
        elif address==0x08B89150:result=self.term_result
        elif address==0x08B89158:
            record['peer']=bytes(uc.mem_read(args[1],6));record['wire']=bytes(uc.mem_read(args[3],args[4]));result=self.send_result
        else:
            record['capacity']=struct.unpack('<I',uc.mem_read(args[4],4))[0]
            if self.recv_error is not None:result=self.recv_error
            elif not self.incoming:result=WOULD_BLOCK
            else:
                sender,port,wire=self.incoming.pop(0)
                self.assertLessEqual(len(wire),record['capacity'])
                uc.mem_write(args[1],sender);uc.mem_write(args[2],struct.pack('<H',port))
                if wire:uc.mem_write(args[3],wire)
                uc.mem_write(args[4],struct.pack('<I',len(wire)))
        self.calls.append(record);uc.reg_write(UC_MIPS_REG_V0,result&0xFFFFFFFF)

    def call(self,name,args=(),types=()):return self.m.call('t6_control_'+name,(I,list(types)),*args)
    def open(self):self.assertEqual(self.call('open',(buf(LOCAL),),(P,)),0)
    def invitation(self):
        room=private_group(PEER.hex(),LOCAL.hex(),TOKEN)
        return Packet(Kind.INVITE,PEER.hex(),LOCAL.hex(),TOKEN,room,1).encode()
    def action(self):
        action=Action();action.kind=1
        action.peer[:]=PEER
        room=private_group(PEER.hex(),LOCAL.hex(),TOKEN)
        action.packet[:]=Packet(Kind.INVITE,LOCAL.hex(),PEER.hex(),TOKEN,room,1).encode()
        return action
    def poll(self):return self.call('poll',(ct.byref(self.ctx),100000),(P,U))

    def test_open_owns_separate_socket_port_and_buffer(self):
        self.open()
        self.assertEqual(self.call('socket'),41)
        self.assertEqual(self.calls[-1]['local'],LOCAL)
        self.assertEqual(self.calls[-1]['args'][1:4],[PORT,8192,0])
        self.assertEqual(self.call('open',(buf(LOCAL),),(P,)),-2)
        self.assertEqual(len(self.calls),1)

    def test_invalid_local_and_failed_create_never_publish_descriptor(self):
        for mac in (bytes(6),b'\xFF'*6,None):
            self.assertEqual(self.call('open',(None if mac is None else buf(mac),),(P,)),-1)
        self.assertEqual(self.calls,[])
        self.create_result=-77
        self.assertEqual(self.call('open',(buf(LOCAL),),(P,)),-77)
        self.assertEqual(self.call('socket'),0)

    def test_close_deletes_only_owned_socket_and_is_idempotent(self):
        self.open();self.assertEqual(self.call('close'),0)
        self.assertEqual(self.calls[-1]['address'],0x08B89148)
        self.assertEqual(self.calls[-1]['args'][:2],[41,0])
        self.assertEqual(self.call('close'),0)
        self.assertEqual(len(self.calls),2)

    def test_failed_delete_retains_handle_for_bounded_controller_recovery(self):
        self.open();self.delete_result=-81
        self.assertEqual(self.call('close'),-81)
        self.assertEqual(self.call('socket'),41)

    def test_native_termination_closes_control_first_and_preserves_sdk_return(self):
        self.open();self.assertEqual(self.call('adhoc_term'),0)
        self.assertEqual([c['address']for c in self.calls[-2:]],[0x08B89148,0x08B89150])
        self.assertEqual(self.call('socket'),0)

    def test_successful_global_termination_forgets_even_an_already_deleted_socket(self):
        self.open();self.delete_result=ct.c_int32(0x80410701).value
        self.assertEqual(self.call('adhoc_term'),0);self.assertEqual(self.call('socket'),0)
        # A fresh SDK may reuse41 for another owner. No late delete is issued.
        count=len(self.calls);self.assertEqual(self.call('close'),0);self.assertEqual(len(self.calls),count)
        self.open();self.assertEqual(self.call('socket'),41)

    def test_failed_termination_does_not_invent_destroyed_socket_proof(self):
        self.open();self.delete_result=-81;self.term_result=-91
        self.assertEqual(self.call('adhoc_term'),-91);self.assertEqual(self.call('socket'),41)
        self.assertEqual(self.calls[-1]['address'],0x08B89150)

    def test_unmodified_native_termination_is_still_called_without_a_control_socket(self):
        self.term_result=-91;self.assertEqual(self.call('adhoc_term'),-91)
        self.assertEqual([c['address']for c in self.calls],[0x08B89150])

    def test_send_exact_control_wire_bypasses_native_envelope(self):
        self.open();action=self.action()
        self.assertEqual(self.call('send',(ct.byref(action),),(P,)),0)
        record=self.calls[-1]
        self.assertEqual(record['peer'],PEER)
        self.assertEqual(record['wire'],bytes(action.packet))
        self.assertEqual([record['args'][i]for i in (0,2,4,5,6)],[41,PORT,64,0,1])

    def test_send_busy_is_forwarded_so_controller_can_retain_action(self):
        self.open();self.send_result=WOULD_BLOCK;action=self.action()
        self.assertEqual(self.call('send',(ct.byref(action),),(P,)),WOULD_BLOCK)

    def test_non_send_and_mismatched_destination_are_rejected(self):
        self.open();action=self.action();action.kind=4
        self.assertEqual(self.call('send',(ct.byref(action),),(P,)),-1)
        action.kind=1;action.peer[:]=OTHER
        self.assertEqual(self.call('send',(ct.byref(action),),(P,)),-1)
        self.assertEqual(len(self.calls),1)

    def test_receive_uses_actual_sender_and_feeds_compiled_coordinator(self):
        self.open();self.incoming=[(PEER,PORT,self.invitation())]
        self.assertEqual(self.poll(),0)
        self.assertEqual(self.ctx.state,2)
        self.assertEqual(bytes(self.ctx.peer),PEER)
        receives=[r for r in self.calls if r['address']==0x08B89160]
        self.assertEqual(len(receives),2)
        self.assertEqual(receives[0]['capacity'],4096)
        self.assertEqual(receives[0]['args'][5:],[0,1])

    def test_wrong_sender_port_or_length_cannot_change_state(self):
        self.open();wire=self.invitation()
        self.incoming=[(OTHER,PORT,wire),(PEER,PORT+1,wire),(PEER,PORT,wire+b'x'),
                       (PEER,PORT,b'x'*3000),(PEER,PORT,b'')]
        self.assertEqual(self.poll(),0)
        self.assertEqual(self.ctx.state,0)
        self.assertEqual(self.ctx.action_count,0)

    def test_poll_budget_prevents_a_receive_flood_from_blocking_game_frame(self):
        self.open();self.incoming=[(PEER,PORT,b'bad')]*100
        self.assertEqual(self.poll(),0)
        self.assertEqual(len(self.incoming),92)
        self.assertEqual(len([r for r in self.calls if r['address']==0x08B89160]),8)

    def test_real_socket_errors_are_not_mistaken_for_empty_queue(self):
        self.open();self.recv_error=ct.c_int32(0x80410702).value
        self.assertEqual(self.poll(),self.recv_error)
        self.assertEqual(self.ctx.state,0)
        self.recv_error=ct.c_int32(0x80400706).value
        self.assertEqual(self.poll(),self.recv_error)

    def test_closed_socket_does_not_poll_or_send(self):
        self.assertEqual(self.poll(),-2)
        action=self.action();self.assertEqual(self.call('send',(ct.byref(action),),(P,)),-2)
        self.assertEqual(self.calls,[])

if __name__=='__main__':
    result=unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(ControlTest))
    report={'tests':result.testsRun,'passed':result.wasSuccessful(),
            'elf_sha256':hashlib.sha256((HERE/'control_channel-mips.elf').read_bytes()).hexdigest(),
            'scope':'Actual MIPS control I/O and coordinator together; simulated PSP imports',
            'stock_ppsspp_transport_verified':False,'iso_modified':False}
    (HERE/'control-channel-mips-test-report.json').write_text(json.dumps(report,indent=2)+'\n')
    raise SystemExit(0 if result.wasSuccessful() else 1)
