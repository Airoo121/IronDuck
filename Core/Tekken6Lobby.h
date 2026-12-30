#pragma once

// Player lobbies for Tekken 6, like the ones on PS3: up to ten people, two fight, the others
// watch (Core/Tekken6Watch.h). Two who are ready are asked, choose side and character, and the one
// who accepted last chooses the map. They fight a series, best of what the lobby was made with. Then
// the winner stays and the next one is asked.
//
// Nothing has to be installed on a server. The apps talk over the server's packet relay, each
// with a session of its own beside the game's, so a lobby stays together while its members fight
// or watch in different rooms. A new player finds lobbies in the server's own list of rooms: their
// names start with L (waiting), K (a fight) or W (somebody watches), and whoever made the room
// answers what lobby it belongs to.
//
// One member, the host, decides (who is next, who fights) and tells the others. When the host
// goes, the one who is there the longest takes over.

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Core/Tekken6QuickMatch.h"
#include "Core/Tekken6Watch.h"

namespace Tekken6Lobby {

using MAC = Tekken6QuickMatch::MAC;
using Choice = Tekken6QuickMatch::Choice;
using Bytes = std::vector<uint8_t>;

constexpr uint8_t WIRE_VERSION = 8;     // others do not understand each other
constexpr int RELAY_PORT_NUMBER = 10091;  // of our session at the relay
constexpr size_t MIN_MEMBERS = 2, MAX_MEMBERS = 10;
constexpr uint8_t MAX_ROUNDS_TO_WIN = 5;  // the game's limit
constexpr size_t MAX_NAME = 12;         // of a lobby, as a player's in the game
constexpr double TELL_SECONDS = 0.5;
constexpr double LOST_SECONDS = 9.0;    // somebody who said nothing for this long is gone
constexpr double LOST_IN_FIGHT = 25.0;  // but not so soon while two fight: a bad connection must not end anything
constexpr double GONE_SECONDS = 5.0;    // except the opponent of somebody who is already back from the fight
constexpr double RETURN_SECONDS = 600.0; // who was only silent is taken back without joining again
constexpr double HOST_ALIVE_SECONDS = 3.0;
constexpr double JOIN_SECONDS = 6.0;
constexpr double SEAT_SECONDS = 15.0;   // to get ready when the opponent is and somebody else waits; then the next one comes
constexpr double IDLE_SEAT_SECONDS = 60.0;  // and when the opponent is not ready either
constexpr double START_COUNTDOWN = 3.0; // both said it: 3, 2, 1
constexpr double PICK_SECONDS = 60.0;   // then side and character; what the cursor is on counts when the time is over
constexpr double MAP_SECONDS = 30.0;    // and the map
constexpr double PICK_GRACE = 10.0;     // whoever has still not chosen then is not there any more
constexpr double BACK_SECONDS = 15.0;    // the next fight waits this long for the ones who watched the last one
constexpr double ALONE_DONE_SECONDS = 20.0;  // one fighter is back, the other one is not
constexpr double NEXT_SECONDS = 3.0;     // everybody is back: who comes next is shown for this long
constexpr uint16_t NO_CODE = 0xFFFF;     // a lobby without a passcode; with one it is 0 to 9999

constexpr uint8_t RANDOM_MAP = 0xFF, MAPS = 0x28;
constexpr uint8_t MOST_BATTLES = 10;    // of a series; UNLIMITED ends there, too
constexpr uint8_t UNLIMITED = 0;        // as "best of"

// What a lobby is made with.
struct Rules {
	uint8_t bestOf = 3;  // battles of a series, or UNLIMITED
	uint8_t rounds = 3;  // to win a battle
	uint8_t time = 2;    // of a round: Tekken6QuickMatch::TIMES[time] seconds
	uint8_t slots = 4;   // most members
	bool Valid() const { return bestOf <= MOST_BATTLES && rounds >= 1 && rounds <= MAX_ROUNDS_TO_WIN && time < std::size(Tekken6QuickMatch::TIMES) && slots >= MIN_MEMBERS && slots <= MAX_MEMBERS; }
};

struct Packet { MAC to{}; Bytes bytes; };

// A series is over when nobody can catch up any more, or all its battles are played.
inline bool SeriesOver(uint8_t bestOf, int won1, int won2) {
	const int most = bestOf ? bestOf : MOST_BATTLES;
	return won1 + won2 >= most || (bestOf && std::max(won1, won2) > most / 2);
}
// Who stays, player 1 or 2: the one with more wins, else the winner of the last battle.
inline uint8_t SeriesWinner(int won1, int won2, uint8_t last) { return won1 > won2 ? 1 : won2 > won1 ? 2 : last; }

enum class Place : uint8_t { LOBBY, FIGHTING, WATCHING };
struct Member {
	uint32_t id = 0;
	MAC mac{};
	std::string name;
	Choice choice;
	Place place = Place::LOBBY;
	uint32_t answered = 0;  // the fight this member was asked about last
	bool yes = false;
	uint32_t done = 0;      // the last fight this member is back from
	uint8_t winner = 0;     // of it: who stays, player 1 or 2, 0 it was not finished
	bool gaveUp = false;    // chose to go back to the lobby before the series was over
	uint32_t picked = 0;    // the fight `choice` is final for
	uint32_t mapFight = 0;  // the fight `map` is for
	uint8_t map = RANDOM_MAP;
	uint8_t battle = 0, won1 = 0, won2 = 0;  // of a fighter: the battle of the series and how many each has won
	uint32_t wins = 0;      // in a row, in this lobby; the host counts
	uint32_t order = 0;     // of the host: who came first has the lowest number
	// READY: wants the next fight. Whoever declines or does not answer is not, until the next press.
	bool ready = false;
	uint32_t readyCount = 0;  // presses of READY
	uint32_t refused = 0;     // of the host: the press that was used up
	uint32_t declines = 0;    // times this player did not want the next battle
	uint8_t score = 0;        // rounds this fighter has won in the fight
	bool late = false;        // watches a fight from its start, long behind the others
	bool away = false;        // of the host: did not get ready in time; until the next press of a button
	double heard = 0.0;       // of the host
	bool Ready() const { return ready && readyCount != refused; }
	bool Here() const { return Ready() && place == Place::LOBBY; }
};
enum class Phase : uint8_t { WAITING, COUNTDOWN, PICK, FIGHT };
struct State {
	uint32_t serial = 0, host = 0;
	std::string name;
	std::vector<Member> members;  // the queue: the first two have the places for the next battle
	Phase phase = Phase::WAITING;
	uint32_t fight = 0;           // its number, or of the one that is asked for
	uint32_t player1 = 0, player2 = 0;
	std::string room;
	Rules rules;
	uint8_t battle = 0, won1 = 0, won2 = 0;  // of the series that runs, or of the last one
	uint32_t picker = 0;          // who accepted last: chooses the map
	uint8_t map = RANDOM_MAP;
	uint32_t overFight = 0, stays = 0;       // the last series that was played, and its winner
	uint32_t refuser = 0, refusals = 0;      // who lost the place or called a battle off last, and how often that was
	bool declined = false;                   // called it off
	uint8_t nextIn = 0;                      // after a series: seconds until the next two can start
	uint8_t seatIn = 0;                      // seconds until who is not ready loses the place, 0 not at all
	uint16_t code = NO_CODE;                 // the passcode; only members get to know it
	const Member *Find(uint32_t id) const {
		for (const auto &m : members) if (m.id == id) return &m;
		return nullptr;
	}
	Member *Find(uint32_t id) { return const_cast<Member *>(std::as_const(*this).Find(id)); }
	int Watching() const { return (int)std::count_if(members.begin(), members.end(), [](const Member &m) { return m.place == Place::WATCHING; }); }
	bool Fighter(uint32_t id) const { return id && (id == player1 || id == player2); }
	uint32_t Battle() const { return fight << 4 | battle; }  // the number of one battle, for the ones who watch
};
struct Found {  // a lobby in the list
	uint32_t lobby = 0;
	MAC mac{};      // who told us
	std::string name;
	uint8_t members = 0;
	Rules rules;
	bool fighting = false, sameGame = false, locked = false;
	double heard = 0.0;
};

// --- Bytes of the messages --------------------------------------------------------------

class Writer {
public:
	Writer(char type, uint32_t lobby, uint32_t from) {
		for (char c : { 'T', '6', 'L', 'B' }) Byte((uint8_t)c);
		Byte(WIRE_VERSION); Byte((uint8_t)type); Word(lobby); Word(from);
	}
	Writer &Byte(uint8_t b) { bytes.push_back(b); return *this; }
	Writer &Half(uint16_t h) { return Byte((uint8_t)h).Byte((uint8_t)(h >> 8)); }
	Writer &Word(uint32_t w) { for (int i = 0; i < 4; ++i) Byte((uint8_t)(w >> (8 * i))); return *this; }
	Writer &Text(std::string_view s, size_t most) { s = s.substr(0, most); Byte((uint8_t)s.size()); for (char c : s) Byte((uint8_t)c); return *this; }
	Writer &Raw(const uint8_t *p, size_t n) { bytes.insert(bytes.end(), p, p + n); return *this; }
	Bytes bytes;
};
class Reader {
public:
	Reader(const uint8_t *data, size_t size) : p_(data), left_(size) {}
	uint8_t Byte() { if (!left_) { ok = false; return 0; } --left_; return *p_++; }
	uint16_t Half() { const uint16_t low = Byte(); return (uint16_t)(low | Byte() << 8); }
	uint32_t Word() { uint32_t w = 0; for (int i = 0; i < 4; ++i) w |= (uint32_t)Byte() << (8 * i); return w; }
	std::string Text(size_t most) { const size_t n = Byte(); if (n > most || n > left_) { ok = false; return {}; } std::string s((const char *)p_, n); p_ += n; left_ -= n; return s; }
	void Raw(uint8_t *to, size_t n) { if (n > left_) { ok = false; memset(to, 0, n); return; } memcpy(to, p_, n); p_ += n; left_ -= n; }
	const uint8_t *Rest() const { return p_; }
	size_t Left() const { return left_; }
	bool Done() const { return ok && !left_; }
	bool ok = true;
private:
	const uint8_t *p_;
	size_t left_;
};
struct Header { char type = 0; uint32_t lobby = 0, from = 0; };
inline bool ReadHeader(Reader *r, Header *h) {
	for (char c : { 'T', '6', 'L', 'B' }) if (r->Byte() != (uint8_t)c) return false;
	if (r->Byte() != WIRE_VERSION) return false;
	h->type = (char)r->Byte(); h->lobby = r->Word(); h->from = r->Word();
	return r->ok;
}

// --- The lobby ----------------------------------------------------------------------------

class Lobby {
public:
	enum class Status { OUTSIDE, JOINING, INSIDE, FULL, OTHER_GAME, WRONG_CODE, GONE };

