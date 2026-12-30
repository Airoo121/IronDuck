# ISO room coordinator adapter contract

`protocol.py` is an executable specification. `test_protocol.py` runs an in-memory transport and synthetic membership events. Neither file connects to PPSSPP, reads game memory, changes an ISO, or proves Tekken 6 multiplayer behavior.

## Fixed packet

All integers are little endian. Receive must require exactly 64 bytes before reading fields. Offset/count:

| Offset | Bytes | Field |
|---:|---:|---|
| 0 | 4 | `T6AR` magic |
| 4 | 1 | version 1 |
| 5 | 1 | kind 1..15 |
| 6 | 2 | flags; must be zero |
| 8 | 6 | source MAC |
| 14 | 6 | target MAC |
| 20 | 16 | nonzero session nonce |
| 36 | 8 | derived private group, alphanumeric ASCII |
| 44 | 4 | sequence 1..0xfffffffe |
| 48 | 4 | match ID 0..0xfffffffe |
| 52 | 4 | CRC32 of whole packet with this field zero |
| 56 | 8 | reserved; must be zero |

The group uses portable FNV-1a 64-bit of `T6AR1` + sorted MAC bytes + full nonce, modulo 36^7, encoded as `P` plus seven base36 characters. Hash collisions are possible. Never treat a group name as identity or as a password: both MACs and the full nonce must match. If the derived group equals the saved main group, generate a different nonce rather than reusing the public group. An unrelated pair in the private group causes participant rejection and bounded return to main.

The ISO implementation needs a separate safely owned control channel or a dispatcher that distinguishes these packets from native Tekken traffic. The specification does not choose a PSP port or change native game packets. It is not valid to inject a new packet into the existing native parser and hope the magic is ignored.

## Events from the game

- `invite(peer, nonce, now)`: selected known participant and local invitation consent. Nonce generation must avoid reuse across sessions/reboots.
- `receive(packet, actual_sender_mac, now)`: the transport's sender must agree with the header source. The selected native peer directory must supply known identities. The 32-entry model directory is only a storage bound; it does not increase the native lobby or matching participant limit.
- `accept/decline/cancel`: actual native invitation UI decision.
- `disconnected(operation_id, now)` and `connected(group, operation_id, now)`: actual asynchronous ad-hoc control completion, not merely a syscall returning zero. Each operation ID increments; stale callback generations cannot advance a new operation.
- `group_members(members, now)`: fresh membership snapshot before authorizing a match and after later membership changes. Standard groups admit third clients; this adapter must keep the native match participant set limited to the selected pair.
- `match_finished/request_rematch/leave`: existing result/rematch/lobby-return decisions. One player's rematch request alone is insufficient.
- `tick(now)`: serviced throughout handoff, loading, results, and play. Integer monotonic milliseconds; backward time is rejected. A stopped/crashed emulator cannot service this watchdog. The surviving running client can recover from missed heartbeats.

## Actions to execute

Drain after every method; maximum action queue length is 32. The adapter must execute actions in order. A send action is a targeted 64-byte unicast; retry WOULD_BLOCK without allowing a later disconnect action to overtake a pending COMMIT_ACK. Adapter-level flush/deadline failures must initiate recovery. UDP final acknowledgment loss can still strand one peer temporarily, and both controllers therefore enforce private-ready/timeouts before match start.

`hold_match` gates the native transition; it never pauses or changes the fight's frame timing. `disconnect`/`join` keep the network library alive and must reuse safe native worker/socket ownership. Explicitly drain or recreate owned control sockets to avoid queued packets from an earlier group. `start_match` and `rematch` invoke the existing native flow only after the pair/session barrier. `main_ready` refreshes discovery in the exact saved main group. `reject_peer` excludes the unexpected MAC from native match state, not from the server. `offline` restores the existing usable network/offline menu after a bounded recovery failure.

The state does not allocate dynamically growing peer/session tables: model bounds are 32 known identities, 32 received sequence records, eight retired peer/session pairs, and 32 actions. Duplicate identical sequence/body is processed idempotently; conflicting sequence reuse and packets older than the receive window are dropped. Reordered new packets within the window are permitted. The active full nonce prevents earlier sessions from affecting an active session. The eight retired identities stop recent invitations from reopening completed sessions; this is not indefinite replay protection and is not cryptographic authentication.

## Tests and remaining gates

Run `python work/lobby-system/test_protocol.py`. The tests cover packet integrity/size/header, invitation rejection/cancellation, crossed invitations, reordering/duplicates/loss, a permanently lost final commit ACK, missing private-ready, tagged/wrong-group callbacks, sequence windows, one-way loss/crashed-peer model, third participant, mutual retained-room rematches, and two simultaneous pairs with a fifth participant staying in main. Exact saved main group return is checked.

Live gates remain native hook ownership, packet interception, normal UI invitation behavior, both-client handoff, rematches, either-side return, three-client main-lobby noninterruption, five-client concurrent pairs, PC/Android standard PPSSPP and configured relay failure recovery. No model result should be reported as a completed ISO feature.
