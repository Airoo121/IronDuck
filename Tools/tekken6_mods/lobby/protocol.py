"""Executable specification for a future Tekken 6 ISO lobby adapter.

This has no PPSSPP, game-memory, ISO, or socket integration. Times are monotonic
integer milliseconds. All transport messages have a fixed 64-byte wire format.
The adapter must execute emitted actions in order; specifically, submit/flush a
commit acknowledgement before disconnecting, and report the actual ad-hoc
disconnect/connect completion with the operation ID. Sending is nonblocking.
Drain actions after each public method; a full bounded action queue raises
BufferError for the adapter to treat as a failed control transaction.

Required adapter actions:
  send: unicast bytes to value['peer']; verify actual received sender MAC.
  invitation: show existing accept/reject UI for value['peer'].
  hold_match: prevent the native match-start transition during handoff/recovery.
  disconnect/join: asynchronously change group, then invoke the tagged callback.
  start_match/rematch: resume the existing native selection/rematch path.
  main_ready: refresh existing lobby discovery after the saved group is joined.
  offline: leave existing offline/network menu usable after bounded join failure.
  reject_peer: exclude unauthorized peer from native match participants. This
               does not eject that client from the standard ad-hoc server.

Assumptions: both clients use this protocol; the adapter retains the original
main group, exposes native invitation and results UI, services this controller
during loading/results, and owns/drains or safely recreates its control socket.
No remote emulator crash can be restarted by this controller. The private group
is discoverable and unencrypted; MAC/session checks prevent accidental traffic
mixing, and are not cryptographic authentication. Combat packets are untouched.
"""
from dataclasses import dataclass
from enum import IntEnum
import re
import struct
import zlib

MAGIC = b"T6AR"
VERSION = 1
WIRE = struct.Struct("<4sBBH6s6s16s8sIII8s")
PACKET_SIZE = WIRE.size
assert PACKET_SIZE == 64


class Kind(IntEnum):
    INVITE = 1
    ACCEPT = 2
    DECLINE = 3
    CANCEL = 4
    PROPOSE = 5
    ACK = 6
    COMMIT = 7
    COMMIT_ACK = 8
    HELLO = 9
    READY = 10
    READY_ACK = 11
    HEARTBEAT = 12
    REMATCH = 13
    REMATCH_ACK = 14
    LEAVE = 15


def mac(value):
    if not isinstance(value, str) or not re.fullmatch(r"[0-9a-f]{12}", value):
        raise ValueError("MAC must be twelve lowercase hexadecimal characters")
    if value in {"000000000000", "ffffffffffff"}:
        raise ValueError("Unicast MAC required")
    return value


def group(value):
    if not isinstance(value, str) or not re.fullmatch(r"[A-Za-z0-9]{1,8}", value):
        raise ValueError("Group must contain one to eight alphanumeric bytes")
    return value


def session(value):
    if not isinstance(value, bytes) or len(value) != 16 or value == bytes(16):
        raise ValueError("Nonzero sixteen-byte session required")
    return value


def private_group(left, right, token):
    """Bounded portable FNV-1a/base36 name; full token handles hash collisions."""
    pair = sorted((mac(left), mac(right)))
    if pair[0] == pair[1]:
        raise ValueError("Distinct players required")
    value = 14695981039346656037
    for byte in b"T6AR1" + bytes.fromhex("".join(pair)) + session(token):
        value = ((value ^ byte) * 1099511628211) & 0xffffffffffffffff
    alphabet = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"
    value %= 36 ** 7
    suffix = ""
    for _ in range(7):
        suffix = alphabet[value % 36] + suffix
        value //= 36
    return "P" + suffix


@dataclass(frozen=True)
class Packet:
    kind: Kind
    source: str
    target: str
    token: bytes
    room: str
    sequence: int
    match_id: int = 0

    def encode(self):
        source, target = mac(self.source), mac(self.target)
        if source == target or len(group(self.room)) != 8:
            raise ValueError("Distinct players and exact eight-byte private group required")
        if not 1 <= self.sequence < 0xffffffff or not 0 <= self.match_id < 0xffffffff:
            raise ValueError("Invalid sequence or match ID")
        raw = WIRE.pack(MAGIC, VERSION, Kind(self.kind), 0, bytes.fromhex(source),
                        bytes.fromhex(target), session(self.token), self.room.encode("ascii"),
                        self.sequence, self.match_id, 0, bytes(8))
        checksum = zlib.crc32(raw) & 0xffffffff
        return raw[:52] + struct.pack("<I", checksum) + raw[56:]

    @classmethod
    def decode(cls, raw):
        if not isinstance(raw, bytes) or len(raw) != PACKET_SIZE:
            raise ValueError("Exact 64-byte packet required")
        magic, version, kind, flags, source, target, token, room, seq, round_id, crc, reserved = WIRE.unpack(raw)
        if magic != MAGIC or version != VERSION or flags or reserved != bytes(8):
            raise ValueError("Unsupported header")
        if zlib.crc32(raw[:52] + bytes(4) + raw[56:]) & 0xffffffff != crc:
            raise ValueError("Bad checksum")
        packet = cls(Kind(kind), source.hex(), target.hex(), token,
                     room.decode("ascii"), seq, round_id)
        if packet.encode() != raw:
            raise ValueError("Invalid packet")
        return packet


