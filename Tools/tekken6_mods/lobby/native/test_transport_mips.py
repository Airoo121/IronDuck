"""Execute target packet transport and EABI/O32 bridges with simulated PSP imports.

This checks actual MIPS instructions, not actual PSP networking or an ISO patch.
"""
from pathlib import Path
import ctypes as ct
import hashlib
import json
import struct
import time
import unittest
from mips_harness import MipsModule
from unicorn import UC_HOOK_CODE
from unicorn.mips_const import UC_MIPS_REG_V0

HERE = Path(__file__).resolve().parent
P, U, I = ct.c_void_p, ct.c_uint32, ct.c_int32
SEND = (I, [I, P, U, P, U, U, U])
RECV = (I, [I, P, P, P, P, U, U])
CONFIG = (I, [U, P, P, P, U])
CREATE = (I, [P, U, U, U])
WOULD_BLOCK = ct.c_int32(0x80410709).value
INVALID_ARGUMENT = ct.c_int32(0x80410711).value
INVALID_LENGTH = ct.c_int32(0x80410705).value
LOCAL = b'\x02\x11\x22\x33\x44\x55'
PEER = b'\x02\x66\x77\x88\x99\xAA'
THIRD = b'\x02\x10\x20\x30\x40\x50'
TOKEN = bytes(range(1, 17))
EPOCH = 7

def buf(data):
    return (ct.c_ubyte * len(data)).from_buffer_copy(data)

def envelope(payload, token=TOKEN, epoch=EPOCH):
    return b'T6GP\x01\x20\0\0' + token + struct.pack('<II', epoch, len(payload)) + payload

