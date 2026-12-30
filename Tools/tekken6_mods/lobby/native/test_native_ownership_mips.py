"""Execute read-only native ownership extraction against synthetic PSP RAM.
This tests the exact layout/bounds checks; real job scheduling is not tested.
"""
from pathlib import Path
import ctypes as ct,hashlib,json,struct,unittest
from mips_harness import MipsModule
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_A0,UC_MIPS_REG_V0
HERE=Path(__file__).resolve().parent
P,U,I=ct.c_void_p,ct.c_uint32,ct.c_int32
ROOT=0x09100000;LOBBY=0x09101000;CHILD=0x09102000;CONTEXT=0x09103000
CONNECTION=0x09104000;MANAGER=0x09105000;CORE=0x09106000
TX=0x09107000;RX=0x09108000;POOL=0x09109000
LOCAL=b'\x02\x11\x22\x33\x44\x55';PEER=b'\x02\x66\x77\x88\x99\xAA'
OTHER=b'\x02\x91\x82\x73\x64\x55';GROUP=b'T6ROOM01'
class Pair(ct.Structure):
    _fields_=[(n,U)for n in ('root','lobby','child','context','connection','core','pool',
              'root_serial','lobby_serial','child_serial')]+[('local',ct.c_ubyte*6),
              ('peer',ct.c_ubyte*6),('main_group',ct.c_ubyte*8),('main_length',U)]

