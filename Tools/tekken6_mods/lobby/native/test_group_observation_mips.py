from pathlib import Path
import ctypes as ct,hashlib,json,struct,unittest
from mips_harness import MipsModule
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_A0,UC_MIPS_REG_V0
HERE=Path(__file__).resolve().parent

class GroupTest(unittest.TestCase):
    def setUp(self):
        self.m=MipsModule(HERE/'group_observation-mips.elf')
        self.m.uc.mem_map(0x08B89000,0x1000)
        self.statuses=[1,1];self.group=b'P1234567';self.result=0;self.calls=[]
        for address in (0x08B89198,0x08C7F038):
            self.m.uc.mem_write(address,struct.pack('<II',0x03E00008,0))
            self.m.uc.hook_add(UC_HOOK_CODE,self.imported,begin=address,end=address)
    def imported(self,uc,address,size,user):
        pointer=uc.reg_read(UC_MIPS_REG_A0);self.calls.append(address)
        if address==0x08B89198:
            uc.mem_write(pointer,struct.pack('<i',self.statuses.pop(0)))
        else:
            self.assertEqual(len(self.group),8)
            uc.mem_write(pointer,bytes(4)+self.group+bytes(136))
        uc.reg_write(UC_MIPS_REG_V0,self.result&0xFFFFFFFF)
    def read(self):
        out=(ct.c_ubyte*8)(*[0xAA]*8);length=ct.c_uint32(99)
        result=self.m.call('t6_read_actual_group',(ct.c_int32,[ct.c_void_p,ct.c_void_p]),out,ct.byref(length))
        return result,bytes(out),length.value
    def test_confirmed_connected_group_comes_from_actual_parameters(self):
        self.assertEqual(self.read(),(0,b'P1234567',8))
        self.assertEqual(self.calls,[0x08B89198,0x08C7F038,0x08B89198])
    def test_disconnected_or_still_joining_does_not_claim_connected_group(self):
        self.statuses=[0]
        self.assertEqual(self.read(),(1,b'\xAA'*8,99))
        self.assertEqual(self.calls,[0x08B89198])
    def test_state_change_during_query_does_not_publish_group(self):
        self.statuses=[1,0]
        self.assertEqual(self.read(),(1,b'\xAA'*8,99))
    def test_empty_or_malformed_group_is_not_published(self):
        self.group=b'AB\0CD\0\0\0'
        self.assertEqual(self.read(),(-1,b'\xAA'*8,99))
    def test_connected_state_with_transient_empty_group_is_deferred(self):
        self.group=bytes(8)
        self.assertEqual(self.read(),(1,b'\xAA'*8,99))
    def test_short_group_keeps_original_name_and_zero_padding(self):
        self.group=b'ROOM1\0\0\0'
        self.assertEqual(self.read(),(0,b'ROOM1\0\0\0',5))
    def test_import_error_is_forwarded_without_output_mutation(self):
        self.result=-88
        self.assertEqual(self.read(),(-88,b'\xAA'*8,99))

if __name__=='__main__':
    result=unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(GroupTest))
    report={'tests':result.testsRun,'passed':result.wasSuccessful(),
            'elf_sha256':hashlib.sha256((HERE/'group_observation-mips.elf').read_bytes()).hexdigest(),
            'scope':'Actual MIPS group observation; simulated original/new PSP imports',
            'new_import_loader_verified':False,'iso_modified':False}
    (HERE/'group-observation-mips-test-report.json').write_text(json.dumps(report,indent=2)+'\n')
    raise SystemExit(0 if result.wasSuccessful() else 1)
