"""Compile and test the actual freestanding C FSM using a CRT-free host DLL.

This does not run PPSSPP or change an ISO. The shared scenario harness uses
compiled C nodes; Packet decoding in the harness only inspects their output.
"""
from pathlib import Path
import ctypes as ct
import glob
import hashlib
import json
import random
import subprocess
import sys
import unittest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import protocol as reference
import test_protocol as scenarios


def build_host():
    compilers = sorted(glob.glob(
        "C:/Program Files/Microsoft Visual Studio/*/*/VC/Tools/MSVC/*/bin/Hostx64/x64/cl.exe"))
    if not compilers:
        raise RuntimeError("Installed x64 MSVC is required for the native host tests")
    compiler = Path(compilers[-1])
    subprocess.run([str(compiler), "/nologo", "/c", "/W4", "/WX", "/O2", "/GS-", "/Zl",
                    "/DT6_HOST_DLL", "/Fo:protocol-host-test.obj", "protocol.c"],
                   cwd=HERE, check=True)
    subprocess.run([str(compiler.with_name("link.exe")), "/NOLOGO", "/DLL", "/NOENTRY",
                    "/NODEFAULTLIB", "/MACHINE:X64", "/OUT:protocol-host-test.dll",
                    "/IMPLIB:protocol-host-test.lib", "protocol-host-test.obj"],
                   cwd=HERE, check=True)
    return HERE / "protocol-host-test.dll"


class Action(ct.Structure):
    _fields_ = [(name, ct.c_uint32) for name in ("kind", "operation", "match_id", "reason")] + [
        ("peer", ct.c_ubyte * 6), ("group", ct.c_ubyte * 8), ("packet", ct.c_ubyte * 64)]


class Received(ct.Structure):
    _fields_ = [("sequence", ct.c_uint32), ("used", ct.c_uint32), ("packet", ct.c_ubyte * 64)]


class Retired(ct.Structure):
    _fields_ = [("peer", ct.c_ubyte * 6), ("token", ct.c_ubyte * 16)]


class Context(ct.Structure):
    _fields_ = [(name, ct.c_ubyte * length) for name, length in (
        ("local", 6), ("peer", 6), ("token", 16), ("main_group", 8), ("room", 8), ("actual_group", 8))] + [
        (name, ct.c_uint32) for name in (
            "main_length", "actual_length", "state", "sequence", "match_id", "operation",
            "now", "has_now", "deadline", "retry_at", "last_peer", "saw_hello", "saw_ready", "saw_ready_ack",
            "local_rematch", "remote_rematch", "known_count", "highest_received", "retired_next", "retired_count",
            "action_head", "action_count")] + [("error", ct.c_int32),
        ("known", (ct.c_ubyte * 6) * 32), ("received", Received * 32),
        ("retired", Retired * 8), ("actions", Action * 32)]


LIB = ct.CDLL(str(build_host()))
P, U, I = ct.c_void_p, ct.c_uint32, ct.c_int32
SIGNATURES = {
    "t6_context_size": (U, []), "t6_action_size": (U, []),
    "t6_state": (U, [P]), "t6_operation": (U, [P]), "t6_match_id": (U, [P]),
    "t6_pop_action": (I, [P, P]), "t6_get_room": (U, [P, P]), "t6_get_actual_group": (U, [P, P]),
    "t6_private_group": (I, [P, P, P, P]), "t6_init": (I, [P, P, P, U, P, U]),
    "t6_set_known": (I, [P, P, U]), "t6_invite": (I, [P, P, P, U]),
    "t6_receive": (I, [P, P, U, P, U]), "t6_disconnected": (I, [P, U, U]),
    "t6_connected": (I, [P, P, U, U, U]), "t6_members": (I, [P, P, U, U]),
}
for name in ("t6_accept", "t6_decline", "t6_cancel", "t6_leave", "t6_tick",
             "t6_match_finished", "t6_request_rematch"):
    SIGNATURES[name] = I, [P, U]