class OwnershipTest(unittest.TestCase):
    def setUp(self):
        self.m=MipsModule(getattr(self,'module_path',HERE/'native_ownership-mips.elf'))
        self.m.uc.mem_map(0x09100000,0x10000);self.m.uc.mem_map(0x08C19000,0x2000)
        self.m.uc.mem_map(0x08B89000,0x1000)
        self.parameter_group=GROUP;self.statuses=[1,1];self.mac=LOCAL
        self.mutate=None;self.calls=[]
        for address in (0x08B894B8,0x08B89198,0x08C7F038):
            self.m.uc.mem_write(address,struct.pack('<II',0x03E00008,0))
        self.m.uc.hook_add(UC_HOOK_CODE,self.psp)
        for obj,type_ in ((ROOT,0x08BBFF48),(LOBBY,0x08BC0310),(CHILD,0x08BC0B10),
                          (CONNECTION,0x08BBEFB8),(TX,0x08BB88B0),(RX,0x08BB8AF8),
                          (POOL,0x08BB87C0)):self.word(obj,type_)
        for obj,serial in ((ROOT,51),(LOBBY,61),(CHILD,71)):self.word(obj+16,serial)
        for address,value in ((ROOT+132,CONTEXT),(ROOT+152,LOBBY),(ROOT+156,61),
                (LOBBY+96,CONTEXT),(LOBBY+580,10),(LOBBY+600,CHILD),(LOBBY+604,71),
                (CHILD+96,LOBBY),(0x08C19D4C,CONNECTION),(CONNECTION+12,1),
                (0x08C19D7C,MANAGER),(0x08C19D78,1),(MANAGER+8,CORE),
                (CORE+16,TX),(CORE+68,RX),(CORE+120,POOL),(TX+8,1),(RX+8,1)):
            self.word(address,value)
        self.m.uc.mem_write(TX+48,struct.pack('<H',1));self.m.uc.mem_write(RX+48,struct.pack('<H',2))
        self.m.uc.mem_write(CONNECTION+48,GROUP);self.m.uc.mem_write(0x08C19D54,LOCAL)
        self.m.uc.mem_write(0x08C19FA0,LOCAL);self.m.uc.mem_write(0x08C1A000,PEER)
    def word(self,address,value):self.m.uc.mem_write(address,struct.pack('<I',value))
    def psp(self,uc,address,size,user):
        if address not in (0x08B894B8,0x08B89198,0x08C7F038):return
        pointer=uc.reg_read(UC_MIPS_REG_A0);self.calls.append(address)
        if address==0x08B894B8:uc.mem_write(pointer,self.mac)
        elif address==0x08B89198:uc.mem_write(pointer,struct.pack('<i',self.statuses.pop(0)))
        else:
            parameter=bytearray(148);parameter[4:12]=self.parameter_group
            uc.mem_write(pointer,bytes(parameter))
            if self.mutate:self.mutate()
        uc.reg_write(UC_MIPS_REG_V0,0)
    def call(self,root=ROOT,child=CHILD,out=True):
        pair=Pair();ct.memset(ct.addressof(pair),0xA5,ct.sizeof(pair))
        before=bytes(pair)
        result=self.m.call('t6_native_accepted_pair',(I,[U,U,P]),root,child,ct.byref(pair)if out else None)
        if result<0:self.assertEqual(bytes(pair),before,'rejected snapshot must not publish partial ownership')
        return result,pair
    def rejected(self):self.assertLess(self.call()[0],0)
    def test_valid_accepted_menu_chain_and_mac_pair_is_extracted(self):
        result,pair=self.call();self.assertEqual(result,0)
        self.assertEqual((pair.root,pair.lobby,pair.child,pair.context),(ROOT,LOBBY,CHILD,CONTEXT))
        self.assertEqual((pair.connection,pair.core,pair.pool),(CONNECTION,CORE,POOL))
        self.assertEqual(bytes(pair.local),LOCAL);self.assertEqual(bytes(pair.peer),PEER)
        self.assertEqual(bytes(pair.main_group),GROUP);self.assertEqual(pair.main_length,8)
        self.assertEqual(self.calls,[0x08B894B8,0x08B89198,0x08C7F038,0x08B89198])
    def test_local_second_pair_slot_uses_the_other_mac(self):
        self.m.uc.mem_write(0x08C19FA0,PEER);self.m.uc.mem_write(0x08C1A000,LOCAL)
        result,pair=self.call();self.assertEqual(result,0);self.assertEqual(bytes(pair.peer),PEER)
    def test_null_or_out_of_ram_object_is_rejected_before_dereference(self):
        for root,child in ((0,CHILD),(ROOT,0),(0xFFFFFFFF,CHILD),(ROOT,0x0A000000-4),(ROOT+1,CHILD)):
            with self.subTest(root=root,child=child):self.assertLess(self.call(root,child)[0],0)
        self.assertEqual(self.calls,[])
    def test_missing_output_is_rejected(self):self.assertEqual(self.call(out=False)[0],-1)
    def test_inactive_or_wrong_type_root_is_rejected(self):
        self.word(ROOT,0x08BC0310);self.rejected();self.assertEqual(self.calls,[])
    def test_child_from_different_lobby_is_rejected(self):
        self.word(CHILD+96,0xFFFFFFFF);self.rejected();self.assertEqual(self.calls,[])
    def test_context_and_parent_links_must_agree(self):
        self.word(LOBBY+96,CONTEXT+16);self.rejected()
    def test_current_root_submode_must_own_this_lobby(self):
        self.word(ROOT+152,LOBBY+16);self.rejected()
    def test_parent_state_must_be_accepted_battle_setting(self):
        self.word(LOBBY+580,4);self.rejected()
    def test_serial_mismatch_rejects_reused_child_address(self):
        self.word(LOBBY+604,72);self.rejected()
    def test_serial_mismatch_rejects_reused_lobby_address(self):
        self.word(ROOT+156,62);self.rejected()
    def test_preexisting_setting_resources_prevent_double_entry(self):
        self.word(CHILD+104,0x0910F000);self.rejected()
    def test_destructive_disconnect_marker_is_not_taken_over(self):
        self.word(0x08C19D50,2);self.rejected()
    def test_pending_native_connection_operation_is_rejected(self):
        self.word(CONNECTION+8,1);self.rejected()
    def test_packet_manager_must_be_active(self):
        self.word(0x08C19D78,0);self.rejected()
    def test_wrong_pool_type_is_rejected(self):
        self.word(POOL,0x08BB8AF8);self.rejected()
    def test_reversed_receive_transmit_workers_are_rejected(self):
        self.word(CORE+16,RX);self.word(CORE+68,TX);self.rejected()
    def test_unvalidated_threaded_worker_configuration_is_rejected(self):
        self.word(TX+12,1);self.rejected()
    def test_wrong_native_port_is_rejected(self):
        self.m.uc.mem_write(RX+48,struct.pack('<H',777));self.rejected()
    def test_duplicate_pair_addresses_are_rejected(self):
        self.m.uc.mem_write(0x08C1A000,LOCAL);self.rejected()
    def test_local_device_must_be_one_of_the_accepted_pair(self):
        self.m.uc.mem_write(0x08C19FA0,OTHER);self.rejected()
    def test_wlan_mac_must_match_initialized_manager_identity(self):
        self.mac=OTHER;self.rejected()
    def test_actual_group_must_match_native_connected_name(self):
        self.parameter_group=b'WRONG001';self.rejected()
    def test_transition_between_parameter_reads_is_rejected(self):
        self.statuses=[1,0];self.rejected()
    def test_root_reuse_during_imports_does_not_publish_stale_ownership(self):
        self.mutate=lambda:self.word(ROOT+16,52);self.rejected()
    def test_connection_replacement_during_imports_is_rejected(self):
        self.mutate=lambda:self.word(0x08C19D4C,CONNECTION+64);self.rejected()
    def test_context_replacement_during_imports_is_rejected(self):
        self.mutate=lambda:self.word(ROOT+132,CONTEXT+16);self.rejected()
    def test_packet_core_replacement_during_imports_is_rejected(self):
        self.mutate=lambda:self.word(MANAGER+8,CORE+256);self.rejected()
    def test_peer_pair_change_during_imports_is_rejected(self):
        self.mutate=lambda:self.m.uc.mem_write(0x08C1A000,OTHER);self.rejected()

if __name__=='__main__':
    result=unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(OwnershipTest))
    report={'tests':result.testsRun,'passed':result.wasSuccessful(),
            'elf_sha256':hashlib.sha256((HERE/'native_ownership-mips.elf').read_bytes()).hexdigest(),
            'scope':'Compiled MIPS read-only binding validation using synthetic PSP objects and imported calls',
            'live_job_serial_layout_verified':False,'live_game_verified':False,'iso_modified':False}
    (HERE/'native-ownership-mips-test-report.json').write_text(json.dumps(report,indent=2)+'\n')
    raise SystemExit(0 if result.wasSuccessful() else 1)