@dataclass(frozen=True)
class Action:
    kind: str
    value: object = None
    operation: int = 0


class Coordinator:
    RETRY = 400
    INVITE_TIMEOUT = 15000
    MOVE_TIMEOUT = 15000
    PEER_TIMEOUT = 10000
    HEARTBEAT = 1000
    MAX_PEERS = 32  # Adapter directory bound, not a raised PSP matching limit.
    RECEIVE_WINDOW = 32
    RETIRED_SESSIONS = 8
    MAX_ACTIONS = 32
    EARLY = {"inviting", "invited", "wait_propose", "proposal", "wait_commit", "commit"}
    MOVING = {"disconnecting", "joining", "probing"}
    PRIVATE = {"probing", "active", "results"}

    def __init__(self, local, main_group, known_peers=()):
        self.local = mac(local)
        self.main_group = group(main_group)
        self.actual_group = self.main_group
        self.known_peers = set()
        self.set_known_peers(known_peers)
        self.state = "main"
        self.peer = self.token = self.room = None
        self.sequence = self.match_id = 0
        self.deadline = self.retry_at = self.last_peer = self.now = 0
        self.operation = 0
        self.saw_hello = self.saw_ready = self.saw_ready_ack = False
        self.local_rematch = self.remote_rematch = False
        self.highest_received = 0
        self.received = {}
        self.retired = []
        self.out = []

    def set_known_peers(self, peers):
        result = {mac(p) for p in peers}
        if len(result) > self.MAX_PEERS or self.local in result:
            raise ValueError("Invalid/beyond-bound peer directory")
        self.known_peers = result

    def _time(self, now):
        if not isinstance(now, int) or now < self.now:
            raise ValueError("Monotonic integer milliseconds required")
        self.now = now

    def drain(self):
        result, self.out = self.out, []
        return result

    def _emit(self, kind, value=None, operation=0):
        if len(self.out) >= self.MAX_ACTIONS:
            raise BufferError("Adapter must drain the bounded action queue")
        self.out.append(Action(kind, value, operation))

    def _send(self, kind, match_id=None):
        if self.peer is None:
            return False
        self.sequence += 1
        if self.sequence >= 0xffffffff:
            self._return("sequence exhausted", notify=False)
            return False
        packet = Packet(kind, self.local, self.peer, self.token, self.room,
                        self.sequence, self.match_id if match_id is None else match_id)
        self._emit("send", {"peer": self.peer, "packet": packet.encode()})
        return True

    def _set_session(self, peer, token):
        peer, token = mac(peer), session(token)
        room = private_group(self.local, peer, token)
        if room == self.main_group:
            raise ValueError("Private group collides with saved main group; use another nonce")
        self.peer, self.token, self.room = peer, token, room
        self.sequence = self.match_id = self.highest_received = 0
        self.received.clear()
        self.saw_hello = self.saw_ready = self.saw_ready_ack = False
        self.local_rematch = self.remote_rematch = False

    def invite(self, peer, token, now):
        self._time(now)
        if self.state != "main" or peer not in self.known_peers or (peer, token) in self.retired:
            raise ValueError("Main lobby and known available counterpart required")
        self._set_session(peer, token)
        self.state = "inviting"
        self.deadline, self.retry_at = now + self.INVITE_TIMEOUT, now + self.RETRY
        self._send(Kind.INVITE)

    def accept(self, now):
        self._time(now)
        if self.state != "invited":
            raise ValueError("No invitation to accept")
        self._send(Kind.ACCEPT)
        self._negotiate()

    def decline(self, now):
        self._time(now)
        if self.state != "invited":
            raise ValueError("No invitation to decline")
        self._send(Kind.DECLINE)
        self._main("invitation declined")

    def cancel(self, now):
        self._time(now)
        if self.state in self.EARLY:
            self._send(Kind.CANCEL)
            self._main("invitation cancelled")
        elif self.state in self.MOVING | self.PRIVATE:
            self._return("cancelled")

    def _negotiate(self):
        self._emit("hold_match")
        self.deadline, self.retry_at = self.now + self.MOVE_TIMEOUT, self.now + self.RETRY
        self.state = "proposal" if self.local < self.peer else "wait_propose"
        if self.state == "proposal":
            self._send(Kind.PROPOSE)

    def receive(self, raw, sender, now):
        self._time(now)
        try:
            packet = Packet.decode(raw)
            sender = mac(sender)
        except (ValueError, TypeError, UnicodeError):
            return False
        if sender != packet.source or packet.target != self.local or sender not in self.known_peers:
            return False
        if packet.room != private_group(self.local, sender, packet.token):
            return False
        if packet.room == self.main_group:
            return False
        if (sender, packet.token) in self.retired:
            return False
        if packet.kind == Kind.INVITE and self.state == "main":
            self._set_session(sender, packet.token)
            self.state = "invited"
            self.deadline, self.retry_at = now + self.INVITE_TIMEOUT, now + self.RETRY
            self._emit("invitation", {"peer": sender})
        elif packet.kind == Kind.INVITE and self.state == "inviting" and sender == self.peer and packet.token != self.token:
            # A crossed invitation itself expresses both players' consent. The
            # smaller MAC's invitation wins; neither side can create two rooms.
            if self.local < self.peer:
                return False
            self._set_session(sender, packet.token)
            self._send(Kind.ACCEPT)
            self._negotiate()
        if sender != self.peer or packet.token != self.token or packet.room != self.room:
            return False
        if self.state in self.EARLY | self.MOVING and now >= self.deadline:
            self._timeout()
            return False
        if packet.sequence + self.RECEIVE_WINDOW <= self.highest_received:
            return False
        previous = self.received.get(packet.sequence)
        if previous is not None and previous != raw:
            return False
        self.highest_received = max(self.highest_received, packet.sequence)
        self.received[packet.sequence] = raw
        self.received = {seq: body for seq, body in self.received.items()
                         if seq + self.RECEIVE_WINDOW > self.highest_received}
        kind = packet.kind
        if kind in {Kind.CANCEL, Kind.DECLINE, Kind.LEAVE}:
            if self.state in self.EARLY:
                self._main("peer declined/left")
            elif self.state in self.MOVING | self.PRIVATE:
                self._return("peer left", notify=False)
            return True
        if kind == Kind.INVITE:
            if self.state == "wait_propose":
                self._send(Kind.ACCEPT)
            elif self.state in {"proposal", "commit"}:
                self._send(Kind.PROPOSE if self.state == "proposal" else Kind.COMMIT)
        elif kind == Kind.ACCEPT and self.state == "inviting":
            self._negotiate()
        elif kind == Kind.PROPOSE and self.local > self.peer and self.state in {"inviting", "wait_propose", "wait_commit"}:
            if self.state == "inviting":
                self._negotiate()  # Proposal from the leader is also acceptance.
            self.state = "wait_commit"
            self._send(Kind.ACK)
        elif kind == Kind.ACK and self.local < self.peer and self.state in {"proposal", "commit"}:
            self.state = "commit"
            self._send(Kind.COMMIT)
        elif kind == Kind.COMMIT and self.local > self.peer and self.state == "wait_commit":
            if self._send(Kind.COMMIT_ACK):
                self._move()
        elif kind == Kind.COMMIT_ACK and self.local < self.peer and self.state == "commit":
            self._move()
        elif kind in {Kind.HELLO, Kind.READY, Kind.READY_ACK, Kind.HEARTBEAT} and self.state in self.PRIVATE:
            self.last_peer = now
            if kind == Kind.HELLO:
                self.saw_hello = True
                self._send(Kind.READY)
            elif kind == Kind.READY:
                self.saw_ready = True
                self._send(Kind.READY_ACK)
            elif kind == Kind.READY_ACK:
                self.saw_ready_ack = True
            if self.state == "probing" and self.saw_hello and self.saw_ready and self.saw_ready_ack:
                self.state = "active"
                self._emit("start_match", {"peer": self.peer, "match_id": self.match_id})
        elif kind == Kind.REMATCH and self.state in {"active", "results"}:
            if packet.match_id == self.match_id + 1:
                self.remote_rematch = True
                self.last_peer = now
                self._rematch()
            elif packet.match_id == self.match_id and self.state == "active" and self.match_id > 0:
                self._send(Kind.REMATCH_ACK)
        elif kind == Kind.REMATCH_ACK and self.state == "results" and self.local_rematch and packet.match_id == self.match_id + 1:
            self.remote_rematch = True
            self.last_peer = now
            self._rematch()
        return True

    def _move(self):
        self.state = "disconnecting"
        self.deadline = self.now + self.MOVE_TIMEOUT
        self.operation += 1
        self._emit("disconnect", {"reason": "private handoff"}, self.operation)

    def disconnected(self, operation, now):
        self._time(now)
        if operation != self.operation:
            return False
        self.actual_group = None
        if self.state in {"disconnecting", "return_disconnect"}:
            self.state = "joining" if self.state == "disconnecting" else "return_join"
            self.operation += 1
            self._emit("join", self.room if self.state == "joining" else self.main_group, self.operation)
        elif self.state in self.PRIVATE | {"joining"}:
            self._return("unexpected disconnect")
        elif self.state == "main":
            self.state = "offline"
            self._emit("hold_match")
            self._emit("offline", "main group disconnected")
        return True

    def connected(self, room, operation, now):
        self._time(now)
        if operation != self.operation or self.state not in {"joining", "return_join"}:
            return False
        expected = self.room if self.state == "joining" else self.main_group
        if room != expected:
            self.actual_group = room
            self._return("wrong connected group", notify=False)
            return False
        self.actual_group = room
        if self.state == "return_join":
            self._main("returned to main")
        elif now >= self.deadline:
            self._return("private join timeout")
        else:
            self.state = "probing"
            self.last_peer, self.retry_at = now, now + self.RETRY
            self._send(Kind.HELLO)
        return True

    def group_members(self, members, now):
        """Roster check; never authorize a third member even if server admits it."""
        self._time(now)
        if self.state not in self.PRIVATE:
            return
        unexpected = set(members) - {self.local, self.peer}
        if unexpected:
            self._emit("reject_peer", sorted(unexpected))
            self._return("unexpected private room member")

    def match_finished(self, now):
        self._time(now)
        if self.state != "active":
            raise ValueError("No active match")
        self.state = "results"

    def request_rematch(self, now):
        self._time(now)
        if self.state != "results":
            raise ValueError("No result screen")
        self.local_rematch = True
        self._send(Kind.REMATCH, self.match_id + 1)
        self._rematch()

    def _rematch(self):
        if self.state == "results" and self.local_rematch and self.remote_rematch:
            if self.match_id + 1 >= 0xffffffff:
                self._return("match ID exhausted")
                return
            self.match_id += 1
            self.local_rematch = self.remote_rematch = False
            self.state = "active"
            if self._send(Kind.REMATCH_ACK):
                self._emit("rematch", {"peer": self.peer, "match_id": self.match_id})

    def leave(self, now):
        self._time(now)
        if self.state in self.PRIVATE | self.MOVING:
            self._return("player left")
        else:
            self.cancel(now)

    def _return(self, reason, notify=True):
        if self.state in {"return_disconnect", "return_join", "offline", "main"}:
            return
        self._emit("hold_match")
        if notify:
            self._send(Kind.LEAVE)
        self.state = "return_disconnect"
        self.deadline = self.now + self.MOVE_TIMEOUT
        self.operation += 1
        self._emit("disconnect", {"reason": reason}, self.operation)

    def _main(self, reason):
        if self.peer is not None:
            self.retired.append((self.peer, self.token))
            self.retired = self.retired[-self.RETIRED_SESSIONS:]
        self.peer = self.token = self.room = None
        self.received.clear()
        self.state = "main"
        self.actual_group = self.main_group
        self._emit("main_ready", reason)

    def _timeout(self):
        if self.state in self.EARLY:
            self._send(Kind.CANCEL)
            self._main("invitation/handoff timeout")
        elif self.state in self.MOVING | self.PRIVATE:
            self._return("private timeout")
        elif self.state in {"return_disconnect", "return_join"}:
            self.state = "offline"
            self._emit("offline", "main group recovery timeout")

    def tick(self, now):
        self._time(now)
        if self.state in self.EARLY | self.MOVING | {"return_disconnect", "return_join"} and now >= self.deadline:
            self._timeout()
            return
        if self.state in {"active", "results"} and now - self.last_peer >= self.PEER_TIMEOUT:
            self._return("peer heartbeat timeout")
            return
        if now < self.retry_at:
            return
        self.retry_at = now + (self.HEARTBEAT if self.state in {"active", "results"} else self.RETRY)
        kind = {"inviting": Kind.INVITE, "wait_propose": Kind.ACCEPT,
                "proposal": Kind.PROPOSE, "wait_commit": Kind.ACK,
                "commit": Kind.COMMIT, "probing": Kind.HELLO,
                "active": Kind.HEARTBEAT, "results": Kind.HEARTBEAT}.get(self.state)
        if kind is not None:
            self._send(kind)
        if self.state == "results" and self.local_rematch:
            self._send(Kind.REMATCH, self.match_id + 1)