for name, (result, arguments) in SIGNATURES.items():
    function = getattr(LIB, name)
    function.restype, function.argtypes = result, arguments
assert LIB.t6_context_size() == ct.sizeof(Context), (LIB.t6_context_size(), ct.sizeof(Context))
assert LIB.t6_action_size() == ct.sizeof(Action)

STATES = ["main", "inviting", "invited", "wait_propose", "proposal", "wait_commit", "commit",
          "disconnecting", "joining", "probing", "active", "results", "return_disconnect", "return_join", "offline"]
ACTION_NAMES = [None, "send", "invitation", "hold_match", "disconnect", "join", "start_match",
                "rematch", "main_ready", "offline", "reject_peer"]


def buffer(data):
    return ct.create_string_buffer(data)


class NativeNode:
    """Thin binding; state changes and outgoing packets are entirely C code."""
    MAX_ACTIONS = 32
    RECEIVE_WINDOW = 32

    def __init__(self, local, main_group, known_peers=()):
        self.ctx = Context()
        self.local = local
        self._out = []
        peers = list(known_peers)
        rc = LIB.t6_init(ct.byref(self.ctx), buffer(bytes.fromhex(local)), buffer(main_group.encode()),
                         len(main_group), buffer(b"".join(bytes.fromhex(p) for p in peers)), len(peers))
        self._result(rc)

    @staticmethod
    def clock(now):
        if not isinstance(now, int) or now < 0:
            raise ValueError("Integer milliseconds required by the shared test harness")
        return (now * 1000) & 0xffffffff

    def _result(self, rc):
        if rc == -4:
            raise BufferError("Native action queue full")
        if rc < 0:
            raise ValueError(f"Native coordinator returned {rc}")
        return rc == 0

    @property
    def state(self):
        return STATES[LIB.t6_state(ct.byref(self.ctx))]

    @state.setter
    def state(self, value):
        self.ctx.state = STATES.index(value)

    @property
    def sequence(self):
        return self.ctx.sequence

    @sequence.setter
    def sequence(self, value):
        self.ctx.sequence = value

    @property
    def operation(self):
        return LIB.t6_operation(ct.byref(self.ctx))

    @property
    def match_id(self):
        return LIB.t6_match_id(ct.byref(self.ctx))

    @property
    def room(self):
        out = (ct.c_ubyte * 8)()
        length = LIB.t6_get_room(ct.byref(self.ctx), out)
        return bytes(out[:length]).decode() if length else None

    @property
    def peer(self):
        raw = bytes(self.ctx.peer)
        return raw.hex() if any(raw) else None

    @property
    def token(self):
        raw = bytes(self.ctx.token)
        return raw if any(raw) else None

    @property
    def actual_group(self):
        out = (ct.c_ubyte * 8)()
        length = LIB.t6_get_actual_group(ct.byref(self.ctx), out)
        return bytes(out[:length]).decode() if length else None

    @property
    def received(self):
        return {e.sequence: bytes(e.packet) for e in self.ctx.received if e.used}

    @property
    def out(self):
        a = Action()
        while LIB.t6_pop_action(ct.byref(self.ctx), ct.byref(a)) == 1:
            kind = ACTION_NAMES[a.kind]
            if kind == "send":
                value = {"peer": bytes(a.peer).hex(), "packet": bytes(a.packet)}
            elif kind == "join":
                value = bytes(a.group).rstrip(b"\0").decode()
            elif kind in {"start_match", "rematch", "invitation"}:
                value = {"peer": bytes(a.peer).hex(), "match_id": a.match_id}
            elif kind == "reject_peer":
                value = [bytes(a.peer).hex()]
            else:
                value = a.reason
            self._out.append(reference.Action(kind, value, a.operation))
        return self._out

    def drain(self):
        result = self.out[:]
        self._out.clear()
        return result

    def invite(self, peer, token, now):
        return self._result(LIB.t6_invite(ct.byref(self.ctx), buffer(bytes.fromhex(peer)),
                                         buffer(token), self.clock(now)))

    def receive(self, raw, sender, now):
        return self._result(LIB.t6_receive(ct.byref(self.ctx), buffer(raw), len(raw),
                                          buffer(bytes.fromhex(sender)), self.clock(now)))

    def disconnected(self, operation, now):
        return self._result(LIB.t6_disconnected(ct.byref(self.ctx), operation, self.clock(now)))

    def connected(self, room, operation, now):
        return self._result(LIB.t6_connected(ct.byref(self.ctx), buffer(room.encode()), len(room),
                                            operation, self.clock(now)))

    def group_members(self, members, now):
        return self._result(LIB.t6_members(ct.byref(self.ctx),
                                          buffer(b"".join(bytes.fromhex(p) for p in members)),
                                          len(members), self.clock(now)))

    def _simple(self, method, now):
        return self._result(getattr(LIB, "t6_" + method)(ct.byref(self.ctx), self.clock(now)))

    def accept(self, now): return self._simple("accept", now)
    def decline(self, now): return self._simple("decline", now)
    def cancel(self, now): return self._simple("cancel", now)
    def leave(self, now): return self._simple("leave", now)
    def tick(self, now): return self._simple("tick", now)
    def match_finished(self, now): return self._simple("match_finished", now)
    def request_rematch(self, now): return self._simple("request_rematch", now)