	Lobby(uint32_t id, const MAC &mac, std::string name, uint32_t game, uint32_t seed) : game_(game), random_(seed | 1) {
		self_.id = id; self_.mac = mac; self_.name = name.substr(0, 32);
	}

	Status GetStatus() const { return status_; }
	uint32_t ID() const { return lobby_; }
	uint32_t Self() const { return self_.id; }
	const State &Get() const { return state_; }
	bool Host() const { return status_ == Status::INSIDE && state_.host == self_.id; }
	const std::vector<Found> &List() const { return list_; }
	double SecondsToStart(double now) const { return std::max(0.0, countAt_ + START_COUNTDOWN - now); }

	void Create(std::string name, const Rules &rules, double now, uint16_t code = NO_CODE) {
		lobby_ = Random() | 1;
		state_ = {};
		state_.serial = 1;
		state_.host = self_.id;
		state_.name = name.substr(0, MAX_NAME);
		state_.rules = rules;
		state_.code = code;
		rest_ = false;
		Fresh();
		self_.order = 1;
		self_.heard = now;
		state_.members.push_back(self_);
		status_ = Status::INSIDE;
		nextTell_ = 0.0;
	}
	void Join(const Found &found, double now, uint16_t code = NO_CODE) {
		lobby_ = found.lobby;
		code_ = code;
		state_ = {};
		Fresh();
		door_ = found.mac;
		status_ = Status::JOINING;
		joinedAt_ = now;
		nextTell_ = 0.0;
	}
	void Leave(double now) {
		if (status_ == Status::INSIDE) {
			if (Host()) {  // the next one is the host now
				Remove(self_.id, now);
				if (!state_.members.empty()) { state_.host = NextHost(); state_.serial += 1000; TellAll(); }
			} else {
				Send(HostMAC(), Writer('B', lobby_, self_.id).bytes);
			}
		} else if (status_ == Status::JOINING) {
			Send(door_, Writer('B', lobby_, self_.id).bytes);
		}
		status_ = Status::OUTSIDE;
		state_ = {};
	}

