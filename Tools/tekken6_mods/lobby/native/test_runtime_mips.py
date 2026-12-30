"""Actual MIPS runtime/coordinator, simulated native ownership and networking.

No real game, relay, syscall, scheduler or native cleanup is exercised here.
The ports intentionally cannot be used as a game adapter.
"""
from pathlib import Path
import ast,ctypes as ct,hashlib,json,struct,sys,unittest
from mips_harness import MipsModule
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_V0
HERE=Path(__file__).resolve().parent
sys.path.insert(0,str(HERE.parent))
from protocol import Packet,Kind,private_group
tree=ast.parse((HERE/'test_protocol_native.py').read_text())
classes=[n for n in tree.body if isinstance(n,ast.ClassDef) and n.name in
         ('Action','Received','Retired','Context')]
scope={'ct':ct};exec(compile(ast.Module(body=classes,type_ignores=[]),'structures','exec'),scope)
Context,Action=scope['Context'],scope['Action']
P,U,I=ct.c_void_p,ct.c_uint32,ct.c_int32
class Runtime(ct.Structure):
    _fields_=[('coordinator',Context),('pending',Action)]+[(n,U) for n in
        ('lifecycle','child','pending_valid','pending_since','callback_kind','callback_operation',
         'observed_connected','now','cleanup_deadline','has_now','accepted_peer_ready',
         'acceptance_deadline','waiting_invite')]+[('failure',I)]
class Observation(ct.Structure):
    _fields_=[('connected',I),('group',ct.c_ubyte*8),('group_length',U),
              ('peer_ready',U),('member_count',U),('members',(ct.c_ubyte*6)*32)]
LEFT=b'\x02\x11\x22\x33\x44\x55';RIGHT=b'\x02\x66\x77\x88\x99\xAA'
OTHER=b'\x02\x90\x80\x70\x60\x50';TOKEN=bytes(range(1,17));MAIN=b'T6ROOM01'
def buf(raw):return (ct.c_ubyte*len(raw)).from_buffer_copy(raw)

class Client:
    def __init__(self,local,peer):
        self.m=MipsModule(HERE/'runtime-mips.elf');self.r=Runtime()
        self.local,self.peer=local,peer;self.now=100000;self.nonce=TOKEN
        self.connected=1;self.group=MAIN;self.peer_ready=True;self.members=[peer]
        self.calls=[];self.outgoing=[];self.results={};self.drop=set();self.starts=0;self.rematches=0
        names=('send','hold','disconnect','join','start','rematch','main','offline','reject')
        self.ports={self.m.symbols['t6_port_'+n]:n for n in names}
        assert len(self.ports)==len(names)
        for address in self.ports:self.m.uc.mem_write(address,struct.pack('<II',0x03E00008,0))
        self.m.uc.hook_add(UC_HOOK_CODE,self.port,begin=min(self.ports),end=max(self.ports))
        assert self.call('size',(),())==ct.sizeof(Runtime)
    def port(self,uc,address,size,user):
        if address not in self.ports:return
        name=self.ports[address];args=[uc.reg_read(r)for r in self.m.args[:4]]
        result=self.results.get(name,0);record={'kind':name,'args':args,'result':result}
        if name=='send':
            action=Action.from_buffer_copy(bytes(uc.mem_read(args[0],ct.sizeof(Action))))
            wire=bytes(action.packet);record['packet_kind']=wire[5];record['wire']=wire
            if result==0 and wire[5] not in self.drop:self.outgoing.append(wire)
        elif name=='disconnect' and result==0:self.connected=0;self.group=b''
        elif name=='join':
            record['group']=bytes(uc.mem_read(args[1],8));record['length']=args[2]
            if result==0:self.connected=1;self.group=record['group'][:args[2]]
        elif name=='start' and result==0:self.starts+=1
        elif name=='rematch' and result==0:self.rematches+=1
        self.calls.append(record);uc.reg_write(UC_MIPS_REG_V0,result&0xFFFFFFFF)
    def call(self,name,args,types):
        return self.m.call('t6_runtime_'+name,(I,list(types)),*args)
    def bind(self):
        return self.call('bind',(ct.byref(self.r),0x09100000,buf(self.local),buf(self.peer),
                        buf(MAIN),8,buf(self.nonce),self.now),(P,U,P,P,P,U,P,U))
    def observation(self):
        o=Observation();o.connected=self.connected;o.group[:]=self.group.ljust(8,b'\0')
        o.group_length=len(self.group);o.peer_ready=self.peer_ready;o.member_count=len(self.members)
        for i,mac in enumerate(self.members):o.members[i][:]=mac
        return o
    def step(self,delta=1000,observation=True):
        self.now=(self.now+delta)&0xFFFFFFFF
        o=self.observation() if observation else None
        return self.call('step',(ct.byref(self.r),None if o is None else ct.byref(o),self.now),(P,P,U))
    def receive(self,wire,sender):
        return self.call('receive',(ct.byref(self.r),buf(wire),len(wire),buf(sender),self.now),(P,P,U,P,U))
    def event(self,name):return self.call(name,(ct.byref(self.r),self.now),(P,U))
    def wire(self,kind,seq=1,token=TOKEN,sender=None,match=0):
        sender=sender or self.peer
        return Packet(kind,sender.hex(),self.local.hex(),token,
                      private_group(sender.hex(),self.local.hex(),token),seq,match).encode()

