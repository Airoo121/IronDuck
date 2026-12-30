"""Run the installed bridges and queue/network hooks in the unified binary."""
import ctypes as ct,hashlib,json,struct,unittest
import test_transport_mips as transport
import test_queue_guard_mips as queue
import test_native_adapter_mips as adapter
from mips_harness import MipsModule
from unicorn.mips_const import *
from unicorn import UC_HOOK_CODE
HERE=adapter.HERE;ELF=HERE/'native_adapter-mips.elf';I,U=adapter.I,adapter.U

class TransportHooks(transport.TransportTest):
    module_path=ELF
    def test_eabi_native_create_has_own_home_area_and_preserves_all_arguments(self):
        self.result=42
        result=self.module.call('t6_eabi_native_create',transport.CREATE,self.local,2,1024,17,eabi=True)
        self.assertEqual(result,42)
        self.assertEqual(self.imports[-1]['arguments'][1:4],[2,1056,17])

class QueueHooks(queue.QueueGuardTest):
    module_path=ELF

class AdapterBridges(unittest.TestCase):
    def side(self):return adapter.Side(adapter.Network(),adapter.LOCAL,adapter.PEER)
    def test_executed_root_and_setting_bridges_forward_eabi_arguments(self):
        s=self.side()
        self.assertEqual(s.m.call('t6_adapter_root_update_eabi',(I,[U]),adapter.ROOT,eabi=True),0)
        self.assertEqual(s.m.call('t6_adapter_setting_entry_eabi',(I,[U]),adapter.CHILD,eabi=True),0)
        self.assertEqual(s.runtime().lifecycle,1);self.assertEqual(s.original_entry_count,0)
        self.assertEqual(s.m.call('t6_adapter_setting_draw_eabi',(I,[U]),adapter.CHILD,eabi=True),0)
        self.assertEqual(s.m.call('t6_adapter_setting_update_eabi',(I,[U]),adapter.CHILD,eabi=True),0)
    def test_setting_exit_bridge_preserves_original_result_and_releases_owned_child(self):
        s=self.side();self.assertEqual(s.accept(),0)
        self.assertEqual(s.m.call('t6_adapter_setting_exit_eabi',(I,[U]),adapter.CHILD,eabi=True),3)
        self.assertEqual(s.read(s.m.symbols['owned_child']),0)
    def test_destructor_bridges_clear_current_owner_before_native_destructor(self):
        for suffix,address in [('a',0x08A071E8),('b',0x08A07260)]:
            s=self.side()
            self.assertEqual(s.m.call('t6_adapter_root_destructor_'+suffix+'_eabi',(I,[U]),adapter.ROOT,eabi=True),0)
            self.assertEqual(s.read(s.m.symbols['root_cache']),0)
            self.assertEqual(s.original_calls[-1],(address,adapter.ROOT))
    def test_native_termination_bridge_preserves_original_sdk_status_and_caller_frame(self):
        s=self.side();s.term_result=-91
        self.assertEqual(s.m.call('t6_adapter_adhoc_term_eabi',(I,[]),eabi=True),-91)
        self.assertEqual(s.runtime().lifecycle,0)
    def test_pool_hook_preserves_original_ref_increment_and_volatile_state(self):
        s=self.side();m=s.m
        m.uc.mem_map(0x089B6000,0x1000)
        # Exact TEST37 body: lw v0,4(a0); addiu v0,v0,1; jr ra; sw v0,4(a0).
        m.uc.mem_write(0x089B6E5C,struct.pack('<4I',0x8C820004,0x24420001,0x03E00008,0xAC820004))
        s.word(adapter.POOL+4,1)
        regs=[UC_MIPS_REG_AT,UC_MIPS_REG_V0,UC_MIPS_REG_V1,UC_MIPS_REG_A0,UC_MIPS_REG_A1,
              UC_MIPS_REG_A2,UC_MIPS_REG_A3,UC_MIPS_REG_T0,UC_MIPS_REG_T1,UC_MIPS_REG_T2,
              UC_MIPS_REG_T3,UC_MIPS_REG_T4,UC_MIPS_REG_T5,UC_MIPS_REG_T6,UC_MIPS_REG_T7,
              UC_MIPS_REG_T8,UC_MIPS_REG_T9,UC_MIPS_REG_HI,UC_MIPS_REG_LO,UC_MIPS_REG_S6,UC_MIPS_REG_S7]
        before={r:0x12340000+i*17 for i,r in enumerate(regs)}
        before.update({UC_MIPS_REG_A0:adapter.POOL,UC_MIPS_REG_S6:adapter.POOL,UC_MIPS_REG_S7:adapter.CORE,
                       UC_MIPS_REG_SP:m.STACK,UC_MIPS_REG_RA:m.RETURN})
        for r,v in before.items():m.uc.reg_write(r,v)
        m.uc.emu_start(m.symbols['t6_adapter_pool_hook'],m.RETURN,count=100000)
        self.assertEqual(m.uc.reg_read(UC_MIPS_REG_PC),m.RETURN)
        for r,v in before.items():self.assertEqual(m.uc.reg_read(r),2 if r==UC_MIPS_REG_V0 else v)
        self.assertEqual(s.read(adapter.POOL+4),2)
        self.assertEqual(s.read(m.symbols['pool_base']),adapter.POOL)
        self.assertEqual(s.read(m.symbols['bound_pool']),adapter.POOL)
    def test_telemetry_ring_has_no_player_identity_and_is_bounded(self):
        s=self.side();address=s.m.symbols['t6_adapter_record']
        self.assertEqual(address,0x08C7ED00)
        for _ in range(40):s.call('root_update',adapter.ROOT)
        data=bytes(s.m.uc.mem_read(address,688));header=struct.unpack_from('<28I',data)
        self.assertEqual(header[:2],(0x41523654,3))
        self.assertEqual(header[3],41);self.assertLessEqual(header[23],16);self.assertLess(header[24],16)
        self.assertNotIn(adapter.LOCAL,data);self.assertNotIn(adapter.PEER,data)

if __name__=='__main__':
    suite=unittest.TestSuite(unittest.defaultTestLoader.loadTestsFromTestCase(c)for c in (TransportHooks,QueueHooks,AdapterBridges))
    result=unittest.TextTestRunner(verbosity=2).run(suite)
    report={'tests':result.testsRun,'passed':result.wasSuccessful(),'elf_sha256':hashlib.sha256(ELF.read_bytes()).hexdigest(),
            'scope':'Actual installed EABI/O32, transport, queue and pool bridges in unified controller; PSP imports simulated',
            'native_pool_refcount_body_executed':True,'live_game_verified':False}
    (HERE/'adapter-hooks-mips-test-report.json').write_text(json.dumps(report,indent=2)+'\n')
    raise SystemExit(0 if result.wasSuccessful()else 1)
