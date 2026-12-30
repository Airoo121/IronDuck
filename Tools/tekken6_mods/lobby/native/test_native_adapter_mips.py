"""Linked production ports/controller, two CPUs; SDK/game scheduling simulated.

No port function is replaced. Networking is intercepted only at actual PSP
import stubs; the real compiled ABI bridges/coordinator/guards are executed.
"""
import ctypes as ct,hashlib,json,struct,unittest
from test_native_ownership_mips import OwnershipTest,ROOT,LOBBY,CHILD,CONTEXT,CONNECTION,CORE,POOL,LOCAL,PEER,HERE,P,U,I
from test_runtime_mips import Runtime,MAIN,TOKEN
from unicorn.mips_const import UC_MIPS_REG_A0,UC_MIPS_REG_A1,UC_MIPS_REG_A2,UC_MIPS_REG_A3,UC_MIPS_REG_T0,UC_MIPS_REG_T1,UC_MIPS_REG_T2,UC_MIPS_REG_V0
REMATCH=0x0910c000;REMATCH_CHILD=0x0910c200;NEW_CONNECTION=0x0910d000
WOULD_BLOCK=0x80410709
def buf(raw):return (ct.c_ubyte*len(raw)).from_buffer_copy(raw)
class Side(unittest.TestCase):
    module_path=HERE/'native_adapter-mips.elf'
    word=OwnershipTest.word
    def __init__(self,network,local,peer):
        super().__init__('runTest');OwnershipTest.setUp(self)
        self.net=network;self.local=local;self.peer=peer;self.now=100000
        self.sdk_state=1;self.group=MAIN;self.incoming=[];self.socket=0;self.sent=[];self.original_calls=[]
        self.native_op=None;self.auto_native=True;self.native_join_group=b'';self.fail_create=0
        self.delay_join=False;self.original_entry_count=0;self.native_dispatches=0
        self.full_cleanup_ticks=0;self.rematch_created=0;self.mutate_parameter=None
        self.sdk_list_override=None;self.abort_originals=False
        self.disconnect_gap=0
        self.sdk_error=0;self.terminate_on_cleanup=False;self.term_result=0
        self.simulate_rx_consumer=False;self.rx_consumed=0
        self.simulate_tx_cleanup=False;self.tx_retired=0
        for base,size in ((0x08A07000,0x4000),(0x08A0b000,0x1000),(0x08A10000,0x2000),
                          (0x08A00000,0x3000),(0x089BC000,0x1000),
                          (0x089FE000,0x1000),(0x08B88000,0x1000),(0x08B8F000,0x1000),(0x08BC0000,0x3000)):
            self.m.uc.mem_map(base,size)
        self.m.uc.mem_write(0x08C19D54,local);self.m.uc.mem_write(0x08C19FA0,local);self.m.uc.mem_write(0x08C1A000,peer)
        self.word(CHILD+68,8);self.word(0x08B8FC20,8);self.word(0x08BC0B10+44,0x08A09DB8)
        for vt in (0x08BC1FA0,0x08BC1ED8,0x08BC1798,0x08BC2298):self.word(vt+44,0x08A118A0)
        self.stubs={0x08B894B8,0x08B89198,0x08C7F038,0x08B891A8,0x08B89140,0x08B89148,0x08B89150,
                    0x08B89158,0x08B89160,0x08B892C0,0x08B88EC0,0x08A072D8,0x08A071E8,
                    0x08A07260,0x08A0BDA0,0x08A0A76C,0x08A09DB8,0x08A11388,0x08A10B84,
                    0x08A118A0,0x089FE060,0x089FE000,0x089FE2E4,
                    0x08A0054C,0x08A01E98,0x08A02390,0x089BC078}
        for a in self.stubs:self.m.uc.mem_write(a,struct.pack('<II',0x03E00008,0))
        self.call('root_update',ROOT);network.sides[local]=self
    def read(self,a):return struct.unpack('<I',self.m.uc.mem_read(a,4))[0]
    def runtime(self):return Runtime.from_buffer_copy(bytes(self.m.uc.mem_read(self.m.symbols['runtime'],ct.sizeof(Runtime))))
    def call(self,name,*args):return self.m.call('t6_adapter_'+name,(I,[U]*len(args)),*args)
    def accept(self,nonce=TOKEN):return self.m.call('t6_adapter_accept',(I,[U,U,P,U]),ROOT,CHILD,buf(nonce),self.now)
    def psp(self,uc,address,size,user):
        if address not in getattr(self,'stubs',()):return
        a0,a1,a2,a3,t0,t1,t2=[uc.reg_read(r)for r in (UC_MIPS_REG_A0,UC_MIPS_REG_A1,UC_MIPS_REG_A2,
            UC_MIPS_REG_A3,UC_MIPS_REG_T0,UC_MIPS_REG_T1,UC_MIPS_REG_T2)]
        result=0
        if address==0x08B894B8:uc.mem_write(a0,self.local)
        elif address==0x08B89198:
            uc.mem_write(a0,struct.pack('<i',self.sdk_state));result=self.sdk_error
        elif address==0x08C7F038:
            data=bytearray(148);data[4:12]=self.group.ljust(8,b'\0');uc.mem_write(a0,bytes(data))
            if self.mutate_parameter:self.mutate_parameter()
        elif address==0x08B891A8:
            peers=[mac for mac,s in self.net.sides.items()if mac!=self.local and s.sdk_state==1 and s.group==self.group]
            if self.sdk_list_override is not None:peers=self.sdk_list_override
            if not a1:uc.mem_write(a0,struct.pack('<I',len(peers)*152))
            else:
                capacity=self.read(a0);peers=peers[:capacity//152];data=bytearray(capacity)
                for i,mac in enumerate(peers):
                    struct.pack_into('<I',data,i*152,a1+(i+1)*152 if i+1<len(peers)else 0)
                    data[i*152+132:i*152+138]=mac;struct.pack_into('<Q',data,i*152+144,self.now or 1)
                uc.mem_write(a1,bytes(data));uc.mem_write(a0,struct.pack('<I',len(peers)*152))
        elif address==0x08B89140:
            self.assertEqual((a1,a2,a3),(19374,8192,0));self.assertEqual(bytes(uc.mem_read(a0,6)),self.local)
            result=self.fail_create or 3
            if result>0:self.socket=result
        elif address==0x08B89148:
            self.assertEqual((a0,a1),(self.socket,0));self.socket=0
        elif address==0x08B89150:
            result=self.term_result
            if not result:self.socket=0;self.incoming=[]
        elif address==0x08B89158:
            self.assertEqual((a0,a2,t0,t1,t2),(self.socket,19374,64,0,1))
            destination=bytes(uc.mem_read(a1,6));wire=bytes(uc.mem_read(a3,t0));self.sent.append(wire)
            self.net.packets.append((self.local,destination,wire))
        elif address==0x08B89160:
            self.assertEqual((a0,t1,t2),(self.socket,0,1))
            if not self.incoming:result=WOULD_BLOCK
            else:
                source,wire=self.incoming.pop(0);uc.mem_write(a1,source);uc.mem_write(a2,struct.pack('<H',19374))
                uc.mem_write(a3,wire);uc.mem_write(t0,struct.pack('<I',len(wire)))
        elif address==0x08B88EC0:result=self.now
        elif address==0x08B892C0:uc.mem_write(a0,struct.pack('<Q',self.now+10000000000))
        elif address in (0x089FE060,0x089FE000):
            self.assertEqual(a0,CONNECTION);self.native_op='disconnect'if address==0x089FE060 else'join'
            self.word(CONNECTION+8,2 if self.native_op=='disconnect'else 1)
            if self.native_op=='join':self.native_join_group=bytes(uc.mem_read(CONNECTION+48,8))
            result=1
        elif address==0x089FE2E4:
            if self.native_op and self.auto_native:
                if self.native_op=='disconnect':
                    if self.disconnect_gap:
                        self.disconnect_gap-=1;self.sdk_state=1;self.group=b''
                        uc.reg_write(UC_MIPS_REG_V0,0);return
                    self.sdk_state=0;self.group=b''
                elif not self.delay_join:self.sdk_state=1;self.group=self.native_join_group
                else:
                    uc.reg_write(UC_MIPS_REG_V0,0);return
                self.word(CONNECTION+8,0);self.word(CONNECTION+12,self.sdk_state);self.native_op=None
        else:
            self.original_calls.append((address,a0))
            if address==0x08A0BDA0:
                self.original_entry_count+=1;self.word(a0+104,0x0910e000)
            elif address==0x08A0A76C:result=3
            elif address==0x08A11388:
                if self.read(REMATCH+328)==6:
                    self.rematch_created+=1;self.word(REMATCH+348,REMATCH_CHILD);self.word(REMATCH_CHILD,0x08BC1908)
            elif address==0x08A10B84:
                self.native_dispatches+=1
                if self.read(REMATCH+328)==11:
                    self.word(CONTEXT,1000);self.word(CONTEXT+4,1003);result=3
            elif address==0x08A02390 and self.simulate_rx_consumer:
                # Model ordinary task consumption, followed separately by
                # native packet-core release. The production port never
                # frees or changes an RX node itself.
                for i in range(60):
                    node=POOL+0x13b8+0x44*i
                    if self.read(POOL+0x12c8+4*i) and self.read(node+8)==1:
                        self.word(node+8,2);self.rx_consumed+=1
            elif address==0x089BC078:
                if self.simulate_rx_consumer:
                    for i in range(60):
                        node=POOL+0x13b8+0x44*i
                        if self.read(POOL+0x12c8+4*i) and self.read(node+8)==2:
                            self.word(POOL+0x12c8+4*i,0)
                if self.simulate_tx_cleanup:
                    for i in range(60):
                        node=POOL+0xf8+0x4c*i
                        if self.read(POOL+8+4*i) and self.read(node+8)==4:
                            self.word(POOL+8+4*i,0);self.tx_retired+=1
        uc.reg_write(UC_MIPS_REG_V0,result&0xffffffff)
    def step(self,delta=20000):
        self.now+=delta;code=self.call('tick',self.now)
        if self.m.call('t6_gate_phase',(U,[]))==3:self.m.call('t6_setting_update',(I,[U]),CHILD)
        # Simulate original scheduler detaching a normally cancelled Setting.
        if self.read(CHILD+92)==1 and self.read(LOBBY+600)==CHILD:
            self.call('setting_exit',CHILD);self.word(LOBBY+600,0)
        return code
    def finish(self,role=1):
        self.call('setting_exit',CHILD);self.word(ROOT+152,REMATCH);self.word(ROOT+156,81)
        for a,v in ((REMATCH,0x08BC1558),(REMATCH+16,81),(REMATCH+96,CONTEXT),
                    (REMATCH+356,0x08BC168C),(REMATCH+328,4 if role==1 else 5),
                    (REMATCH+348,REMATCH_CHILD),(REMATCH+352,91),(REMATCH_CHILD+16,91),
                    (REMATCH_CHILD+96,REMATCH),(REMATCH_CHILD,0x08BC1FA0 if role==1 else 0x08BC1ED8),
                    (REMATCH_CHILD+68,8),(CONTEXT,1003),(CONTEXT+4,1003)):
            self.word(a,v)
        return self.call('rematch_update',REMATCH)
    def choose_rematch(self):
        self.word(REMATCH+328,6);self.word(REMATCH+348,0)
        return self.call('rematch_update',REMATCH)
    def choose_return(self):
        self.word(REMATCH+328,12);self.word(REMATCH+348,0)
        return self.call('rematch_update',REMATCH)
    def native_cleanup(self):
        if self.read(REMATCH+328)==2:
            self.full_cleanup_ticks+=1
            if self.full_cleanup_ticks>=3:
                self.sdk_state=0;self.group=b'';self.word(0x08C19D4C,0);self.word(0x08C19D78,0)
                self.call('adhoc_term')
                if self.terminate_on_cleanup:self.sdk_error=-2143220984
                self.word(REMATCH+328,11);self.word(REMATCH+348,0)
        self.call('rematch_update',REMATCH)
        if self.read(CONTEXT)==1002:
            # Original fresh BattleLobby performs connect; the controller
            # does not get to call preserving connect on the destroyed object.
            self.word(ROOT+152,LOBBY);self.word(ROOT+156,61);self.sdk_state=1;self.group=MAIN
            self.sdk_error=0
            self.word(0x08C19D4C,NEW_CONNECTION);self.word(NEW_CONNECTION,0x08BBEFB8)
            self.word(NEW_CONNECTION+12,1);self.m.uc.mem_write(NEW_CONNECTION+48,MAIN)
            self.word(0x08C19D78,1)

class Network:
    def __init__(self):self.sides={};self.packets=[];self.drop=set()
    def deliver(self):
        while self.packets:
            source,destination,wire=self.packets.pop(0)
            if wire[5]not in self.drop and destination in self.sides and self.sides[destination].socket:
                self.sides[destination].incoming.append((source,wire))
    def pump(self,count=24):
        for _ in range(count):
            for s in self.sides.values():s.step();self.deliver()

class AdapterTest(unittest.TestCase):
    def pair(self):
        n=Network();a=Side(n,LOCAL,PEER);b=Side(n,PEER,LOCAL)
        self.assertEqual(a.accept(),0);self.assertEqual(b.accept(),0);return n,a,b
    def active(self):
        n,a,b=self.pair()
        for _ in range(64):
            n.pump(1)
            if all(s.runtime().coordinator.state==10 and s.original_entry_count==1 for s in (a,b)):break
        for s in (a,b):
            self.assertEqual((s.runtime().lifecycle,s.runtime().coordinator.state),(1,10))
            self.assertEqual(s.original_entry_count,1);self.assertNotEqual(s.group,MAIN)
        self.assertEqual(a.group,b.group);return n,a,b
    def test_real_ports_complete_bilateral_private_handover_before_native_entry(self):
        n,a,b=self.active();self.assertEqual(a.group[:1],b'P')
        self.assertEqual(bytes(a.runtime().coordinator.token),bytes(b.runtime().coordinator.token))
    def test_sdk_empty_group_during_disconnect_is_deferred_without_aborting(self):
        n,a,b=self.pair();a.disconnect_gap=3;b.disconnect_gap=2
        n.pump(64)
        for s in (a,b):
            self.assertEqual((s.runtime().lifecycle,s.runtime().coordinator.state),(1,10))
            self.assertEqual(s.runtime().failure,0);self.assertEqual(s.original_entry_count,1)
    def test_timeout_before_native_entry_restores_main_lobby_after_setting_exit(self):
        n,a,b=self.pair();n.drop={1,2,5,6,7,8}
        # Keep ownership current; the bounded protocol must cancel only the
        # held Setting, wait for its ordinary exit, then remove the guard.
        for _ in range(85):n.pump(1)
        a.now+=16000000;b.now+=16000000
        n.pump(16)
        for s in (a,b):
            self.assertEqual(s.group,MAIN);self.assertEqual(s.socket,0)
            self.assertEqual(s.m.call('t6_gate_phase',(U,[])),0)
            self.assertEqual(s.original_entry_count,0)
    def test_invitation_binding_requires_the_executed_current_root(self):
        n=Network();a=Side(n,LOCAL,PEER);a.word(ROOT+16,52)
        self.assertEqual(a.accept(),-2);self.assertEqual(a.socket,0);self.assertEqual(a.original_entry_count,0)
    def test_native_ack_backlog_holds_final_control_barrier_without_disconnect(self):
        n,a,b=self.pair();b.word(POOL+8,1);n.pump(15)
        self.assertEqual((a.sdk_state,b.sdk_state),(1,1));self.assertEqual((a.group,b.group),(MAIN,MAIN))
        self.assertEqual((a.original_entry_count,b.original_entry_count),(0,0))
        b.word(POOL+8,0);n.pump(30);self.assertEqual(a.runtime().coordinator.state,10)
    def test_native_drain_over_two_seconds_keeps_bilateral_handover_alive(self):
        n,a,b=self.pair();b.word(POOL+8,1);n.pump(12)
        for _ in range(20):
            for s in (a,b):s.step(500000);n.deliver()
        for s in (a,b):
            self.assertEqual(s.runtime().lifecycle,1)
            self.assertEqual(s.original_entry_count,0);self.assertEqual(s.group,MAIN)
        self.assertEqual(b.read(b.m.symbols['t6_drain_tx']),1)
        b.word(POOL+8,0);n.pump(40)
        for s in (a,b):
            self.assertEqual(s.runtime().coordinator.state,10)
            self.assertEqual(s.original_entry_count,1);self.assertEqual(s.runtime().failure,0)
    def test_wait_services_can_consume_queued_native_rx_before_control_commit(self):
        n,a,b=self.pair()
        for i in range(25):
            b.word(POOL+0x12c8+4*i,1);b.word(POOL+0x13b8+0x44*i+8,1)
        n.pump(10);self.assertEqual(b.original_entry_count,0)
        self.assertEqual(b.read(b.m.symbols['t6_drain_rx']),25)
        b.simulate_rx_consumer=True
        b.call('service',0x0910e100)
        self.assertEqual(b.rx_consumed,25)
        self.assertEqual(b.read(POOL+0x12c8),1)
        b.call('frame')
        self.assertEqual(b.read(POOL+0x12c8),0)
        n.pump(40)
        for s in (a,b):
            self.assertEqual(s.runtime().coordinator.state,10)
            self.assertEqual(s.original_entry_count,1);self.assertEqual(s.runtime().failure,0)
    def test_initial_drain_retires_native_tx_without_blocking_control_session(self):
        n,a,b=self.pair()
        for s in (a,b):
            for i in range(10):
                node=POOL+0xf8+0x4c*i;s.word(POOL+8+4*i,1);s.word(node+8,2)
                self.assertEqual(s.m.call('t6_queue_record',(I,[U]),node),0)
        n.pump(12)
        self.assertTrue(any(s.read(s.m.symbols['t6_queue_draining'])for s in (a,b)))
        # Follower drains before ACK; leader drains after ACK before COMMIT.
        # They must not require simultaneous entry into the drain phase.
        for _ in range(6):
            for s in (a,b):
                if not s.read(s.m.symbols['t6_queue_draining']):continue
                for i in range(10):
                    if not s.read(POOL+8+4*i):continue
                    node=POOL+0xf8+0x4c*i
                    self.assertEqual(s.m.call('t6_queue_admit',(U,[U]),node),0)
                    self.assertEqual(s.read(node+8),4)
                    self.assertEqual(s.read(POOL+8+4*i),1)
                s.simulate_tx_cleanup=True;s.call('frame')
            n.pump(8)
        n.pump(40)
        for s in (a,b):
            self.assertEqual(s.runtime().coordinator.state,10)
            self.assertEqual(s.original_entry_count,1)
            self.assertEqual(s.tx_retired,10)
            self.assertEqual(s.read(s.m.symbols['t6_queue_draining']),0)
            self.assertTrue(s.sent)
    def test_failed_initial_drain_restores_main_wire_and_clears_cancel_mode(self):
        n,a,b=self.pair();b.word(POOL+8,1);n.pump(12)
        for s in (a,b):s.now+=16000000
        n.pump(16)
        for s in (a,b):
            self.assertEqual(s.runtime().lifecycle,3)
            self.assertEqual(s.m.call('t6_gate_phase',(U,[])),0)
            self.assertEqual(s.read(s.m.symbols['t6_queue_draining']),0)
            self.assertEqual(s.read(s.m.symbols['transport_state']+4),0)
            self.assertEqual(s.socket,0);self.assertEqual(s.original_entry_count,0)
    def test_pre_entry_error_cleanup_allows_another_native_acceptance(self):
        n=Network();a=Side(n,LOCAL,PEER);self.assertEqual(a.accept(),0)
        self.assertEqual(a.m.call('t6_runtime_abort',(I,[U,I,U]),a.m.symbols['runtime'],-77,a.now),-77)
        for _ in range(8):a.step()
        self.assertEqual(a.runtime().lifecycle,3)
        self.assertEqual(a.socket,0);self.assertEqual(a.m.call('t6_gate_phase',(U,[])),0)
        # Ordinary scheduler creates another Setting in the same allocation.
        a.word(CHILD+16,99);a.word(CHILD+92,0);a.word(CHILD+104,0)
        a.word(LOBBY+580,10);a.word(LOBBY+600,CHILD);a.word(LOBBY+604,99)
        self.assertEqual(a.accept(bytes(range(2,18))),0)
        self.assertEqual(a.runtime().lifecycle,1);self.assertEqual(a.runtime().failure,0)
        self.assertEqual(a.runtime().coordinator.retired_count,1)
    def test_missing_actual_peer_membership_does_not_release_character_selection(self):
        n,a,b=self.pair();a.sdk_list_override=[];n.pump(30)
        self.assertEqual(a.original_entry_count,0);self.assertEqual(a.runtime().accepted_peer_ready,0)
    def test_failed_control_socket_open_leaves_native_ownership_unarmed(self):
        n=Network();a=Side(n,LOCAL,PEER);a.fail_create=-88
        self.assertEqual(a.accept(),-88);self.assertEqual(a.m.call('t6_gate_phase',(U,[])),0)
    def test_changed_native_owner_during_imports_prevents_controller_binding(self):
        n=Network();a=Side(n,LOCAL,PEER);a.mutate_parameter=lambda:a.word(ROOT+16,52)
        self.assertEqual(a.accept(),-2);self.assertEqual(a.runtime().lifecycle,0)
    def test_native_rematch_waits_for_both_choices_and_advances_epoch(self):
        n,a,b=self.active();a.finish(1);b.finish(2);a.choose_rematch();n.pump(15)
        self.assertEqual(a.runtime().coordinator.match_id,0)
        self.assertEqual(a.rematch_created,0)
        b.choose_rematch();n.pump(30)
        for s in (a,b):
            self.assertEqual((s.runtime().coordinator.state,s.runtime().coordinator.match_id),(10,1))
            self.assertEqual(s.call('rematch_update',REMATCH),0);self.assertEqual(s.rematch_created,1)
    def test_rematch_waits_for_native_ack_pool_to_empty(self):
        n,a,b=self.active();a.finish();b.finish(2);a.choose_rematch();b.choose_rematch()
        a.word(POOL+0x12c8,1);n.pump(10)
        # The protocol may record consent before its queued ACK can be sent.
        # The native release and wire epoch must remain held on BOTH CPUs.
        for s in (a,b):
            self.assertEqual(s.read(s.m.symbols['last_epoch']),0)
            self.assertEqual(s.call('rematch_update',REMATCH),0)
            self.assertEqual(s.rematch_created,0)
        a.word(POOL+0x12c8,0);n.pump(30);self.assertEqual(a.runtime().coordinator.match_id,1)
    def test_rematch_preparing_hold_keeps_old_message_consumers_available(self):
        n,a,b=self.active();a.finish();b.finish(2);a.choose_rematch()
        self.assertEqual(a.read(a.m.symbols['rematch_hold']),1)
        before=len(a.original_calls);a.call('service',0x0910e100)
        self.assertEqual(a.original_calls[before:],[(0x08A02390,0x0910e100)])
        self.assertEqual(a.rematch_created,0)
    def test_private_return_uses_native_full_cleanup_and_fresh_lobby_connection(self):
        n,a,b=self.active();a.finish();b.finish(2);a.choose_return();b.choose_return()
        for _ in range(18):
            for s in (a,b):
                s.step();n.deliver()
                if s.read(ROOT+152)==REMATCH:s.native_cleanup()
        for s in (a,b):
            self.assertEqual(s.runtime().lifecycle,3)
            self.assertEqual(s.group,MAIN);self.assertEqual(s.socket,0)
            self.assertEqual(s.read(0x08C19D4C),NEW_CONNECTION)
            self.assertGreater(s.native_dispatches,0)
    def test_early_sdk_disconnect_does_not_complete_native_full_return(self):
        n,a,b=self.active();a.finish();b.finish(2);a.choose_return();b.choose_return();n.pump(3)
        for s in (a,b):
            self.assertEqual(s.read(s.m.symbols['full_return']),1)
            s.sdk_state=0;s.group=b'';s.word(CONNECTION+12,0)
        n.pump(4)
        for s in (a,b):
            self.assertEqual(s.runtime().coordinator.state,12)
            self.assertEqual(s.runtime().callback_kind,4)
    def test_return_reinitializes_main_after_native_adhocctl_termination(self):
        n,a,b=self.active();a.finish();b.finish(2)
        a.terminate_on_cleanup=b.terminate_on_cleanup=True
        a.choose_return();b.choose_return()
        for _ in range(18):
            for s in (a,b):
                s.step();n.deliver()
                if s.read(ROOT+152)==REMATCH:s.native_cleanup()
        for s in (a,b):
            self.assertEqual(s.runtime().lifecycle,3);self.assertEqual(s.runtime().failure,0)
            self.assertEqual(s.group,MAIN);self.assertEqual(s.socket,0)
            self.assertEqual(s.m.call('t6_gate_phase',(U,[])),0)
    def test_new_pool_binding_in_private_session_enables_freshness_filter(self):
        n,a,b=self.active();self.assertEqual(a.call('pool_created',CORE,POOL),0)
        self.assertEqual(a.m.call('t6_queue_filter_enabled',(U,[])),1)
    def test_unowned_pool_creation_is_rejected_without_rebinding(self):
        n,a,b=self.active();self.assertEqual(a.call('pool_created',CORE+32,POOL),-2)
    def test_root_exit_invalidates_rematch_ownership_without_dereferencing_old_child(self):
        n,a,b=self.active();a.finish();a.call('root_destructor_a',ROOT)
        self.assertEqual(a.call('rematch_update',REMATCH),-2)

    def test_native_error_shutdown_without_results_retires_session_before_lobby_socket_reuse(self):
        n,a,b=self.active()
        for s in (a,b):
            s.call('setting_exit',CHILD)
            # Original native error path has terminated its networking, without
            # ever constructing a result/rematch parent. The wrapper surrounds
            # the actual SDK termination, not a guessed scene-address scan.
            self.assertEqual(s.call('adhoc_term'),0)
            self.assertEqual(s.runtime().lifecycle,3);self.assertEqual(s.socket,0)
            self.assertEqual(s.runtime().failure,-2)
            self.assertEqual(s.m.call('t6_gate_phase',(U,[])),0)
            self.assertEqual(s.read(s.m.symbols['transport_state']+4),0)
            self.assertEqual(s.read(s.m.symbols['failure_stage']),4)
            before=len(s.original_calls);s.call('service',0x0910e100)
            self.assertEqual(s.original_calls[before:],[(0x08A02390,0x0910e100)])
            # Recreated objects can reuse their old addresses with NEW serials.
            s.group=MAIN;s.word(CONNECTION+8,0);s.word(CONNECTION+12,1)
            s.m.uc.mem_write(CONNECTION+48,MAIN)
            for address,value in ((ROOT+16,52),(ROOT+152,LOBBY),(ROOT+156,62),
                                  (LOBBY+16,62),(LOBBY+600,CHILD),(LOBBY+604,72),
                                  (CHILD+16,72),(CHILD+104,0),(CHILD+108,0),(CHILD+92,0)):
                s.word(address,value)
            s.call('root_update',ROOT)
            self.assertEqual(s.accept(bytes(reversed(TOKEN))),0)
        n.pump(64)
        for s in (a,b):self.assertEqual((s.runtime().lifecycle,s.runtime().coordinator.state),(1,10))

    def test_failed_sdk_termination_never_releases_a_private_session(self):
        n,a,b=self.active();a.call('setting_exit',CHILD);a.term_result=-91
        self.assertEqual(a.call('adhoc_term'),-91)
        self.assertEqual(a.runtime().lifecycle,1);self.assertEqual(a.m.call('t6_gate_phase',(U,[])),4)

    def test_termination_cannot_release_an_owned_unexited_setting(self):
        n,a,b=self.active();self.assertEqual(a.call('adhoc_term'),0)
        self.assertEqual(a.runtime().lifecycle,1)
        self.assertEqual(a.read(a.m.symbols['owned_child']),CHILD)
        self.assertEqual(a.m.call('t6_gate_phase',(U,[])),4)

if __name__=='__main__':
    result=unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(AdapterTest))
    report={'tests':result.testsRun,'passed':result.wasSuccessful(),
            'elf_sha256':hashlib.sha256((HERE/'native_adapter-mips.elf').read_bytes()).hexdigest(),
            'scope':'Linked production adapter/controller/guards with two emulated CPUs; SDK and native scheduling are simulated',
            'test_ports_linked':False,'live_private_handover_verified':False,'iso_modified':False}
    (HERE/'native-adapter-mips-test-report.json').write_text(json.dumps(report,indent=2)+'\n')
    raise SystemExit(0 if result.wasSuccessful() else 1)