	// What this player does. Told to the others at once.
	void SetSelf(const Choice &choice, Place place) {
		if (self_.place == place && !memcmp(&self_.choice, &choice, sizeof(choice))) return;
		self_.choice = choice; self_.place = place;
		Changed();
	}
	void SetReady(bool ready) {
		if (ready) ++self_.readyCount;
		self_.ready = ready;
		Changed();
	}
	void SetLate(bool late) { if (self_.late != late) { self_.late = late; Changed(); } }
	// Side and character for this fight.
	void Pick(uint32_t fight, const Choice &choice) {
		self_.choice = choice; self_.picked = fight;
		self_.battle = self_.won1 = self_.won2 = 0;
		Changed();
	}
	void ShowMap(uint8_t map) { if (self_.map != map) { self_.map = map; Changed(); } }  // the other one sees where the cursor is
	void PickMap(uint32_t fight, uint8_t map) { self_.map = map; self_.mapFight = fight; Changed(); }
	void SetBattle(uint8_t battle, uint8_t won1, uint8_t won2) { self_.battle = battle; self_.won1 = won1; self_.won2 = won2; Changed(); }
	void SetScore(uint8_t score) { if (self_.score != score) { self_.score = score; Changed(); } }
	void SetName(const std::string &name) { self_.name = name.substr(0, 32); }
	void Answer(uint32_t fight, bool yes) {
		self_.answered = fight; self_.yes = yes;
		if (!yes) self_.ready = false;
		Changed();
	}
	// Not now: somebody else gets the place.
	void Decline() { ++self_.declines; self_.ready = false; Changed(); }
	void Done(uint32_t fight, uint8_t winner, bool gaveUp = false) { self_.done = fight; self_.winner = winner; self_.gaveUp = gaveUp; Changed(); }

	// The list of lobbies: ask whoever made a room.
	void Ask(const MAC &mac) { Send(mac, Writer('Q', 0, self_.id).Word(game_).bytes); }
	void ForgetList() { list_.clear(); }

	// False: not for the lobby (the fight's own messages).
	bool Receive(const MAC &from, const uint8_t *data, size_t size, double now) {
		Reader r(data, size);
		Header h;
		if (!ReadHeader(&r, &h) || h.from == self_.id) return true;
		switch (h.type) {
		case 'Q': {
			const uint32_t game = r.Word();
			(void)game;
			if (!r.Done() || status_ != Status::INSIDE) return true;
			Send(from, Writer('A', lobby_, self_.id).Word(game_).Text(state_.name, MAX_NAME).Byte((uint8_t)state_.members.size()).Byte(state_.phase == Phase::FIGHT).Raw(RuleBytes(state_.rules).data(), 4).Byte(state_.code != NO_CODE).bytes);
			return true;
		}
		case 'A': {
			Found f;
			f.lobby = h.lobby; f.mac = from;
			f.sameGame = r.Word() == game_;
			f.name = r.Text(MAX_NAME); f.members = r.Byte(); f.fighting = r.Byte() != 0;
			ReadRules(&r, &f.rules);
			f.locked = r.Byte() != 0;
			f.heard = now;
			if (!r.Done() || !f.lobby || f.members > MAX_MEMBERS || !f.rules.Valid()) return true;
			for (auto &old : list_) if (old.lobby == f.lobby) { old = f; return true; }
			if (list_.size() < 64) list_.push_back(f);
			return true;
		}
		case 'J': case 'M': {
			const uint32_t game = h.type == 'J' ? r.Word() : game_;
			const uint16_t code = h.type == 'J' ? r.Half() : NO_CODE;
			Member m;
			if (!ReadMember(&r, &m) || !r.Done() || m.id != h.from) return true;
			m.mac = from;
			if (status_ != Status::INSIDE || h.lobby != lobby_) { if (h.type == 'J') Refuse(from, h.lobby, 0); return true; }
			if (!Host()) {  // the door was another member: the host decides
				if (h.type == 'J' && state_.host != h.from) Send(from, Writer('H', lobby_, self_.id).Raw(HostMAC().data(), 6).bytes);
				return true;
			}
			if (Member *old = state_.Find(h.from)) {
				const bool news = old->place != m.place || old->picked != m.picked || old->mapFight != m.mapFight || old->map != m.map || old->battle != m.battle || old->won1 != m.won1 || old->won2 != m.won2 ||
					memcmp(&old->choice, &m.choice, sizeof(m.choice)) || old->answered != m.answered || old->yes != m.yes || old->done != m.done ||
					old->ready != m.ready || old->readyCount != m.readyCount || old->score != m.score || old->late != m.late;
				m.away = old->away && old->readyCount == m.readyCount; m.wins = old->wins; m.refused = old->refused; m.order = old->order; m.heard = now;
				const bool declines = m.declines != old->declines;
				*old = m;
				if (news) nextTell_ = 0.0;
				if (declines) Declined(h.from);
				return true;
			}
			const auto lost = lost_.find(h.from);
			const bool returns = lost != lost_.end() && now - lost->second.at < RETURN_SECONDS;  // was a member, and was only silent
			if (h.type != 'J' && !returns) return true;
			if (game != game_) Refuse(from, lobby_, 2);
			else if (!returns && state_.code != NO_CODE && code != state_.code) Refuse(from, lobby_, 3);
			else if (state_.members.size() >= state_.rules.slots) Refuse(from, lobby_, 1);
			else {
				if (returns) m.refused = m.readyCount;  // no battle before the next press of READY
				m.away = false;
				m.heard = now; m.wins = m.done = m.answered = m.picked = m.mapFight = 0;
				m.order = 1;
				for (const auto &x : state_.members) m.order = std::max(m.order, x.order + 1);
				state_.members.push_back(m);
				lost_.erase(h.from);
				nextTell_ = 0.0;
			}
			return true;
		}
		case 'H':
			if (status_ == Status::JOINING && h.lobby == lobby_) { r.Raw(door_.data(), 6); if (r.Done()) nextTell_ = 0.0; else status_ = Status::GONE; }
			return true;
		case 'R':
			if (status_ == Status::JOINING && h.lobby == lobby_) { const uint8_t why = r.Byte(); status_ = why == 1 ? Status::FULL : why == 2 ? Status::OTHER_GAME : why == 3 ? Status::WRONG_CODE : Status::GONE; }
			return true;
		case 'B':
			if (Host() && h.lobby == lobby_) { Remove(h.from, now); lost_.erase(h.from); nextTell_ = 0.0; }
			return true;
		case 'S': {
			if (h.lobby != lobby_ || (status_ != Status::INSIDE && status_ != Status::JOINING)) return true;
			State s;
			if (!ReadState(&r, &s) || !r.Done() || s.host == 0) return true;
			if (Host()) {
				// Two parts of a lobby that did not hear each other for a while: one of them joins the other one.
				const bool newer = s.serial > state_.serial || (s.serial == state_.serial && h.from < self_.id);
				if (s.host != h.from || !s.Find(self_.id) || !(state_.members.size() == 1 || newer)) return true;
			} else if (status_ == Status::INSIDE) {
				// Another host only from the old one, or when that one is silent.
				if (s.serial < state_.serial) return true;
				if (s.host != state_.host && h.from != state_.host && now - hostHeard_ < HOST_ALIVE_SECONDS) return true;
			}
			if (!s.Find(self_.id)) {
				if (status_ == Status::INSIDE) status_ = Status::GONE;
				return true;
			}
			if (s.phase == Phase::COUNTDOWN && (state_.phase != Phase::COUNTDOWN || state_.fight != s.fight)) countAt_ = now;
			const uint32_t before = state_.host;
			state_ = std::move(s);
			status_ = Status::INSIDE;
			hostHeard_ = now;
			if (state_.host == self_.id && before != self_.id) TakeOver(now);  // the old host has left
			return true;
		}
		default:
			return false;
		}
	}

