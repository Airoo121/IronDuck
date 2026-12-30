"""Execute the diagnostic hooks and ABI bridges with simulated originals."""
from pathlib import Path
import ctypes as ct,hashlib,json,struct,unittest
from test_native_ownership_mips import OwnershipTest,ROOT,CHILD,HERE,U,I
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_A0,UC_MIPS_REG_V0

class ProbeTest(unittest.TestCase):
    module_path=HERE/'native_probe-mips.elf'
    word=OwnershipTest.word
    psp=OwnershipTest.psp
    def setUp(self):
        OwnershipTest.setUp(self);self.statuses=[1]*30;self.native_calls=[]
        self.m.uc.mem_map(0x08A07000,0x1000);self.m.uc.mem_map(0x08A0B000,0x1000)
        self.originals={0x08A072D8,0x08A0BDA0,0x08A071E8,0x08A07260}
        for address in self.originals:self.m.uc.mem_write(address,struct.pack('<II',0x03E00008,0))
        self.m.uc.hook_add(UC_HOOK_CODE,self.native)
    def native(self,uc,address,size,user):
        if address not in self.originals:return
        self.native_calls.append((address,uc.reg_read(UC_MIPS_REG_A0)))
        uc.reg_write(UC_MIPS_REG_V0,77)
    def call(self,name,object_):
        self.m.uc.mem_write(self.m.STACK,b'\x5A'*16)
        result=self.m.call('t6_probe_'+name+'_eabi',(I,[U]),object_,eabi=True)
        self.assertEqual(bytes(self.m.uc.mem_read(self.m.STACK,16)),b'\x5A'*16,
                         'EABI caller locals must not be used as an O32 home area')
        return result
    def record(self):return bytes(self.m.uc.mem_read(0x08C7E000,132))
    def integer(self,offset):return struct.unpack_from('<I',self.record(),offset)[0]
    def test_root_hook_calls_original_once_with_result_and_publishes_actual_group(self):
        self.assertEqual(self.call('root_update',ROOT),77)
        self.assertEqual(self.native_calls,[(0x08A072D8,ROOT)])
        self.assertEqual(self.integer(0),0x52503654);self.assertEqual(self.integer(8),0)
        self.assertEqual(self.integer(12),1);self.assertEqual(self.record()[40:48],b'T6ROOM01')
        self.assertEqual(self.integer(48),8)
    def test_entry_preserves_original_and_records_valid_accepted_pair(self):
        self.call('root_update',ROOT);self.assertEqual(self.call('setting_entry',CHILD),77)
        self.assertEqual(self.native_calls[-1],(0x08A0BDA0,CHILD))
        self.assertEqual(self.integer(16),1);self.assertEqual(self.integer(36),0)
        self.assertEqual([self.integer(o)for o in (116,120,124,128)],[61,61,71,71])
    def test_failed_binding_still_calls_original_exactly_once(self):
        self.call('root_update',ROOT);self.word(CHILD+104,0x0910F000)
        self.assertEqual(self.call('setting_entry',CHILD),77)
        self.assertEqual(self.integer(36),0xFFFFFFFE)
        self.assertEqual(sum(a==0x08A0BDA0 for a,o in self.native_calls),1)
    def test_entry_without_executed_root_never_claims_ownership(self):
        self.assertEqual(self.call('setting_entry',CHILD),77)
        self.assertEqual(self.integer(36),0xFFFFFFFE);self.assertEqual(self.calls,[])
    def test_both_destructor_paths_invalidate_cached_root(self):
        for name,address in (('root_destructor_a',0x08A071E8),('root_destructor_b',0x08A07260)):
            with self.subTest(path=name):
                self.setUp();self.call('root_update',ROOT)
                sdk_calls=len(self.calls);self.assertEqual(self.call(name,ROOT),77)
                self.assertEqual(self.native_calls[-1],(address,ROOT))
                self.call('setting_entry',CHILD);self.assertEqual(self.integer(36),0xFFFFFFFE)
                self.assertEqual(len(self.calls),sdk_calls)
    def test_root_reuse_invalidates_earlier_callback_identity(self):
        self.call('root_update',ROOT);self.word(ROOT+16,52)
        sdk_calls=len(self.calls);self.call('setting_entry',CHILD)
        self.assertEqual(self.integer(36),0xFFFFFFFE);self.assertEqual(len(self.calls),sdk_calls)
    def test_diagnostic_hooks_do_not_write_game_objects(self):
        before=bytes(self.m.uc.mem_read(0x09100000,0x10000))
        globals_before=bytes(self.m.uc.mem_read(0x08C19000,0x2000))
        self.call('root_update',ROOT);self.call('setting_entry',CHILD)
        self.assertEqual(bytes(self.m.uc.mem_read(0x09100000,0x10000)),before)
        self.assertEqual(bytes(self.m.uc.mem_read(0x08C19000,0x2000)),globals_before)
    def test_disconnected_group_api_does_not_interrupt_original_root_update(self):
        self.statuses=[0];self.assertEqual(self.call('root_update',ROOT),77)
        self.assertEqual(self.integer(32),1);self.assertEqual(self.integer(48),0)

if __name__=='__main__':
    result=unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(ProbeTest))
    report={'tests':result.testsRun,'passed':result.wasSuccessful(),
            'elf_sha256':hashlib.sha256((HERE/'native_probe-mips.elf').read_bytes()).hexdigest(),
            'scope':'Compiled diagnostic hooks and EABI/O32 bridges with simulated original callbacks',
            'room_switch_enabled':False,'live_game_verified':False,'iso_modified':False}
    (HERE/'native-probe-mips-test-report.json').write_text(json.dumps(report,indent=2)+'\n')
    raise SystemExit(0 if result.wasSuccessful() else 1)