OriginalHarness = scenarios.Harness


class NativeHarness(OriginalHarness):
    def __init__(self, identities=(scenarios.A, scenarios.B), main="T6ROOM17", seed=7):
        super().__init__(identities, main, seed)
        self.nodes = {m: NativeNode(m, main, [p for p in identities if p != m]) for m in identities}


# Reuse fault scenarios, but replace every harness node with compiled C. The
# explicit context field writes in sequence-exhaustion tests inject a bounded
# integer edge; no production C helper is replaced with Python behavior.
scenarios.Harness = NativeHarness
scenarios.Coordinator = NativeNode


class NativeScenarios(scenarios.ProtocolTests):
    def test_time_and_action_bounds(self):
        n = NativeNode(scenarios.A, "MAIN", [scenarios.B])
        n.tick(1)
        with self.assertRaises(ValueError): n.tick(0)
        n = NativeNode(scenarios.A, "MAIN", [scenarios.B])
        n.ctx.state = STATES.index("active")
        for i, byte in enumerate(bytes.fromhex(scenarios.B)): n.ctx.peer[i] = byte
        for i, byte in enumerate(scenarios.TOKEN): n.ctx.token[i] = byte
        room = reference.private_group(scenarios.A, scenarios.B, scenarios.TOKEN)
        for i, byte in enumerate(room.encode()): n.ctx.room[i] = byte
        for seq in range(1, 33):
            packet = reference.Packet(reference.Kind.HELLO, scenarios.B, scenarios.A,
                                      scenarios.TOKEN, room, seq)
            self.assertTrue(n.receive(packet.encode(), scenarios.B, 0))
        self.assertEqual(n.ctx.action_count, 1)
        self.assertEqual(n.ctx.sequence, 1)
        # A full queue containing a distinct operation barrier is still an
        # error; coalescing never removes or skips native lifecycle actions.
        n.ctx.action_count=32;n.ctx.actions[31].kind=3
        packet = reference.Packet(reference.Kind.HELLO, scenarios.B, scenarios.A,
                                  scenarios.TOKEN, room, 33)
        with self.assertRaises(BufferError): n.receive(packet.encode(), scenarios.B, 0)
        self.assertEqual(n.ctx.action_count, 32)
        self.assertEqual(n.ctx.error, -4)