	void Step(double now) {
		list_.erase(std::remove_if(list_.begin(), list_.end(), [&](const Found &f) { return now - f.heard > LOST_SECONDS; }), list_.end());
		if (status_ == Status::JOINING) {
			if (now - joinedAt_ > JOIN_SECONDS) { status_ = Status::GONE; return; }
			if (now >= nextTell_) {
				Writer w('J', lobby_, self_.id);
				w.Word(game_).Half(code_);
				WriteMember(&w, self_);
				Send(door_, w.bytes);
				nextTell_ = now + 1.0;
			}
			return;
		}
		if (status_ != Status::INSIDE) return;
		if (!Host()) {
			// The host is gone without a word: the one who is here the longest takes over; the others wait
			// a little longer for it, one after the other.
			const Member *own = state_.Find(self_.id);
			const size_t place = (size_t)std::count_if(state_.members.begin(), state_.members.end(), [&](const Member &m) { return own && m.id != state_.host && m.order < own->order; });
			const bool back = state_.phase == Phase::FIGHT && state_.Fighter(self_.id) && self_.done == state_.fight;  // without the opponent
			if (!back) backFrom_ = 0.0;
			else if (backFrom_ == 0.0) backFrom_ = now;
			// Back from a fight against the host: it is asked for a moment, it may only have been cut off.
			const bool gone = back && state_.Fighter(state_.host) ? now - std::max(hostHeard_, backFrom_) > GONE_SECONDS : now - hostHeard_ > (state_.phase == Phase::FIGHT ? LOST_IN_FIGHT : LOST_SECONDS) + 4.0 * place;
			if (gone) {
				const uint32_t old = state_.host;
				state_.host = self_.id;
				Lose(old, now);
				TakeOver(now);
				return;
			}
			if (now >= nextTell_) {
				Writer w('M', lobby_, self_.id);
				WriteMember(&w, self_);
				Send(HostMAC(), w.bytes);
				nextTell_ = now + TELL_SECONDS;
			}
			return;
		}
		if (Member *me = state_.Find(self_.id)) {  // my own words need no network
			const uint32_t wins = me->wins, refused = me->refused, order = me->order;
			const bool away = me->away && me->readyCount == self_.readyCount;
			const bool declines = me->declines != self_.declines;
			*me = self_;
			me->away = away;
			me->wins = wins; me->refused = refused; me->order = order; me->heard = now;
			if (declines) Declined(self_.id);
		}
		for (size_t i = 0; i < state_.members.size();) {
			const Member &m = state_.members[i];
			if (now - m.heard > Patience(m)) { Lose(m.id, now); nextTell_ = 0.0; }
			else ++i;
		}
		Decide(now);
		if (now >= nextTell_) {
			TellAll();
			// Alone, because the others are gone or because our own connection was: ask at their doors.
			if (state_.members.size() == 1) for (const auto &[id, lost] : lost_) {
				if (now - lost.at >= RETURN_SECONDS) continue;
				Writer w('M', lobby_, self_.id);
				WriteMember(&w, self_);
				Send(lost.mac, w.bytes);
			}
			nextTell_ = now + TELL_SECONDS;
		}
	}
	std::vector<Packet> TakePackets() { return std::exchange(out_, {}); }

private:
	void Decide(double now) {
		auto &s = state_;
		if (s.phase == Phase::WAITING) {
			if (now < waitUntil_) return;
			for (const auto &m : s.members) if (((m.place == Place::WATCHING && !m.late) || m.place == Place::FIGHTING) && now < backUntil_) return;
			// The first two of the queue have the places for the next battle, and only they get ready. The others wait.
			for (size_t i = 2; i < s.members.size(); ++i) s.members[i].refused = s.members[i].readyCount;
			if (s.members.size() < 2) { firstReady_ = 0; seatAt_.clear(); return SetSeconds(0, 0); }
			if (rest_) {  // everybody is back from a series: who comes next is shown for a moment
				if (restAt_ == 0.0) restAt_ = now;
				const double left = restAt_ + NEXT_SECONDS - now;
				if (left > 0.0) return SetSeconds((uint8_t)(left + 0.999), 0);
				rest_ = false;
			}
			const uint32_t ids[2] = { s.members[0].id, s.members[1].id };
			const bool ready[2] = { s.members[0].Here(), s.members[1].Here() };
			if (const uint32_t first = ready[0] == ready[1] ? 0 : ids[ready[1]]; first != firstReady_ && !(ready[0] && ready[1])) {
				firstReady_ = first;
				seatAt_.clear();  // the time to answer starts now
			}
			if (ready[0] && ready[1]) {
				s.player1 = ids[0]; s.player2 = ids[1];
				s.picker = firstReady_ == ids[1] ? ids[0] : ids[1];  // who was ready last chooses the map
				++s.fight;
				s.phase = Phase::COUNTDOWN;
				s.room.clear();
				countAt_ = now;
				firstReady_ = 0;
				seatAt_.clear();
				SetSeconds(0, 0);
				nextTell_ = 0.0;
				++s.serial;
				return;
			}
			// Whoever does not get ready while somebody waits loses the place after some time.
			const bool waits = std::any_of(s.members.begin() + 2, s.members.end(), [](const Member &m) { return m.place == Place::LOBBY && !m.away; });
			double soonest = 1000.0;
			for (int i = 0; i < 2; ++i) {
				if (ready[i] || !waits) { seatAt_.erase(ids[i]); continue; }
				const double left = seatAt_.emplace(ids[i], now).first->second + (ready[!i] ? SEAT_SECONDS : IDLE_SEAT_SECONDS) - now;
				if (left <= 0.0) {
					seatAt_.erase(ids[i]);
					s.Find(ids[i])->away = true;
					s.refuser = ids[i];
					s.declined = false;
					++s.refusals;
					ToEnd(ids[i]);
					nextTell_ = 0.0;
					++s.serial;
					return;
				}
				soonest = std::min(soonest, left);
			}
			return SetSeconds(0, waits ? (uint8_t)(soonest + 0.999) : 0);
		}
		Member *p[2] = { s.Find(s.player1), s.Find(s.player2) };
		if (s.phase == Phase::COUNTDOWN) {
			for (Member *m : p) if (!m || m->place != Place::LOBBY) return CallOff(m, now);  // one of them went away
			if (now - countAt_ < START_COUNTDOWN) return;
			s.phase = Phase::PICK;
			pickAt_ = now;
			nextTell_ = 0.0;
			++s.serial;
			return;
		}
		if (s.phase == Phase::PICK) {
			bool all = true;
			for (Member *m : p) {
				if (!m || m->place != Place::LOBBY || Said(*m, false)) return CallOff(m, now);
				const bool picked = m->picked == s.fight, map = m->id != s.picker || m->mapFight == s.fight;
				if (picked && map) continue;
				all = false;
				if (now - pickAt_ > PICK_SECONDS + PICK_GRACE + (picked ? MAP_SECONDS : 0.0)) return CallOff(m, now);
			}
			if (!all) return;
			const Member *picker = s.Find(s.picker);
			s.map = picker ? picker->map : RANDOM_MAP;
			if (p[0]->choice.side == 1 && p[1]->choice.side == 0) std::swap(s.player1, s.player2);  // nobody's picture has to be turned
			s.phase = Phase::FIGHT;
			s.room = NewRoom('K');
			s.battle = 1; s.won1 = s.won2 = 0;
			backAt_ = 0.0;
			nextTell_ = 0.0;
			++s.serial;
			return;
		}
		// Where they are in their series.
		for (const Member *m : p) {
			if (!m || m->picked != s.fight || m->battle < s.battle || m->won1 + m->won2 < s.won1 + s.won2) continue;
			if (m->battle == s.battle && m->won1 == s.won1 && m->won2 == s.won2) continue;
			s.battle = m->battle; s.won1 = m->won1; s.won2 = m->won2;
			nextTell_ = 0.0;
			++s.serial;
		}
		// The series: over when both are back, or one of them and the other one is gone.
		const bool back[2] = { p[0] && p[0]->done == s.fight, p[1] && p[1]->done == s.fight };
		if ((back[0] || back[1]) && backAt_ == 0.0) backAt_ = now;
		const bool over = (!p[0] || back[0]) && (!p[1] || back[1]);
		if (!over && !(backAt_ > 0.0 && now - backAt_ > ALONE_DONE_SECONDS)) return;
		uint8_t winner = 0;
		for (int i = 0; i < 2; ++i) if (back[i] && p[i]->winner) winner = p[i]->winner;
		if (!winner && !p[0] != !p[1]) winner = p[0] ? 1 : 2;  // the other one has left the lobby
		const uint32_t first = winner == 2 ? s.player2 : s.player1, second = winner == 2 ? s.player1 : s.player2;
		if (Member *m = s.Find(first)) m->wins = winner ? m->wins + 1 : 0;
		if (Member *m = s.Find(second)) m->wins = 0;
		if (winner) ToFront(first);
		ToEnd(second);
		for (uint32_t id : { first, second }) if (Member *m = s.Find(id)) if (m->done == s.fight && m->gaveUp) m->refused = m->readyCount;  // wanted a break
		s.overFight = s.fight; s.stays = winner ? first : 0;
		rest_ = true;
		restAt_ = 0.0;
		s.phase = Phase::WAITING;
		waitUntil_ = now + 1.5;
		backUntil_ = now + BACK_SECONDS;
		nextTell_ = 0.0;
		++s.serial;
	}
	void SetSeconds(uint8_t next, uint8_t seat) {
		if (state_.nextIn == next && state_.seatIn == seat) return;
		state_.nextIn = next;
		state_.seatIn = seat;
		nextTell_ = 0.0;
		++state_.serial;
	}
	bool Said(const Member &m, bool yes) const { return m.answered == state_.fight && m.yes == yes; }
	// No fight: `m` does not want to, does not answer or has gone (nullptr: has left the lobby).
	void CallOff(Member *m, double now) {
		auto &s = state_;
		if (m) {
			s.refuser = m->id;
			++s.refusals;
			s.declined = Said(*m, false);
			if (m->place == Place::LOBBY) m->refused = m->readyCount;  // until the next press of READY
			ToEnd(m->id);
		}
		s.phase = Phase::WAITING;
		waitUntil_ = now + 0.5;
		nextTell_ = 0.0;
		++s.serial;
	}
	void Fresh() {  // in another lobby the numbers start again
		Member m;
		m.id = self_.id; m.mac = self_.mac; m.name = self_.name; m.choice = self_.choice; m.readyCount = self_.readyCount; m.declines = self_.declines;
		self_ = m;
		lost_.clear();
		backFrom_ = 0.0;
	}
	double Patience(const Member &m) const {
		if (state_.phase != Phase::FIGHT) return LOST_SECONDS;
		return backAt_ > 0.0 && state_.Fighter(m.id) && m.done != state_.fight ? GONE_SECONDS : LOST_IN_FIGHT;
	}
	void Declined(uint32_t id) {
		auto &s = state_;
		const size_t place = std::find_if(s.members.begin(), s.members.end(), [&](const Member &m) { return m.id == id; }) - s.members.begin();
		if (s.phase != Phase::WAITING || place > 1) return;
		s.refuser = id;
		s.declined = true;
		++s.refusals;
		seatAt_.erase(id);
		ToEnd(id);
		nextTell_ = 0.0;
		++s.serial;
	}
	void ToEnd(uint32_t id) {  // there nobody is ready
		if (Member *m = state_.Find(id)) { m->wins = 0; m->refused = m->readyCount; }
		Move(id, false);
	}
	void ToFront(uint32_t id) { Move(id, true); }
	void Move(uint32_t id, bool front) {
		auto &m = state_.members;
		const auto it = std::find_if(m.begin(), m.end(), [&](const Member &x) { return x.id == id; });
		if (it == m.end()) return;
		if (front) std::rotate(m.begin(), it, it + 1); else std::rotate(it, it + 1, m.end());
	}
	void Lose(uint32_t id, double now) {  // said nothing for too long
		if (const Member *m = state_.Find(id)) lost_[id] = { now, m->mac };
		Remove(id, now);
	}
	void Remove(uint32_t id, double now) {
		(void)now;
		auto &m = state_.members;
		m.erase(std::remove_if(m.begin(), m.end(), [&](const Member &x) { return x.id == id; }), m.end());
		++state_.serial;
	}
	uint32_t NextHost() const {
		const Member *next = nullptr;
		for (const auto &m : state_.members) if (m.id != state_.host && (!next || m.order < next->order)) next = &m;
		return next ? next->id : 0;
	}
	void TakeOver(double now) {
		for (auto &m : state_.members) m.heard = now;
		state_.serial += 1000;
		countAt_ = pickAt_ = now;
		for (auto &m : state_.members) m.refused = m.ready ? m.readyCount - 1 : m.readyCount;  // as the old host saw it
		backAt_ = waitUntil_ = nextTell_ = 0.0;
		state_.nextIn = state_.seatIn = 0;
		rest_ = false;
		firstReady_ = 0;
		seatAt_.clear();
	}
	void Changed() {
		nextTell_ = 0.0;
	}
	MAC HostMAC() const { const Member *m = state_.Find(state_.host); return m ? m->mac : MAC{}; }

