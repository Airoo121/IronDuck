#pragma once

// Watching a Tekken 6 fight, like the lobbies of Tekken 6 on PS3.
//
// A fight is the same on every device that gets the same start data and the same buttons. So a
// fighter's app keeps the final buttons of every frame (with rollback: only the ones both devices
// have confirmed), and Tekken6Lobby sends them to the others in the lobby. Their game plays the
// same fight with them, a moment later. The fighters never wait for anybody: nothing here is
// asked for or waited for in a frame of the fight.

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

namespace Tekken6Watch {

constexpr size_t RECORD_BYTES = 76;  // the game's record of one player's buttons in one frame
constexpr size_t PLAYER_WORDS = RECORD_BYTES / 4;
// Six words of buttons and the last one are all that differs without the analog stick. The twelve
// between them are zero then; with it they have where the stick is.
inline bool StickWord(size_t word) { const size_t w = word % PLAYER_WORDS; return w >= 6 && w < PLAYER_WORDS - 1; }
constexpr size_t MAX_FRAMES = 20000; // of one round; the longest is far below this
constexpr size_t MAX_ROUNDS = 12;

struct Frame {
	std::array<uint32_t, 2 * PLAYER_WORDS> words{};
	uint32_t check = 0;  // of the fight's state in this frame, 0 unknown
	bool SameButtons(const Frame &other) const { return words == other.words; }
};

inline void ReadRecord(const uint8_t *record, uint32_t *words) { memcpy(words, record, RECORD_BYTES); }
inline void WriteRecord(const uint32_t *words, uint8_t *record) { memcpy(record, words, RECORD_BYTES); }

// One round while it is played. Frames can come more than once (a rollback plays them again);
// the last one counts, until Finish() has made it final.
class RoundRecorder {
public:
	void Put(uint32_t sequence, int slot, const uint32_t *words) {
		if (sequence >= MAX_FRAMES) return;
		if (sequence >= frames_.size()) {
			frames_.resize(sequence + 1);
			have_.resize(sequence + 1);
		}
		uint32_t *to = frames_[sequence].words.data() + slot * PLAYER_WORDS;
		if (sequence < final_) {
			if (memcmp(to, words, PLAYER_WORDS * 4) != 0) ++changed_;
			return;
		}
		memcpy(to, words, PLAYER_WORDS * 4);
		have_[sequence] |= 1 << slot;
	}
	void Check(uint32_t sequence, uint32_t check) { if (sequence < frames_.size() && sequence >= final_) frames_[sequence].check = check; }
	bool Has(uint32_t sequence, int slot) const { return sequence < have_.size() && (have_[sequence] >> slot & 1); }
	// Every frame before `end` is final, as far as both players' buttons are here without a gap.
	void Finish(uint32_t end) { while (final_ < end && final_ < have_.size() && have_[final_] == 3) ++final_; }
	uint32_t Final() const { return final_; }
	uint32_t Changed() const { return changed_; }  // must stay 0
	const std::vector<Frame> &Frames() const { return frames_; }
private:
	std::vector<Frame> frames_;
	std::vector<uint8_t> have_;
	uint32_t final_ = 0, changed_ = 0;
};

struct Round {
	std::vector<Frame> frames;
	bool over = false;  // no more frames
};
constexpr size_t ROOM_BYTES = 0x12C, BLOCK_BYTES = 0xF8;
struct Start {  // how the fight starts, from the game of one of the two fighters
	std::array<uint8_t, ROOM_BYTES> room{};
	std::array<uint8_t, BLOCK_BYTES> block{};  // what that game got from the other fighter's
	std::array<uint8_t, BLOCK_BYTES> own{};    // and what it sent
};
struct Fight {
	bool started = false;
	Start start;
	std::vector<Round> rounds;
	bool over = false;  // no more rounds
	uint32_t winner = 0;  // 1 or 2 when it is over and was played to the end
};

// Frames as they go over the network: only the words that changed since the frame before.
constexpr uint32_t CHECK_EVERY = 8;
void EncodeFrames(const std::vector<Frame> &frames, size_t from, size_t count, std::vector<uint8_t> *out);
// Adds `count` frames behind the ones in `round`. False and nothing added when the data is damaged.
bool DecodeFrames(const uint8_t *data, size_t size, size_t count, Round *round);

// --- The game's side. Emu thread, except where it says any thread. ---------------------

// A fighter in a lobby: keep the next fight. It is over with StopRecording().
void StartRecording();
void StopRecording();
// Any thread: `f` gets the fight as far as it is final.
template <class F> void WithRecorded(F f);
// From the rollback session: the buttons frame `sequence` is played with now, and up to where
// nothing changes any more (all corrections are done).
bool Recording();
void NoteStaged(uint32_t sequence, const uint8_t *player1, const uint8_t *player2);
void NoteConfirmed(uint32_t end);

// A spectator: the fight to play. Any thread adds to it.
void StartWatching();
void StopWatching();
bool Watching();
template <class F> void WithWatched(F f);
struct WatchStatus {
	bool playing = false;    // the game plays the fight
	bool finished = false;   // everything there was has been played
	bool different = false;  // this fight is not the one of the fighters any more: their health is not the same for a while
	uint32_t inexact = 0;    // sums that were not the same to the last bit
	uint32_t round = 0, frame = 0, buffered = 0, checked = 0, waits = 0;
	uint32_t behind = 0;       // frames that are here and not played yet, of all rounds
	bool farBehind = false;    // worth to ask whether to catch up
	bool catchingUp = false;   // the game runs as fast as it can
	bool waiting = false;      // for more than a moment: nothing to play
	uint32_t extra = 0;  // frames nobody has sent, at the end of a round
};
WatchStatus GetWatchStatus();
void CatchUp();          // the spectator wants to be live
void StopFeeding();  // the spectator goes: no more buttons
bool CatchingUp();  // the game runs as fast as it can
int SlowTo();       // frames a second for a spectator who has not much left to play, 0 as usual
int RoundsWon(int player);  // any thread: in the fight that is being recorded; player 0 or 1
uint32_t Winner();  // of the fight that is being recorded: 1 or 2, 0 not yet. Emu thread.
bool InBattle();  // the online battle mode runs
// Every flip, also in a fight.
void Poll(bool rollbackActive);
void Shutdown();

struct Shared { std::mutex lock; Fight fight; };
extern Shared recorded, watched;
template <class F> void WithRecorded(F f) { std::lock_guard<std::mutex> guard(recorded.lock); f(recorded.fight); }
template <class F> void WithWatched(F f) { std::lock_guard<std::mutex> guard(watched.lock); f(watched.fight); }

}  // namespace Tekken6Watch