class NativeSpecific(unittest.TestCase):
    def test_unsent_retries_are_coalesced_without_changing_wire_sequence(self):
        n=NativeNode(scenarios.A,"T6ROOM17",[scenarios.B])
        n.invite(scenarios.B,scenarios.TOKEN,0)
        first=bytes(n.ctx.actions[0].packet)
        for now in range(400,14001,400):n.tick(now)
        self.assertEqual(n.ctx.error,0);self.assertEqual(n.ctx.action_count,1)
        self.assertEqual(n.ctx.sequence,1);self.assertEqual(bytes(n.ctx.actions[0].packet),first)
        n.drain();n.tick(14400)
        self.assertEqual(n.ctx.sequence,2);self.assertEqual(n.ctx.action_count,1)
    def test_retry_cannot_merge_across_an_operation_barrier(self):
        n=NativeNode(scenarios.A,"T6ROOM17",[scenarios.B])
        n.invite(scenarios.B,scenarios.TOKEN,0)
        n.ctx.actions[1].kind=3;n.ctx.action_count=2
        n.tick(400)
        self.assertEqual(n.ctx.action_count,3)
        self.assertEqual([n.ctx.actions[i].kind for i in range(3)],[1,3,1])
        self.assertEqual(n.ctx.sequence,2)
    def test_group_hash_matches_reference_for_1000_vectors(self):
        rng = random.Random(13489)
        out = (ct.c_ubyte * 8)()
        for _ in range(1000):
            a = rng.randbytes(6); b = rng.randbytes(6); token = rng.randbytes(16)
            rc = LIB.t6_private_group(buffer(a), buffer(b), buffer(token), out)
            self.assertEqual(rc, 0)
            self.assertEqual(bytes(out).decode(), reference.private_group(a.hex(), b.hex(), token))

    def test_native_outgoing_wire_exact_golden_reference(self):
        n = NativeNode(scenarios.A, "T6ROOM17", [scenarios.B])
        n.invite(scenarios.B, scenarios.TOKEN, 0)
        packet = n.drain()[0].value["packet"]
        expected = reference.Packet(reference.Kind.INVITE, scenarios.A, scenarios.B, scenarios.TOKEN,
                                    reference.private_group(scenarios.A, scenarios.B, scenarios.TOKEN), 1)
        self.assertEqual(packet, expected.encode())

    def test_native_parser_rejects_corrupt_truncated_oversized_headers(self):
        n = NativeNode(scenarios.B, "T6ROOM17", [scenarios.A])
        packet = reference.Packet(reference.Kind.INVITE, scenarios.A, scenarios.B, scenarios.TOKEN,
                                  reference.private_group(scenarios.A, scenarios.B, scenarios.TOKEN), 1).encode()
        cases = [packet[:-1], packet + b"x", b"", bytes(64)]
        for position in range(64):
            corrupt = bytearray(packet); corrupt[position] ^= 1; cases.append(bytes(corrupt))
        for raw in cases:
            self.assertFalse(n.receive(raw, scenarios.A, 0))
            self.assertEqual(n.state, "main")
            self.assertFalse(n.drain())

    def test_native_private_name_collision_rejected_on_receive(self):
        name = reference.private_group(scenarios.A, scenarios.B, scenarios.TOKEN)
        n = NativeNode(scenarios.B, name, [scenarios.A])
        packet = reference.Packet(reference.Kind.INVITE, scenarios.A, scenarios.B, scenarios.TOKEN, name, 1)
        self.assertFalse(n.receive(packet.encode(), scenarios.A, 0))
        self.assertEqual(n.state, "main")

    def test_microsecond_wrap_does_not_skip_timeout_or_retry(self):
        n = NativeNode(scenarios.A, "MAIN", [scenarios.B])
        start = 0xffffff00
        self.assertEqual(LIB.t6_invite(ct.byref(n.ctx), buffer(bytes.fromhex(scenarios.B)),
                                      buffer(scenarios.TOKEN), start), 0)
        n.drain()
        self.assertEqual(LIB.t6_tick(ct.byref(n.ctx), (start + 399999) & 0xffffffff), 0)
        self.assertFalse(n.drain())
        self.assertEqual(LIB.t6_tick(ct.byref(n.ctx), (start + 400000) & 0xffffffff), 0)
        self.assertEqual([a.kind for a in n.drain()], ["send"])
        self.assertEqual(LIB.t6_tick(ct.byref(n.ctx), (start + 15000000) & 0xffffffff), 0)
        self.assertEqual(n.state, "main")
        self.assertEqual([a.kind for a in n.drain()], ["send", "main_ready"])

    def test_memory_guard_bytes_and_directory_bounds(self):
        class Guard(ct.Structure):
            _fields_ = [("before", ct.c_ubyte * 64), ("ctx", Context), ("after", ct.c_ubyte * 64)]
        g = Guard()
        for i in range(64): g.before[i] = 0xa7; g.after[i] = 0xd3
        self.assertEqual(LIB.t6_init(ct.byref(g.ctx), buffer(bytes.fromhex(scenarios.A)),
                                    buffer(b"MAIN"), 4, buffer(bytes.fromhex(scenarios.B)), 1), 0)
        self.assertEqual(LIB.t6_set_known(ct.byref(g.ctx), buffer(bytes.fromhex(scenarios.B)), 33), -1)
        self.assertEqual(g.ctx.known_count, 1)
        self.assertEqual(LIB.t6_invite(ct.byref(g.ctx), buffer(bytes.fromhex(scenarios.B)),
                                      buffer(scenarios.TOKEN), 0), 0)
        action = Action()
        self.assertEqual(LIB.t6_pop_action(ct.byref(g.ctx), ct.byref(action)), 1)
        self.assertEqual(bytes(g.before), b"\xa7" * 64)
        self.assertEqual(bytes(g.after), b"\xd3" * 64)
        self.assertLess(ct.sizeof(Context), 7000)

    def test_context_reinitialization_and_peer_refresh_can_use_own_storage(self):
        n = NativeNode(scenarios.A, "T6ROOM17", [scenarios.B, scenarios.C])
        self.assertEqual(LIB.t6_set_known(ct.byref(n.ctx), ct.byref(n.ctx.known), 2), 0)
        self.assertEqual(bytes(n.ctx.known[0]).hex(), scenarios.B)
        self.assertEqual(bytes(n.ctx.known[1]).hex(), scenarios.C)
        self.assertEqual(LIB.t6_init(ct.byref(n.ctx), ct.byref(n.ctx, Context.local.offset),
                                    ct.byref(n.ctx, Context.main_group.offset), n.ctx.main_length,
                                    ct.byref(n.ctx.known), n.ctx.known_count), 0)
        self.assertEqual(bytes(n.ctx.local).hex(), scenarios.A)
        self.assertEqual(n.actual_group, "T6ROOM17")
        self.assertEqual(n.ctx.known_count, 2)
        n.invite(scenarios.B, scenarios.TOKEN, 0)
        self.assertEqual(n.state, "inviting")


if __name__ == "__main__":
    program = unittest.main(verbosity=2, exit=False)
    report = {
        "scope": "Actual freestanding C FSM via CRT-free MSVC x64 host DLL; no PSP game/ISO integration",
        "tests_run": program.result.testsRun,
        "failures": len(program.result.failures), "errors": len(program.result.errors),
        "context_bytes": ct.sizeof(Context), "action_bytes": ct.sizeof(Action),
        "group_hash_reference_vectors": 1000,
        "source_sha256": {name: hashlib.sha256((HERE / name).read_bytes()).hexdigest()
                          for name in ("protocol.c", "protocol.h", "test_protocol_native.py")},
        "not_validated": ["MIPS/O32 execution", "native Tekken state hooks", "PC/Android multiplayer",
                          "relay handoff/rematches", "third-client lobby noninterruption in game"],
    }
    (HERE / "protocol-host-test-report.json").write_text(json.dumps(report, indent=2) + "\n")
    raise SystemExit(0 if program.result.wasSuccessful() else 1)