	static std::array<uint8_t, 4> RuleBytes(const Rules &rules) { return { rules.bestOf, rules.rounds, rules.time, rules.slots }; }
	static void ReadRules(Reader *r, Rules *rules) { rules->bestOf = r->Byte(); rules->rounds = r->Byte(); rules->time = r->Byte(); rules->slots = r->Byte(); }
	static void WriteMember(Writer *w, const Member &m) {
		w->Word(m.id).Raw(m.mac.data(), 6).Text(m.name, 32).Byte(m.choice.side).Byte(m.choice.character).Byte(m.choice.costume);
		w->Byte((uint8_t)m.place).Word(m.answered).Byte(m.yes).Word(m.done).Byte(m.winner).Word(m.wins);
		w->Byte(m.Ready()).Word(m.readyCount).Word(m.declines).Byte(m.score).Byte(m.late).Byte(m.away);
		w->Byte(m.gaveUp).Word(m.picked).Word(m.mapFight).Byte(m.map).Byte(m.battle).Byte(m.won1).Byte(m.won2).Word(m.order);
	}
	static bool ReadMember(Reader *r, Member *m) {
		m->id = r->Word(); r->Raw(m->mac.data(), 6); m->name = r->Text(32);
		m->choice.side = r->Byte(); m->choice.character = r->Byte(); m->choice.costume = r->Byte();
		const uint8_t place = r->Byte();
		m->answered = r->Word(); m->yes = r->Byte() != 0; m->done = r->Word(); m->winner = r->Byte(); m->wins = r->Word();
		m->ready = r->Byte() != 0; m->readyCount = r->Word(); m->refused = m->readyCount - 1; m->declines = r->Word(); m->score = r->Byte(); m->late = r->Byte() != 0; m->away = r->Byte() != 0;
		m->gaveUp = r->Byte() != 0; m->picked = r->Word(); m->mapFight = r->Word(); m->map = r->Byte();
		m->battle = r->Byte(); m->won1 = r->Byte(); m->won2 = r->Byte(); m->order = r->Word();
		if (!r->ok || !m->id || place > (uint8_t)Place::WATCHING || m->winner > 2 || !m->choice.Valid() || (m->mac[0] & 1) ||
			(m->map >= MAPS && m->map != RANDOM_MAP) || m->battle > 15 || m->won1 > MOST_BATTLES || m->won2 > MOST_BATTLES) return false;
		m->place = (Place)place;
		return true;
	}
	bool ReadState(Reader *r, State *s) const {
		s->serial = r->Word(); s->host = r->Word(); s->name = r->Text(MAX_NAME);
		const uint8_t phase = r->Byte();
		s->fight = r->Word(); s->player1 = r->Word(); s->player2 = r->Word(); s->room = r->Text(8);
		s->refuser = r->Word(); s->refusals = r->Word(); s->declined = r->Byte() != 0;
		ReadRules(r, &s->rules); s->battle = r->Byte(); s->won1 = r->Byte(); s->won2 = r->Byte(); s->picker = r->Word(); s->map = r->Byte();
		s->overFight = r->Word(); s->stays = r->Word(); s->nextIn = r->Byte(); s->seatIn = r->Byte(); s->code = r->Half();
		const size_t count = r->Byte();
		if (!r->ok || phase > (uint8_t)Phase::FIGHT || count > MAX_MEMBERS || (phase == (uint8_t)Phase::FIGHT && s->room.size() != 8) ||
			!s->rules.Valid() || s->battle > 15 || s->won1 > MOST_BATTLES || s->won2 > MOST_BATTLES || (s->map >= MAPS && s->map != RANDOM_MAP) || (s->code > 9999 && s->code != NO_CODE)) return false;
		for (char c : s->room) if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return false;
		s->phase = (Phase)phase;
		for (size_t i = 0; i < count; ++i) { Member m; if (!ReadMember(r, &m)) return false; s->members.push_back(m); }
		return true;
	}
	void TellAll() {
		Writer w('S', lobby_, self_.id);
		w.Word(state_.serial).Word(state_.host).Text(state_.name, MAX_NAME).Byte((uint8_t)state_.phase);
		w.Word(state_.fight).Word(state_.player1).Word(state_.player2).Text(state_.room, 8).Word(state_.refuser).Word(state_.refusals).Byte(state_.declined);
		w.Raw(RuleBytes(state_.rules).data(), 4).Byte(state_.battle).Byte(state_.won1).Byte(state_.won2).Word(state_.picker).Byte(state_.map).Word(state_.overFight).Word(state_.stays).Byte(state_.nextIn).Byte(state_.seatIn).Half(state_.code).Byte((uint8_t)state_.members.size());
		for (const auto &m : state_.members) WriteMember(&w, m);
		for (const auto &m : state_.members) if (m.id != self_.id) Send(m.mac, w.bytes);
	}
	void Refuse(const MAC &to, uint32_t lobby, uint8_t why) { Send(to, Writer('R', lobby, self_.id).Byte(why).bytes); }
	void Send(const MAC &to, const Bytes &bytes) { if (to != MAC{} && to != self_.mac && out_.size() < 256) out_.push_back({ to, bytes }); }
	uint32_t Random() { random_ ^= random_ << 13; random_ ^= random_ >> 17; random_ ^= random_ << 5; return random_; }
public:
	std::string NewRoom(char first) {
		static const char chars[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
		std::string room(1, first);
		while (room.size() < 8) room += chars[(Random() >> 7) & 31];
		return room;
	}
private:
	uint32_t game_, random_, lobby_ = 0;
	Member self_;
	State state_;
	Status status_ = Status::OUTSIDE;
	MAC door_{};
	std::vector<Found> list_;
	std::vector<Packet> out_;
	bool rest_ = false;  // of the host: a series is over, and the next one has not been asked for yet
	double restAt_ = 0.0;
	uint32_t firstReady_ = 0;            // of the two with the places
	std::map<uint32_t, double> seatAt_;  // since when they could have got ready
	uint16_t code_ = NO_CODE;  // the one we join with
	double nextTell_ = 0.0, joinedAt_ = 0.0, pickAt_ = 0.0, waitUntil_ = 0.0, backUntil_ = 0.0, countAt_ = 0.0, backAt_ = 0.0, hostHeard_ = 0.0;
	double backFrom_ = 0.0;  // our own fight is over, and the host was the opponent
	struct Lost { double at = 0.0; MAC mac{}; };
	std::map<uint32_t, Lost> lost_;
};

// --- The fight on its way to the ones who watch -------------------------------------------

constexpr double PUSH_SECONDS = 0.2;        // the spectators are seconds behind anyway, and up to eight of them must not slow a fighter's connection
constexpr double WANT_SECONDS = 0.4;
constexpr double RESEND_SECONDS = 1.2;     // nothing new arrived for this long: again from where they are
constexpr double OTHER_SECONDS = 1.0;      // nothing for this long: ask the other fighter, who has the same fight
constexpr size_t PACKET_FRAMES = 240, PACKET_BYTES = 1200;

// At a fighter.
class FightSender {
public:
	void Reset(uint32_t fight) { fight_ = fight; watchers_.clear(); }
	uint32_t Fight() const { return fight_; }
	size_t Watchers() const { return watchers_.size(); }
	void Want(const MAC &mac, const Header &h, Reader *r, double now) {
		const uint32_t fight = r->Word();
		const bool start = r->Byte() != 0;
		const uint32_t round = r->Byte(), have = r->Word();
		if (!r->Done() || fight != fight_ || round >= Tekken6Watch::MAX_ROUNDS) return;
		if (!watchers_.count(mac) && watchers_.size() >= MAX_MEMBERS) return;
		Watcher &w = watchers_[mac];
		if (w.round != round || w.have != have || w.start != start || w.heard == 0.0) w.moved = now;
		if (w.heard == 0.0 || round > w.sentRound || (round == w.sentRound && have > w.sent)) { w.sentRound = round; w.sent = have; }
		w.start = start; w.round = round; w.have = have; w.heard = now; w.lobby = h.lobby;
	}
	void Step(const Tekken6Watch::Fight &fight, uint32_t self, double now, std::vector<Packet> *out) {
		if (now < nextPush_) return;
		nextPush_ = now + PUSH_SECONDS;
		for (auto it = watchers_.begin(); it != watchers_.end();) {
			Watcher &w = it->second;
			if (now - w.heard > LOST_IN_FIGHT) { it = watchers_.erase(it); continue; }
			const MAC &mac = it->first;
			++it;
			if (!w.start) {
				if (fight.started && now >= w.nextStart) {
					w.nextStart = now + 0.8;
					out->push_back({ mac, Writer('F', w.lobby, self).Word(fight_).Raw(fight.start.room.data(), fight.start.room.size()).Raw(fight.start.block.data(), fight.start.block.size()).Raw(fight.start.own.data(), fight.start.own.size()).bytes });
				}
				continue;
			}
			if (now - w.moved > RESEND_SECONDS && (w.sentRound != w.round || w.sent != w.have || w.toldOver)) {
				w.sentRound = w.round; w.sent = w.have; w.moved = now; w.toldOver = false;
			}
			for (int packets = 0; packets < 6; ++packets) {
				const bool known = w.sentRound < fight.rounds.size();
				const size_t total = known ? fight.rounds[w.sentRound].frames.size() : 0;
				const bool roundOver = known && fight.rounds[w.sentRound].over;
				const size_t count = std::min(total > w.sent ? total - w.sent : 0, PACKET_FRAMES);
				const bool last = w.sent + count == total, fightOver = fight.over && w.sentRound + 1 >= fight.rounds.size() && last;
				if (!count && !(roundOver && last && !w.toldOver) && !(fightOver && !w.toldOver)) break;
				Bytes frames;
				size_t taken = count;
				if (count) {
					Tekken6Watch::EncodeFrames(fight.rounds[w.sentRound].frames, w.sent, count, &frames);
					while (frames.size() > PACKET_BYTES && taken > 1) {
						taken = std::max<size_t>(1, taken / 2); frames.clear();
						Tekken6Watch::EncodeFrames(fight.rounds[w.sentRound].frames, w.sent, taken, &frames);
					}
				}
				const bool end = taken == count;
				out->push_back({ mac, Writer('D', w.lobby, self).Word(fight_).Byte((uint8_t)w.sentRound).Word(w.sent).Byte((uint8_t)taken)
					.Byte((uint8_t)((end && roundOver && last ? 1 : 0) | (end && fightOver ? 2 : 0))).Byte((uint8_t)fight.winner).Raw(frames.data(), frames.size()).bytes });
				w.sent += (uint32_t)taken;
				if (end && fightOver) { w.toldOver = true; break; }
				if (end && roundOver && last) { ++w.sentRound; w.sent = 0; }
			}
		}
	}
private:
	struct Watcher {
		uint32_t lobby = 0, round = 0, have = 0, sentRound = 0, sent = 0;
		bool start = false, toldOver = false;
		double heard = 0.0, moved = 0.0, nextStart = 0.0;
	};
	uint32_t fight_ = 0;
	std::map<MAC, Watcher> watchers_;
	double nextPush_ = 0.0;
};

// At a spectator.
class FightReceiver {
public:
	void Reset(uint32_t fight, uint32_t lobby, const MAC &fighter1, const MAC &fighter2, double now) {
		fight_ = fight; lobby_ = lobby; from_[0] = fighter1; from_[1] = fighter2; at_ = 0; moved_ = now; next_ = 0.0;
	}
	uint32_t Fight() const { return fight_; }
	double Silent(double now) const { return now - moved_; }
	void Receive(const MAC &mac, const Header &h, Reader *r, Tekken6Watch::Fight *fight, double now) {
		if (h.lobby != lobby_ || r->Word() != fight_ || !fight_ || (mac != from_[0] && mac != from_[1])) return;
		if (h.type == 'F') {
			Tekken6Watch::Start start;
			r->Raw(start.room.data(), start.room.size()); r->Raw(start.block.data(), start.block.size()); r->Raw(start.own.data(), start.own.size());
			if (!r->Done() || fight->started) return;
			fight->start = start; fight->started = true;
			moved_ = now; next_ = 0.0;
			return;
		}
		if (h.type != 'D' || !fight->started) return;
		const uint32_t round = r->Byte(), from = r->Word(), count = r->Byte(), flags = r->Byte(), winner = r->Byte();
		if (!r->ok || winner > 2 || fight->over) return;
		if (fight->rounds.empty() || fight->rounds.back().over) {
			if (fight->rounds.size() != round || round >= Tekken6Watch::MAX_ROUNDS) return;
			fight->rounds.emplace_back();
		}
		auto &frames = fight->rounds.back().frames;
		const size_t have = frames.size();
		if (round + 1 != fight->rounds.size() || from > have || from + count < have) return;  // not the next piece
		if (from == have) {
			if (!Tekken6Watch::DecodeFrames(r->Rest(), r->Left(), count, &fight->rounds.back())) return;
		} else {  // the start of it is here already, from the other fighter
			Tekken6Watch::Round piece;
			if (from) piece.frames.push_back(frames[from - 1]);
			const size_t before = piece.frames.size();
			if (!Tekken6Watch::DecodeFrames(r->Rest(), r->Left(), count, &piece)) return;
			frames.insert(frames.end(), piece.frames.begin() + before + (have - from), piece.frames.end());
		}
		if (flags & 1) fight->rounds.back().over = true;
		if (flags & 2) { fight->over = true; fight->winner = winner; }
		moved_ = now;
	}
	void Step(const Tekken6Watch::Fight &fight, uint32_t self, double now, std::vector<Packet> *out) {
		if (!fight_ || now < next_) return;
		next_ = now + WANT_SECONDS;
		if (now - moved_ > OTHER_SECONDS && now - switched_ > 2.0) { at_ ^= 1; switched_ = now; }
		const bool next = !fight.rounds.empty() && fight.rounds.back().over;
		const uint32_t round = fight.rounds.empty() ? 0 : (uint32_t)fight.rounds.size() - !next;
		const uint32_t have = fight.rounds.empty() || next ? 0 : (uint32_t)fight.rounds.back().frames.size();
		out->push_back({ from_[at_], Writer('W', lobby_, self).Word(fight_).Byte(fight.started).Byte((uint8_t)std::min<uint32_t>(round, Tekken6Watch::MAX_ROUNDS - 1)).Word(have).bytes });
	}
private:
	uint32_t fight_ = 0, lobby_ = 0;
	MAC from_[2]{};
	int at_ = 0;
	double moved_ = 0.0, next_ = 0.0, switched_ = 0.0;
};

// --- The game's side. Emu thread. -----------------------------------------------------------

bool Active();
void Poll(Tekken6QuickMatch::Mail *mail);  // every flip outside a rollback fight
void Flip();                               // every flip, also in one
void Shutdown();

}  // namespace Tekken6Lobby
