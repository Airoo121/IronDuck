"""Execute the held-setting queue boundary using synthetic exact native RAM."""
from pathlib import Path
import ctypes as ct,hashlib,json,unittest
from test_native_ownership_mips import OwnershipTest,Pair,ROOT,CHILD,POOL,LOCAL,PEER,HERE,P,U,I
class QuiescenceTest(unittest.TestCase):
    module_path=HERE/'native_quiescence-mips.elf'
    word=OwnershipTest.word
    psp=OwnershipTest.psp
    def setUp(self):
        OwnershipTest.setUp(self);self.statuses=[1]*30
        self.known=Pair()
        self.assertEqual(self.m.call('t6_native_accepted_pair',(I,[U,U,P]),ROOT,CHILD,ct.byref(self.known)),0)
        self.assertEqual(self.m.call('t6_gate_arm',(I,[U]),CHILD),0)
    def call(self):return self.m.call('t6_native_handover_empty',(I,[P]),ct.byref(self.known))
    def test_empty_transmit_and_receive_pools_allow_barrier(self):self.assertEqual(self.call(),0)
    def test_each_of_sixty_transmit_slots_blocks_the_barrier(self):
        for i in range(60):
            self.statuses=[1]*10;self.word(POOL+8+4*i,1);self.assertEqual(self.call(),1)
            self.word(POOL+8+4*i,0)
    def test_each_of_sixty_receive_slots_blocks_the_barrier(self):
        for i in range(60):
            self.statuses=[1]*10;self.word(POOL+0x12C8+4*i,1);self.assertEqual(self.call(),1)
            self.word(POOL+0x12C8+4*i,0)
    def test_queue_mask_corruption_is_an_error_not_quiescence(self):
        self.word(POOL+8+59*4,2);self.assertEqual(self.call(),-2)
    def test_replaced_pair_cannot_resume_an_old_handover(self):
        self.m.uc.mem_write(0x08C1A000,b'\x02\x99\x88\x77\x66\x55')
        self.assertEqual(self.call(),-2)
    def test_preexisting_setting_entry_resources_prevent_the_barrier(self):
        self.word(CHILD+104,0x0910F000);self.assertEqual(self.call(),-2)
    def test_stale_snapshot_serial_is_rejected(self):
        self.known.child_serial+=1;self.assertEqual(self.call(),-2)
    def test_move_cannot_reuse_the_wait_only_drain_check(self):
        self.assertEqual(self.m.call('t6_gate_moving',(I,[U]),CHILD),0)
        self.assertEqual(self.call(),-2)
    def test_quiescence_check_never_frees_or_edits_native_packets(self):
        self.word(POOL+8,1);before=bytes(self.m.uc.mem_read(POOL,0x23A8))
        self.assertEqual(self.call(),1);self.assertEqual(bytes(self.m.uc.mem_read(POOL,0x23A8)),before)
    def test_null_snapshot_is_rejected(self):
        self.assertEqual(self.m.call('t6_native_handover_empty',(I,[P]),None),-1)
if __name__=='__main__':
    result=unittest.TextTestRunner(verbosity=2).run(unittest.defaultTestLoader.loadTestsFromTestCase(QuiescenceTest))
    report={'tests':result.testsRun,'passed':result.wasSuccessful(),
            'elf_sha256':hashlib.sha256((HERE/'native_quiescence-mips.elf').read_bytes()).hexdigest(),
            'scope':'Compiled WAIT-boundary ownership and sixty TX/RX slot checks using synthetic PSP RAM',
            'live_native_queue_drain_verified':False,'iso_modified':False}
    (HERE/'native-quiescence-mips-test-report.json').write_text(json.dumps(report,indent=2)+'\n')
    raise SystemExit(0 if result.wasSuccessful() else 1)
