#include "Core/Tekken6Watch.h"

#include <algorithm>
#include <atomic>

#include "Common/Log.h"
#include "Common/TimeUtil.h"
#include "Core/CoreParameter.h"
#include "Core/MemMap.h"
#include "Core/System.h"
#include "Core/Tekken6QuickMatch.h"

namespace Tekken6Watch {

Shared recorded, watched;

// --- Network form ----------------------------------------------------------------------

namespace {
void PutWord(std::vector<uint8_t> *out, uint32_t word) { for (int i = 0; i < 4; ++i) out->push_back((uint8_t)(word >> (8 * i))); }
}  // namespace

void EncodeFrames(const std::vector<Frame> &frames, size_t from, size_t count, std::vector<uint8_t> *out) {
	static const Frame none;
	for (size_t i = from; i < from + count; ++i) {
		const Frame &frame = frames[i], &before = i ? frames[i - 1] : none;
		uint16_t mask = 0;       // which button words changed; 0x4000: a stick, too; 0x8000: with a sum
		uint32_t sticks = 0;     // which stick words
		int button = 0, stick = 0;
		for (size_t w = 0; w < frame.words.size(); ++w) {
			const bool changed = frame.words[w] != before.words[w];
			if (StickWord(w)) sticks |= (uint32_t)changed << stick++;
			else mask |= changed << button++;
		}
		const bool check = i % CHECK_EVERY == 0 && frame.check;
		if (check) mask |= 0x8000;
		if (sticks) mask |= 0x4000;
		out->push_back((uint8_t)mask);
		out->push_back((uint8_t)(mask >> 8));
		if (sticks) PutWord(out, sticks);
		for (size_t w = 0; w < frame.words.size(); ++w) if (frame.words[w] != before.words[w]) PutWord(out, frame.words[w]);
		if (check) PutWord(out, frame.check);
	}
}

bool DecodeFrames(const uint8_t *data, size_t size, size_t count, Round *round) {
	if (count > MAX_FRAMES || round->frames.size() + count > MAX_FRAMES || size < 2 * count) return false;
	std::vector<Frame> added;
	added.reserve(count);
	Frame frame = round->frames.empty() ? Frame{} : round->frames.back();
	size_t at = 0;
	const auto word = [&](uint32_t *to) {
		if (size - at < 4) return false;
		*to = (uint32_t)data[at] | (uint32_t)data[at + 1] << 8 | (uint32_t)data[at + 2] << 16 | (uint32_t)data[at + 3] << 24;
		at += 4;
		return true;
	};
	for (size_t i = 0; i < count; ++i) {
		if (size - at < 2) return false;
		const uint32_t mask = data[at] | data[at + 1] << 8;
		at += 2;
		uint32_t sticks = 0;
		if ((mask & 0x4000) && (!word(&sticks) || sticks >> 2 * 12)) return false;
		int button = 0, stick = 0;
		for (size_t w = 0; w < frame.words.size(); ++w)
			if ((StickWord(w) ? sticks >> stick++ : mask >> button++) & 1 && !word(&frame.words[w])) return false;
		frame.check = 0;
		if ((mask & 0x8000) && !word(&frame.check)) return false;
		added.push_back(frame);
	}
	if (at != size) return false;
	round->frames.insert(round->frames.end(), added.begin(), added.end());
	return true;
}

// --- The game --------------------------------------------------------------------------

namespace {

constexpr uint32_t HUB_POINTER = 0x08BFDAF0, ROOM_POINTER = 0x08C1B8F4, INPUTS_POINTER = 0x08C19CCC;
constexpr uint32_t BATTLE_MODE_CODE = 0x08BC57A8;
constexpr uint32_t FIGHT_STEP = 0x08C140B4, FIGHT_DECIDED = 5;  // 4: they fight, 5: K.O. or time over, 7: win pose
constexpr uint32_t WON_ROUNDS[2] = { 0x08C078D0, 0x08C08200 };  // of the two fighters, as the lamps show them
constexpr uint32_t RING = 300;
// A spectator plays the fight some seconds late, so that nobody sees when the network stops for a
// moment. What is there and not played yet is the reserve. It starts with the frames that come while
// the fight is loading (the lobby waits for some before that). When it gets small the game
// runs a little slower, which makes it grow again: every stop leaves more reserve for the next one.
constexpr uint32_t GO_ON_FRAMES = 90;   // after the reserve was empty: with this many again
constexpr uint32_t ROUND_CLOSED = 3;     // flips after the last frame of a decided round
constexpr uint32_t WRONG_CHECKS = 15;    // about 2 s with another health
constexpr uint32_t FAST_FROM = 1200, FAST_TO = 300;  // frames behind: worth to catch up from 20 s on, until the usual reserve is left
constexpr struct { uint32_t below; int fps; } SLOWER[] = { { 60, 54 }, { 150, 56 }, { 270, 58 } };  // by the reserve
constexpr uint32_t AHEAD = 200;         // frames handed to the game at a time, below its ring of 300

uint32_t Read(uint32_t at) { return Memory::IsValidRange(at, 4) ? Memory::ReadUnchecked_U32(at) : 0; }

uint32_t BattleMode() {
	const uint32_t hub = Read(HUB_POINTER), modes = hub ? Read(hub + 0x298) : 0, mode = modes ? Read(modes + 0xA4) : 0;
	return mode && Memory::IsValidRange(mode, 0x410) && Read(mode) == BATTLE_MODE_CODE ? mode : 0;
}

struct Inputs {  // the online mode's buttons of both players
	uint32_t manager = 0, sequence = 0;
	uint32_t records[2]{}, flags[2]{}, producer[2]{};
	bool Load() {
		manager = Read(INPUTS_POINTER);
		if (!manager || !Memory::IsValidRange(manager, 112) || !Read(manager + 16)) return false;
		sequence = Read(manager + 96);
		for (int i = 0; i < 2; ++i) {
			records[i] = Read(manager + 28 + 16 * i);
			flags[i] = Read(manager + 60 + 16 * i);
			producer[i] = Read(manager + 88 + 4 * i);
			if (!Memory::IsValidRange(records[i], RING * RECORD_BYTES) || !Memory::IsValidRange(flags[i], RING)) return false;
		}
		return true;
	}
};

// The game code leaves a sum of the fight's state for every frame (qm_side).
const Tekken6QuickMatch::Mail *Mail() { return Tekken6QuickMatch::FindMail(); }
uint32_t StateCheck(const Tekken6QuickMatch::Mail *mail, uint32_t sequence) {
	const auto &entry = mail->checks[sequence % std::size(mail->checks)];
	return entry.key == (mail->checkRound << 16 | (sequence & 0xFFFF)) ? entry.sum : 0;
}

struct Recorder {
	bool on = false, haveStart = false;
	bool rollback = false, rollbackSeen = false;  // in this round
	uint32_t manager = 0, last = 0, firstStaged = 0, staged = 0, confirmed = 0;
	RoundRecorder round;
	bool inRound = false;
	uint32_t closed = 0;  // flips since the game has put its list of buttons away
	uint32_t published = 0;
	bool fresh = false;  // the won rounds of the last fight are gone
	uint32_t winner = 0;
	// What the game's list has for the next frames, by sequence % 16. The rollback can let go of a
	// round just before its last frame, and the next round empties the list before the next flip.
	struct { uint32_t sequence = ~0u, words[PLAYER_WORDS]{}; } next[2][16];
	double cost = 0.0, most = 0.0;  // of the recording in the fighter's frames, seconds
	uint32_t frames = 0;
	uint32_t checkRound = 0;  // the game code's number of this round
} rec;

struct Player {
	bool stopped = false;
	bool on = false, inRound = false, running = false;
	uint32_t round = 0, last = 0, fed = 0, checked = 0, stuck = 0, wrong = 0;
	bool wantLive = false;
	double waitsSince = 0.0;
	uint32_t stoodAt = ~0u, stood = 0;  // flips at one frame
	uint32_t flips = 0;
	WatchStatus status;
} play;
std::atomic<bool> fast{false};  // we have turned fast forward on
std::atomic<int> slow{0};
std::atomic<int> roundsWon[2]{};
std::mutex statusLock;
WatchStatus sharedStatus;

void Publish(bool over) {
	std::unique_lock<std::mutex> guard(recorded.lock, std::defer_lock);
	// The network thread may be reading: then the next flip does it. Only the end waits.
	if (over) guard.lock();
	else if (!guard.try_lock()) return;
	auto &rounds = recorded.fight.rounds;
	if (rounds.empty() || rounds.back().over) {
		if (rounds.size() >= MAX_ROUNDS) return;
		rounds.emplace_back();
		rounds.back().frames.reserve(6000);
	}
	const auto &frames = rec.round.Frames();
	auto &to = rounds.back().frames;
	to.insert(to.end(), frames.begin() + rec.published, frames.begin() + rec.round.Final());
	rec.published = rec.round.Final();
	rounds.back().over = over;
}

void EndRound() {
	if (!rec.inRound) return;
	// What the rollback has played last was confirmed: a round only ends when it is.
	// Behind it the game plays a frame or two by itself.
	// The last flip was before the last frame: the game code knows how many there were.
	uint32_t end = std::max(rec.staged, rec.last);
	if (const auto *mail = Mail()) for (const auto &entry : mail->checks)
		if (entry.key >> 16 == rec.checkRound && (entry.key & 0xFFFF) > end && (entry.key & 0xFFFF) <= end + 8) end = entry.key & 0xFFFF;
	for (uint32_t s = rec.round.Final(); s < end; ++s) for (int slot = 0; slot < 2; ++slot) {
		const auto &next = rec.next[slot][s % 16];
		if (!rec.round.Has(s, slot) && next.sequence == s) rec.round.Put(s, slot, next.words);
	}
	rec.round.Finish(end);
	if (rec.round.Final() < end) WARN_LOG(Log::sceNet, "Lobby: the round has only %u of its %u frames", rec.round.Final(), end);
	if (rec.round.Changed()) ERROR_LOG(Log::sceNet, "Lobby: %u final frames changed afterwards", rec.round.Changed());
	NOTICE_LOG(Log::sceNet, "Lobby: round recorded, %u frames, rollback from %u to %u", rec.round.Final(), rec.firstStaged, rec.staged);
	Publish(true);
	rec.inRound = false;
}
void BeginRound(uint32_t manager) {
	rec.round = RoundRecorder();
	rec.inRound = true;
	rec.closed = 0;
	rec.rollback = rec.rollbackSeen = false;
	rec.manager = manager;
	rec.last = rec.firstStaged = rec.staged = rec.confirmed = rec.published = 0;
	for (auto &slot : rec.next) for (auto &next : slot) next.sequence = ~0u;
}

void PollRecorder(bool rollbackActive) {
	const uint32_t mode = BattleMode();
	if (!mode) return EndRound();
	const uint32_t step = Read(mode + 0x68);
	const uint32_t room = Read(ROOM_POINTER);
	if (!rec.haveStart && (step == 0xA8 || step == 0xAC) && Memory::IsValidRange(room, ROOM_BYTES)) {
		std::lock_guard<std::mutex> guard(recorded.lock);
		memcpy(recorded.fight.start.room.data(), Memory::GetPointerUnchecked(room), ROOM_BYTES);
		memcpy(recorded.fight.start.block.data(), Memory::GetPointerUnchecked(mode + 0x298), BLOCK_BYTES);
		memcpy(recorded.fight.start.own.data(), Memory::GetPointerUnchecked(mode + 0x1A0), BLOCK_BYTES);
		recorded.fight.started = rec.haveStart = true;
	}
	const uint32_t hub = Read(HUB_POINTER), matches = hub ? Read(hub + 0x2D4) : 0, match = matches ? Read(matches + 0x12C) : 0;
	const uint32_t need = match && Memory::IsValidRange(match, 0x160) ? Memory::ReadUnchecked_U8(match + 0x11E) : 0;
	if (need && !rec.winner && !rollbackActive) {
		const bool won[2] = { Read(WON_ROUNDS[0]) >= need, Read(WON_ROUNDS[1]) >= need };
		if (!won[0] && !won[1]) rec.fresh = true;
		else if (rec.fresh && won[0] != won[1]) rec.winner = won[0] ? 1 : 2;
		if (rec.fresh) for (int i = 0; i < 2; ++i) roundsWon[i] = (int)std::min<uint32_t>(Read(WON_ROUNDS[i]), 9);
	}
	Inputs in;
	if (!rec.haveStart) return;
	if (!in.Load()) {
		// Decided, and no more frames: the spectators need its end now, not when the win pose is over.
		if (rec.inRound && !rollbackActive && Read(FIGHT_STEP) >= FIGHT_DECIDED && ++rec.closed >= ROUND_CLOSED) EndRound();
		return;
	}
	rec.closed = 0;
	if (rec.inRound && in.sequence + 60 < rec.last) EndRound();
	if (!rec.inRound) BeginRound(in.manager);
	rec.last = in.sequence;
	const auto *mail = Mail();
	for (int slot = 0; slot < 2; ++slot) {
		for (uint32_t s = in.sequence; s < in.producer[slot] && s < in.sequence + 8; ++s) {
			auto &next = rec.next[slot][s % 16];
			if (Memory::ReadUnchecked_U8(in.flags[slot] + s % RING) & 1) {
				ReadRecord(Memory::GetPointerUnchecked(in.records[slot] + s % RING * RECORD_BYTES), next.words);
				next.sequence = s;
			}
		}
		const uint32_t first = std::max(rec.round.Final(), in.producer[slot] > RING ? in.producer[slot] - RING : 0);
		for (uint32_t s = first; s < in.producer[slot]; ++s) {
			// Behind the first frame of the rollback only what the rollback says counts.
			if (rec.rollbackSeen && s >= rec.firstStaged && (rollbackActive || s < rec.staged)) break;
			uint32_t words[PLAYER_WORDS];
			if (!(Memory::ReadUnchecked_U8(in.flags[slot] + s % RING) & 1)) continue;
			ReadRecord(Memory::GetPointerUnchecked(in.records[slot] + s % RING * RECORD_BYTES), words);
			rec.round.Put(s, slot, words);
		}
	}
	if (mail) for (uint32_t s : { in.sequence, in.sequence - 1 })
		if (mail->checks[s % std::size(mail->checks)].key == (mail->checkRound << 16 | (s & 0xFFFF))) rec.checkRound = mail->checkRound;
	if (mail) for (uint32_t s = in.sequence > 48 ? in.sequence - 48 : 0; s < in.sequence; ++s) {
		if (const uint32_t check = StateCheck(mail, s)) rec.round.Check(s, check);
	}
	// Without rollback a frame is final as soon as it was played.
	uint32_t end = in.sequence;
	if (rollbackActive && rec.rollbackSeen) end = std::min(end, rec.confirmed);
	else if (rec.rollbackSeen && in.sequence <= rec.staged) end = rec.confirmed;  // still in its last frames
	if (end > 2) rec.round.Finish(end - 2);  // the state's sum of a frame is there when the next one is
	Publish(false);
}

void SetFast(bool on) {
	if (fast == on) return;
	fast = on;
	PSP_CoreParameter().fastForward = on;
}

void PollPlayer() {
	const uint32_t mode = BattleMode();
	WatchStatus &st = play.status;
	Inputs in;
	if (!mode || !in.Load()) {
		if (play.inRound && !mode) st.finished = true;
	} else {
		std::unique_lock<std::mutex> guard(watched.lock);
		const auto &fight = watched.fight;
		if (play.inRound && in.sequence + 60 < play.last) {
			++play.round;
			play.fed = play.checked = play.stuck = 0;
			play.running = false;
		}
		play.inRound = st.playing = true;
		play.last = in.sequence;
		const Round *round = play.round < fight.rounds.size() ? &fight.rounds[play.round] : nullptr;
		const uint32_t have = round ? (uint32_t)round->frames.size() : 0;
		// The start of a round empties the game's list, and near its end the game adds this device's own buttons.
		for (int slot = 0; slot < 2; ++slot) if (play.fed && in.producer[slot] != play.fed) play.fed = in.sequence;
		if (play.running && play.fed <= in.sequence && play.fed >= have && !(round && round->over)) {
			play.running = false;  // the network is late: the game waits by itself; collect a cushion again
			++st.waits;
			play.waitsSince = time_now_d();
			NOTICE_LOG(Log::sceNet, "Lobby: nothing left to watch, round %u frame %u", play.round + 1, in.sequence);
		}
		if (!play.running && round && (round->over || !st.waits || have >= in.sequence + GO_ON_FRAMES)) {
			play.running = true;
			if (play.waitsSince) NOTICE_LOG(Log::sceNet, "Lobby: it goes on after %.1f s", time_now_d() - play.waitsSince);
			play.waitsSince = 0.0;
		}
		if (play.running && round) {
			const uint32_t end = std::min(have, in.sequence + AHEAD);
			for (uint32_t s = std::max(play.fed, in.sequence); s < end; ++s) {
				for (int slot = 0; slot < 2; ++slot) {
					WriteRecord(round->frames[s].words.data() + slot * PLAYER_WORDS, Memory::GetPointerWriteUnchecked(in.records[slot] + s % RING * RECORD_BYTES));
					Memory::WriteUnchecked_U8(1, in.flags[slot] + s % RING);
				}
			}
			// Every frame of the round is played, and still the game waits for one: nothing in it counts any more.
			if (round->over && have && in.sequence >= have) {
				if (++play.stuck > 45 && in.sequence >= have + 10) {
					st.finished = true;  // the round did not end there: the fighters lost each other in it
				} else if (play.stuck > 45) {
					Frame quiet = round->frames.back();
					for (size_t w = 0; w < quiet.words.size(); ++w) if (w % PLAYER_WORDS < 6 && w % PLAYER_WORDS % 3) quiet.words[w] = 0;
					for (int slot = 0; slot < 2; ++slot) {
						WriteRecord(quiet.words.data() + slot * PLAYER_WORDS, Memory::GetPointerWriteUnchecked(in.records[slot] + in.sequence % RING * RECORD_BYTES));
						Memory::WriteUnchecked_U8(1, in.flags[slot] + in.sequence % RING);
						Memory::WriteUnchecked_U8(0, in.flags[slot] + (in.sequence + 1) % RING);
						Memory::WriteUnchecked_U32(in.sequence + 1, in.manager + 88 + 4 * slot);
					}
					play.fed = in.sequence + 1;
					++st.extra;
				}
			} else {
				play.stuck = 0;
			}
			if (end > play.fed) {
				for (int slot = 0; slot < 2; ++slot) {
					Memory::WriteUnchecked_U32(end, in.manager + 88 + 4 * slot);
					Memory::WriteUnchecked_U8(0, in.flags[slot] + end % RING);  // here it has to wait for more
				}
				play.fed = end;
			}
		}
		const auto *mail = Mail();
		if (mail && round) {
			play.checked = std::max(play.checked, in.sequence > 48 ? in.sequence - 48 : 0);
			for (; play.checked + 1 < in.sequence && play.checked < have; ++play.checked) {
				const uint32_t theirs = round->frames[play.checked].check, ours = StateCheck(mail, play.checked);
				if (!theirs || !ours) continue;
				++st.checked;
				if (theirs != ours && !st.inexact++)
					WARN_LOG(Log::sceNet, "Lobby: the watched fight is not the same to the last bit in round %u from frame %u", play.round + 1, play.checked);
				if ((theirs ^ ours) & 0xFFFF) ++play.wrong; else play.wrong = 0;
				if (play.wrong >= WRONG_CHECKS && !st.different) {
					st.different = true;
					ERROR_LOG(Log::sceNet, "Lobby: the watched fight is different in round %u from frame %u", play.round + 1, play.checked);
				}
			}
		}
		st.round = play.round;
		st.frame = in.sequence;
		st.buffered = have > in.sequence ? have - in.sequence : 0;
	}
	{	// Who comes late sees the fight from its start, fast until it is live. So does who has fallen behind.
		std::lock_guard<std::mutex> guard(watched.lock);
		const auto &rounds = watched.fight.rounds;
		uint32_t left = 0;
		for (size_t i = play.round; i < rounds.size(); ++i) left += (uint32_t)rounds[i].frames.size();
		st.behind = left > play.last ? left - play.last : 0;
	}
	if (st.behind <= FAST_TO) play.wantLive = false;
	SetFast(play.wantLive && !st.finished && !st.different);
	st.farBehind = st.behind > FAST_FROM;
	int fps = 0;
	bool over;
	{ std::lock_guard<std::mutex> guard(watched.lock); over = watched.fight.over; }
	if (st.playing && !over && !fast) for (const auto &step : SLOWER) if (st.behind < step.below) { fps = step.fps; break; }
	slow = fps;
	if (st.playing && ++play.flips % 300 == 0) NOTICE_LOG(Log::sceNet, "Lobby: spectator in round %u at frame %u, reserve %u frames, %d fps%s", play.round + 1, play.last, st.behind, fps ? fps : 60, over ? ", the fight is over" : "");
	if (play.last != play.stoodAt || !st.playing || over) { play.stoodAt = play.last; play.stood = 0; }
	st.waiting = ++play.stood > 60 && !play.running;
	st.catchingUp = fast;
	std::lock_guard<std::mutex> guard(statusLock);
	sharedStatus = st;
}

}  // namespace

bool Recording() { return rec.on; }
bool InBattle() { return BattleMode() != 0; }
uint32_t Winner() { return rec.on ? rec.winner : 0; }
void StartRecording() {
	std::lock_guard<std::mutex> guard(recorded.lock);
	recorded.fight = Fight();
	rec = Recorder();
	rec.on = true;
	roundsWon[0] = roundsWon[1] = 0;
}
void StopRecording() {
	if (!rec.on) return;
	EndRound();
	std::lock_guard<std::mutex> guard(recorded.lock);
	recorded.fight.over = true;
	recorded.fight.winner = rec.winner;
	NOTICE_LOG(Log::sceNet, "Lobby: fight recorded, %d rounds, winner %u; it cost %.1f us a frame, %.0f at most", (int)recorded.fight.rounds.size(), rec.winner,
		rec.frames ? rec.cost / rec.frames * 1e6 : 0.0, rec.most * 1e6);
	rec.on = false;
}
void NoteStaged(uint32_t sequence, const uint8_t *player1, const uint8_t *player2) {
	if (!rec.on || !rec.haveStart) return;
	const uint8_t *records[2] = { player1, player2 };
	uint32_t words[PLAYER_WORDS];
	if (!rec.rollbackSeen) {
		rec.rollbackSeen = true;
		rec.firstStaged = rec.staged = rec.confirmed = sequence;
	}
	for (int slot = 0; slot < 2; ++slot) {
		ReadRecord(records[slot], words);
		rec.round.Put(sequence, slot, words);
	}
	rec.staged = std::max(rec.staged, sequence + 1);
}
void NoteConfirmed(uint32_t end) { if (rec.on && rec.rollbackSeen) rec.confirmed = std::max(rec.confirmed, end); }

void StartWatching() {
	{ std::lock_guard<std::mutex> guard(watched.lock); watched.fight = Fight(); }
	play = Player();
	play.on = true;
	std::lock_guard<std::mutex> guard(statusLock);
	sharedStatus = {};
}
void StopWatching() { play.on = false; slow = 0; SetFast(false); }
void CatchUp() { play.wantLive = true; }
void StopFeeding() { play.stopped = true; slow = 0; SetFast(false); }
bool CatchingUp() { return fast; }
int SlowTo() { return slow; }
int RoundsWon(int player) { return roundsWon[player & 1]; }
bool Watching() { return play.on; }
WatchStatus GetWatchStatus() { std::lock_guard<std::mutex> guard(statusLock); return sharedStatus; }

void Poll(bool rollbackActive) {
	if (rec.on) {
		const double start = time_now_d();
		PollRecorder(rollbackActive);
		const double took = time_now_d() - start;
		rec.cost += took;
		rec.most = std::max(rec.most, took);
		++rec.frames;
	}
	if (play.on && !play.stopped) PollPlayer();
}
void Shutdown() {
	StopRecording();
	StopWatching();
	rec = Recorder();
	play = Player();
}

}  // namespace Tekken6Watch