class TransportTest(unittest.TestCase):
    def setUp(self):
        self.module = MipsModule(getattr(self,'module_path',HERE / 'transport-mips.elf'))
        self.module.uc.mem_map(0x08B89000, 0x1000)
        self.imports = []
        self.result = 0
        self.incoming = None
        self.after_import = None
        # Original imports are EABI32. These stubs only return; the hook mocks
        # their arguments/results and receive-buffer writes before jr ra.
        for address in (0x08B89140, 0x08B89158, 0x08B89160):
            self.module.uc.mem_write(address, struct.pack('<II', 0x03E00008, 0))
        self.module.uc.hook_add(UC_HOOK_CODE, self.on_import,
                               begin=0x08B89140, end=0x08B89160)
        self.local, self.peer, self.token = buf(LOCAL), buf(PEER), buf(TOKEN)
        self.module.call('t6_queue_bind', (I,[U]), 0x09100000)
        self.module.call('t6_queue_begin_packet', (U,[]))

    def on_import(self, uc, address, size, user):
        if address not in (0x08B89140, 0x08B89158, 0x08B89160): return
        a = [uc.reg_read(reg) for reg in self.module.args]
        record = {'address': address, 'arguments': a}
        if address == 0x08B89158:
            record.update(destination=bytes(uc.mem_read(a[1], 6)),
                          data=bytes(uc.mem_read(a[3], a[4])))
        elif address == 0x08B89140:
            record['local'] = bytes(uc.mem_read(a[0], 6))
        elif self.incoming is not None and self.result == 0:
            sender, port, wire = self.incoming
            capacity = struct.unpack('<I', uc.mem_read(a[4], 4))[0]
            record['capacity'] = capacity
            self.assertLessEqual(len(wire), capacity)
            uc.mem_write(a[1], sender)
            uc.mem_write(a[2], struct.pack('<H', port))
            uc.mem_write(a[3], wire)
            uc.mem_write(a[4], struct.pack('<I', len(wire)))
        self.imports.append(record)
        if self.after_import: self.after_import(uc)
        uc.reg_write(UC_MIPS_REG_V0, self.result & 0xFFFFFFFF)

    def config(self, mode=2, local=LOCAL, peer=PEER, token=TOKEN, epoch=EPOCH):
        return self.module.call('t6_transport_config', CONFIG, mode,
                                buf(local) if local is not None else None,
                                buf(peer) if peer is not None else None,
                                buf(token) if token is not None else None, epoch)

    def send(self, data=b'hello', destination=PEER, eabi=True):
        return self.module.call('t6_eabi_native_send' if eabi else 't6_native_send_o32',
                                SEND, 19, buf(destination) if destination is not None else None,
                                2, buf(data) if data is not None else None,
                                len(data) if data is not None else 1, 0x12345678, 1, eabi=eabi)

    def recv(self, wire=None, sender=PEER, capacity=1024, eabi=True):
        self.incoming = None if wire is None else (sender, 1, wire)
        mac, port = buf(b'\xCC' * 6), ct.c_uint16(0xCCDD)
        data, length = buf(b'\xDD' * capacity), ct.c_uint32(capacity)
        result = self.module.call('t6_eabi_native_recv' if eabi else 't6_native_recv_o32',
                                  RECV, 23, mac, ct.byref(port), data, ct.byref(length),
                                  0x23456789, 1, eabi=eabi)
        return result, bytes(mac), port.value, bytes(data), length.value

    def test_main_send_eabi_preserves_every_argument(self):
        self.assertEqual(self.send(), 0)
        r = self.imports[-1]
        self.assertEqual(r['destination'], PEER)
        self.assertEqual(r['data'], b'hello')
        self.assertEqual([r['arguments'][i] for i in (0, 2, 4, 5, 6)],
                         [19, 2, 5, 0x12345678, 1])

    def test_main_send_o32_and_error_passthrough(self):
        self.result = -71
        self.assertEqual(self.send(eabi=False), -71)
        self.assertEqual(self.imports[-1]['data'], b'hello')

    def test_main_receive_eabi_preserves_outputs_and_arguments(self):
        result, mac, port, data, length = self.recv(b'raw native', THIRD)
        self.assertEqual((result, mac, port, data[:length], length),
                         (0, THIRD, 1, b'raw native', 10))
        self.assertEqual(self.imports[-1]['arguments'][5:], [0x23456789, 1])

    def test_main_receive_o32(self):
        self.assertEqual(self.recv(b'raw', eabi=False)[3][:3], b'raw')

    def test_hold_performs_no_native_io(self):
        self.assertEqual(self.config(1, None, None, None, 0), 0)
        self.assertEqual(self.send(), WOULD_BLOCK)
        self.assertEqual(self.recv()[0], WOULD_BLOCK)
        self.assertEqual(self.imports, [])
    def test_drain_discards_old_native_datagrams_with_bounded_nonblocking_reads(self):
        self.assertEqual(self.config(3,None,None,None,0),0)
        result,mac,port,data,length=self.recv(b'old lobby datagram')
        self.assertEqual((result,mac,port,data,length),
                         (WOULD_BLOCK,b'\xCC'*6,0xCCDD,b'\xDD'*1024,1024))
        self.assertEqual(len(self.imports),4)
        self.assertTrue(all(r['arguments'][5:]==[0,1] for r in self.imports))
        self.assertEqual(self.send(),WOULD_BLOCK);self.assertEqual(len(self.imports),4)
    def test_drain_stops_at_empty_socket_and_preserves_real_errors(self):
        self.config(3,None,None,None,0);self.result=WOULD_BLOCK
        self.assertEqual(self.recv()[0],WOULD_BLOCK);self.assertEqual(len(self.imports),1)
        self.result=-71
        self.assertEqual(self.recv()[0],-71);self.assertEqual(len(self.imports),2)
    def test_drain_stops_reading_when_configuration_changes(self):
        self.config(3,None,None,None,0)
        def mutate(uc):
            # Simulate publication while the yielding SDK read was in flight.
            address=self.module.symbols['transport_state']
            uc.mem_write(address,struct.pack('<II',4,1))
        self.after_import=mutate
        self.assertEqual(self.recv(b'old')[0],WOULD_BLOCK)
        self.assertEqual(len(self.imports),1)

    def test_private_send_full_header_and_parameters(self):
        self.assertEqual(self.config(), 0)
        self.assertEqual(self.send(), 0)
        r = self.imports[-1]
        self.assertEqual(r['data'], envelope(b'hello'))
        self.assertEqual(r['destination'], PEER)
        self.assertEqual([r['arguments'][i] for i in (0, 2, 4, 5, 6)],
                         [19, 2, 37, 0x12345678, 1])

    def test_private_broadcast_is_unicast_to_selected_peer(self):
        self.config()
        self.assertEqual(self.send(destination=b'\xFF' * 6), 0)
        self.assertEqual(self.imports[-1]['destination'], PEER)

    def test_third_party_and_self_destinations_are_not_sent(self):
        self.config()
        for destination in (THIRD, LOCAL):
            self.assertEqual(self.send(destination=destination), WOULD_BLOCK)
        self.assertEqual(self.imports, [])

    def test_send_payload_bounds(self):
        self.config()
        self.assertEqual(self.send(bytes(1024)), 0)
        self.assertEqual(len(self.imports[-1]['data']), 1056)
        for data in (b'', bytes(1025), None):
            self.assertEqual(self.send(data), INVALID_LENGTH)
        self.assertEqual(len(self.imports), 1)

    def test_private_receive_strips_envelope_and_copies_sender(self):
        self.config()
        result, mac, port, data, length = self.recv(envelope(b'native packet'))
        self.assertEqual((result, mac, port, data[:length], length),
                         (0, PEER, 1, b'native packet', 13))
        self.assertEqual(data[length:], b'\xDD' * (1024-length))
        self.assertEqual(self.imports[-1]['capacity'], 1056)

    def test_private_receive_maximum_payload(self):
        self.config()
        payload = bytes(range(256)) * 4
        result, mac, port, data, length = self.recv(envelope(payload))
        self.assertEqual((result, data, length), (0, payload, 1024))

    def assert_rejected(self, wire, sender=PEER, capacity=1024):
        result, mac, port, data, length = self.recv(wire, sender, capacity)
        self.assertEqual((result, mac, port, data, length),
                         (WOULD_BLOCK, b'\xCC'*6, 0xCCDD, b'\xDD'*capacity, capacity))

    def test_reject_raw_stale_other_sender_and_malformed_headers(self):
        self.config()
        for wire, sender in ((b'old raw packet', PEER), (envelope(b'x'), THIRD),
                             (envelope(b'x', bytes(16)), PEER),
                             (envelope(b'x', epoch=6), PEER)):
            with self.subTest(wire=wire, sender=sender): self.assert_rejected(wire, sender)
        for offset in (0, 4, 5, 6, 7, 8, 24, 28):
            wire = bytearray(envelope(b'abc')); wire[offset] ^= 1
            with self.subTest(offset=offset): self.assert_rejected(bytes(wire))

    def test_reject_empty_truncated_extra_or_over_capacity_payload(self):
        self.config()
        for wire in (envelope(b''), envelope(b'abc')[:-1], envelope(b'abc')+b'x',
                     envelope(b'abc')[:31]): self.assert_rejected(wire)
        self.assert_rejected(envelope(b'abc'), capacity=2)

    def test_receive_error_forwarded_without_output_mutation(self):
        self.config(); self.result = -91
        result, mac, port, data, length = self.recv()
        self.assertEqual((result, mac, port, data, length),
                         (-91, b'\xCC'*6, 0xCCDD, b'\xDD'*1024, 1024))

    def test_config_rejects_bad_identity_or_session_without_changing_main(self):
        for kw in ({'local': None}, {'peer': LOCAL}, {'peer': bytes(6)},
                   {'peer': b'\xFF'*6}, {'peer': b'\x03'+PEER[1:]},
                   {'token': None}, {'token': bytes(16)}, {'epoch': 0}, {'mode': 4}):
            self.assertEqual(self.config(**kw), INVALID_ARGUMENT)
        self.assertEqual(self.send(), 0)
        self.assertEqual(self.imports[-1]['data'], b'hello')

    def test_receive_publication_change_drops_packet(self):
        self.config()
        address = self.module.symbols['transport_state']
        def changed(uc):
            generation = struct.unpack('<I', uc.mem_read(address, 4))[0]
            uc.mem_write(address, struct.pack('<I', generation+2))
        self.after_import = changed
        self.assert_rejected(envelope(b'abc'))

    def test_odd_publication_generation_performs_no_io(self):
        self.config()
        self.module.uc.mem_write(self.module.symbols['transport_state'], struct.pack('<I', 3))
        self.assertEqual(self.send(), WOULD_BLOCK)
        self.assertEqual(self.recv()[0], WOULD_BLOCK)
        self.assertEqual(self.imports, [])

    def test_packet_serialized_before_room_transition_is_not_sent(self):
        self.config()
        self.module.call('t6_queue_advance', (I,[]))
        self.assertEqual(self.send(), WOULD_BLOCK)
        self.assertEqual(self.imports, [])
        self.module.call('t6_queue_begin_packet', (U,[]))
        self.assertEqual(self.send(), 0)

    def test_return_main_restores_original_raw_wire(self):
        self.config(); self.send()
        self.config(0, None, None, None, 0)
        self.send()
        self.assertEqual(self.imports[-1]['data'], b'hello')
        self.assertEqual(self.recv(b'raw')[3][:3], b'raw')

    def test_create_capacity_bridge_and_errors(self):
        for capacity, expected in ((1024, 1056), (1, 33), (0, 0), (2048, 2048)):
            self.result = 42
            self.assertEqual(self.module.call('t6_native_create_o32', CREATE,
                                             self.local, 2, capacity, 17), 42)
            r = self.imports[-1]
            self.assertEqual(r['local'], LOCAL)
            self.assertEqual(r['arguments'][1:4], [2, expected, 17])

if __name__ == '__main__':
    start = time.monotonic()
    result = unittest.TextTestRunner(verbosity=2).run(
        unittest.defaultTestLoader.loadTestsFromTestCase(TransportTest))
    report = {'passed': result.wasSuccessful(), 'tests': result.testsRun,
              'failures': len(result.failures), 'errors': len(result.errors),
              'seconds': round(time.monotonic()-start, 3),
              'elf_sha256': hashlib.sha256((HERE/'transport-mips.elf').read_bytes()).hexdigest(),
              'scope': 'Actual MIPS transport and EABI/O32 calls with simulated PSP imports',
              'iso_modified': False, 'live_network_verified': False}
    (HERE/'transport-mips-test-report.json').write_text(json.dumps(report, indent=2)+'\n')
    raise SystemExit(0 if result.wasSuccessful() else 1)