class RuntimeTest(unittest.TestCase):
    def client(self,local=LEFT,peer=RIGHT):
        c=Client(local,peer);self.assertEqual(c.bind(),0);return c
    def pair(self):return self.client(),self.client(RIGHT,LEFT)
    def pump(self,left,right,count=12,delta=100000):
        for _ in range(count):
            for source,target in ((left,right),(right,left)):
                source.step(delta)
                while source.outgoing:
                    self.assertGreaterEqual(target.receive(source.outgoing.pop(0),source.local),0)
    def active(self):
        left,right=self.pair();self.pump(left,right)
        self.assertEqual((left.r.coordinator.state,right.r.coordinator.state),(10,10))
        self.assertEqual((left.starts,right.starts),(1,1));return left,right
    def test_accepted_pair_uses_complete_bilateral_handover_before_start(self):
        left,right=self.active()
        for c in (left,right):
            kinds=[a['kind']for a in c.calls]
            self.assertEqual(kinds[0],'hold')
            self.assertLess(kinds.index('disconnect'),kinds.index('join'))
            self.assertLess(kinds.index('join'),kinds.index('start'))
            self.assertEqual(c.group,bytes(c.r.coordinator.room))
            self.assertNotEqual(c.group,MAIN)
        self.assertEqual(left.group,right.group)
    def test_final_commit_ack_must_be_sent_before_disconnect(self):
        left,right=self.active()
        events=right.calls
        ack=next(i for i,a in enumerate(events)if a['kind']=='send' and a['packet_kind']==8)
        disconnected=next(i for i,a in enumerate(events)if a['kind']=='disconnect')
        self.assertLess(ack,disconnected)
    def test_would_block_send_stays_at_head_and_does_not_disconnect(self):
        c=self.client();c.results['send']=1;c.step();c.step()
        self.assertEqual(c.r.pending.kind,1);self.assertEqual(c.r.pending_valid,1)
        self.assertNotIn('disconnect',[a['kind']for a in c.calls])
        c.results['send']=0;c.step()
        self.assertEqual(len(c.outgoing),1)
    def test_native_drain_wait_does_not_use_socket_backpressure_deadline(self):
        c=self.client();c.results['send']=2;c.step();c.step(2500000)
        self.assertEqual(c.r.lifecycle,1);self.assertEqual(c.r.failure,0)
        self.assertEqual(c.r.pending.kind,1);self.assertEqual(c.r.pending_valid,1)
        c.results['send']=0;c.step()
        self.assertGreaterEqual(len(c.outgoing),1)
        self.assertTrue(all(w[5]==Kind.INVITE for w in c.outgoing))
    def test_native_drain_wait_still_has_a_bounded_deadline(self):
        c=self.client();c.results['send']=2;c.step();c.step(15000000)
        self.assertEqual(c.r.lifecycle,2);self.assertLess(c.r.failure,0)
    def test_send_backpressure_timeout_releases_only_after_port_confirms_cleanup(self):
        c=self.client();c.results['send']=1;c.step()
        self.assertLess(c.step(2000000),0);self.assertEqual(c.r.lifecycle,2)
        self.assertNotIn('start',[a['kind']for a in c.calls])
        c.step();self.assertEqual(c.r.lifecycle,3)
        self.assertEqual(c.calls[-1]['kind'],'offline')
    def test_proven_recovery_allows_rebind_and_retires_failed_token(self):
        c=self.client();c.results['send']=-77;c.step();c.step()
        self.assertEqual(c.r.lifecycle,3);self.assertEqual(c.r.failure,-77)
        self.assertEqual((c.r.child,c.r.pending_valid,c.r.callback_kind),(0,0,0))
        c.results['send']=0;c.nonce=bytes(range(2,18))
        self.assertEqual(c.bind(),0);self.assertEqual(c.r.failure,0)
        self.assertEqual(c.r.coordinator.retired_count,1)
        self.assertEqual(bytes(c.r.coordinator.retired[0].token),TOKEN)
        self.assertEqual(c.receive(c.wire(Kind.INVITE),c.peer),1)
    def test_unproved_cleanup_refuses_rebind(self):
        c=self.client();c.results['send']=-88;c.results['offline']=1;c.step()
        c.step(c.r.cleanup_deadline-c.now)
        self.assertEqual(c.r.lifecycle,4);self.assertEqual(c.bind(),-2)
    def test_send_failure_enters_owned_cleanup_immediately(self):
        c=self.client();c.results['send']=-77
        self.assertEqual(c.step(),-77);self.assertEqual(c.r.failure,-77)
        self.assertEqual(c.r.lifecycle,2);self.assertEqual(c.calls[-1]['kind'],'hold')
    def test_cleanup_retry_is_bounded_and_never_releases_uncertain_ownership(self):
        c=self.client();c.results['send']=-88;c.results['offline']=1;c.step()
        deadline=c.r.cleanup_deadline;c.step();self.assertEqual(c.r.lifecycle,2)
        c.step(deadline-c.now);self.assertEqual(c.r.lifecycle,4)
        self.assertNotEqual(c.r.child,0)
        self.assertNotIn('main',[a['kind']for a in c.calls])
    def test_unmodified_opponent_times_out_on_both_canonical_roles(self):
        for local,peer in ((LEFT,RIGHT),(RIGHT,LEFT)):
            with self.subTest(role=local.hex()):
                c=self.client(local,peer);c.step(15000000)
                self.assertEqual(c.r.lifecycle,3)
                self.assertEqual(c.calls[-1]['kind'],'main')
                self.assertNotIn('disconnect',[a['kind']for a in c.calls])
    def test_third_party_control_invitation_cannot_create_native_acceptance(self):
        c=self.client(RIGHT,LEFT)
        self.assertEqual(c.receive(c.wire(Kind.INVITE,sender=OTHER),OTHER),1)
        c.step();self.assertEqual(c.r.coordinator.state,0)
        self.assertEqual([a['kind']for a in c.calls],['hold'])
    def test_actual_peer_readiness_is_required_to_resume_character_selection(self):
        left,right=self.pair();left.peer_ready=False;right.peer_ready=False
        self.pump(left,right);self.assertEqual((left.starts,right.starts),(0,0))
        self.assertEqual((left.r.pending.kind,right.r.pending.kind),(6,6))
        left.peer_ready=right.peer_ready=True;self.pump(left,right,2)
        self.assertEqual((left.starts,right.starts),(1,1))
    def test_leave_cancels_start_waiting_for_membership(self):
        left,right=self.pair();left.peer_ready=False;self.pump(left,right)
        self.assertEqual(left.starts,0);self.assertEqual(left.r.pending.kind,6)
        self.assertEqual(left.event('leave'),0);self.pump(left,right)
        self.assertEqual(left.starts,0);self.assertEqual(left.r.lifecycle,3)
        self.assertEqual(left.group,MAIN)
    def test_private_third_member_causes_return_without_start(self):
        left,right=self.pair();left.peer_ready=False;self.pump(left,right)
        left.members.append(OTHER);self.pump(left,right)
        self.assertEqual(left.starts,0);self.assertEqual(left.r.lifecycle,3)
        self.assertIn('reject',[a['kind']for a in left.calls])
    def test_rematch_requires_both_requests_and_increments_same_epoch(self):
        left,right=self.active()
        self.assertEqual(left.event('finished'),0);self.assertEqual(right.event('finished'),0)
        self.assertEqual(left.event('rematch'),0);self.pump(left,right,2)
        self.assertEqual((left.rematches,right.rematches),(0,0))
        self.assertEqual(right.event('rematch'),0);self.pump(left,right)
        self.assertEqual((left.rematches,right.rematches),(1,1))
        self.assertEqual((left.r.coordinator.match_id,right.r.coordinator.match_id),(1,1))
        self.assertEqual(left.group,right.group)
        self.assertEqual(sum(a['kind']=='disconnect' for a in left.calls),1)
    def test_private_leave_restores_exact_main_group_on_both_devices(self):
        left,right=self.active();self.assertEqual(left.event('leave'),0);self.pump(left,right)
        self.assertEqual((left.group,right.group),(MAIN,MAIN))
        self.assertEqual((left.r.lifecycle,right.r.lifecycle),(3,3))
        for c in (left,right):self.assertEqual(c.calls[-1]['kind'],'main')
    def test_main_resume_waits_for_safe_native_child_cleanup(self):
        c=self.client(RIGHT,LEFT);c.results['main']=1;c.step(15000000)
        self.assertEqual(c.r.lifecycle,1);self.assertNotEqual(c.r.child,0)
        c.results['main']=0;c.step();self.assertEqual(c.r.lifecycle,3)
        self.assertEqual(c.r.child,0)
    def test_wrong_actual_group_after_join_does_not_start(self):
        left,right=self.pair()
        # Intercept join before next observation, replacing the actual room.
        for _ in range(12):
            for source,target in ((left,right),(right,left)):
                if source.r.callback_kind==5:source.group=b'WRONG001'
                source.step()
                while source.outgoing:target.receive(source.outgoing.pop(0),source.local)
        self.assertEqual((left.starts,right.starts),(0,0))
    def test_unexpected_group_change_in_active_room_begins_return(self):
        left,right=self.active();left.group=b'WRONG002';left.step()
        self.assertEqual(left.r.coordinator.state,12)
        self.assertIn('disconnect',[a['kind']for a in left.calls[-4:]])
    def test_disconnect_retry_cannot_fabricate_completion_callback(self):
        left,right=self.pair();left.results['disconnect']=1;self.pump(left,right,5)
        self.assertEqual(left.r.callback_kind,0)
        self.assertEqual(left.r.pending.kind,4)
        self.assertEqual(left.group,MAIN)
        left.results['disconnect']=0;self.pump(left,right)
        self.assertEqual(left.starts,1)
    def test_backwards_clock_does_not_apply_network_operations(self):
        c=self.client();calls=len(c.calls)
        self.assertEqual(c.step(-1),-3);self.assertEqual(len(c.calls),calls)
    def test_low_clock_wrap_does_not_trigger_early_timeout(self):
        c=Client(LEFT,RIGHT);c.now=0xFFFFF000;self.assertEqual(c.bind(),0)
        self.assertEqual(c.step(10000),0);self.assertEqual(c.r.lifecycle,1)
        self.assertEqual(c.r.coordinator.state,1)
    def test_missing_status_sample_never_satisfies_membership_gate(self):
        left,right=self.pair();left.peer_ready=False;self.pump(left,right)
        left.step(observation=False);self.assertEqual(left.starts,0)
        self.assertEqual(left.r.accepted_peer_ready,0)
    def test_unsolicited_disconnect_does_not_complete_queued_tagged_request(self):
        left,right=self.pair();left.results['disconnect']=1;self.pump(left,right,5)
        self.assertEqual(left.r.pending.kind,4);self.assertEqual(left.r.callback_kind,0)
        left.connected=0;left.group=b''
        self.assertLess(left.step(),0);self.assertEqual(left.r.lifecycle,2)
        self.assertNotIn('join',[a['kind']for a in left.calls])
    def test_delayed_invitation_from_retired_session_is_rejected_after_rebind(self):
        left,right=self.active();left.event('leave');self.pump(left,right)
        self.assertEqual(right.r.lifecycle,3);self.assertGreater(right.r.coordinator.retired_count,0)
        right.nonce=bytes(range(17,33));self.assertEqual(right.bind(),0)
        self.assertGreater(right.r.coordinator.retired_count,0)
        self.assertEqual(right.receive(right.wire(Kind.INVITE),LEFT),1)
        self.assertEqual(right.r.coordinator.state,0)
    def test_new_accepted_session_after_return_uses_new_token_and_can_start(self):
        left,right=self.active();old_group=left.group;left.event('leave');self.pump(left,right)
        for c in (left,right):
            c.nonce=bytes(range(17,33));self.assertEqual(c.bind(),0)
        self.pump(left,right)
        self.assertEqual((left.starts,right.starts),(2,2))
        self.assertEqual(left.group,right.group);self.assertNotEqual(left.group,old_group)
    def test_corrupt_retired_ring_bounds_do_not_overread_during_rebind(self):
        c=self.client(RIGHT,LEFT);c.step(15000000);self.assertEqual(c.r.lifecycle,3)
        c.r.coordinator.retired_count=9;calls=len(c.calls)
        self.assertEqual(c.bind(),-1);self.assertEqual(len(c.calls),calls)

if __name__=='__main__':
    result=unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(RuntimeTest))
    report={'tests':result.testsRun,'passed':result.wasSuccessful(),
            'elf_sha256':hashlib.sha256((HERE/'runtime-mips.elf').read_bytes()).hexdigest(),
            'scope':'Compiled MIPS runtime and coordinator with simulated native ports/ownership/network',
            'native_game_adapter_implemented':False,'live_game_verified':False,'iso_modified':False}
    (HERE/'runtime-mips-test-report.json').write_text(json.dumps(report,indent=2)+'\n')
    raise SystemExit(0 if result.wasSuccessful() else 1)
