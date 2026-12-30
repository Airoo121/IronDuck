#pragma once

// v1.0.8 Tekken 6 Quick Match: finds an opponent, like Tekken 8's.
//
// The player chooses QUICK MATCH in the game's Network menu. This app then opens a
// second connection to the same Ad Hoc server (as the GLOBAL chat bridge does) in the
// group T6QUICK1, where everybody who is searching says hello. Messages are the server's
// own chat lines, so every Ad Hoc server works and nothing has to be installed on it.
// Two players with the same game, the same match features and a good ping are paired,
// both see the opponent and accept, and only then the game code in
// Tools/tekken6_mods/quick_match opens the Battle Lobby in a room of their own and
// sends and accepts the invite.
//
// Before the search the player chooses a side and a character. The side works as in
// Tekken 7: everybody gets the side they chose, on their own screen, even when both chose
// the same one. The game still needs one player 1 and one player 2 (that decides the
// invite, the order of the fighters in the fight and who picks after the match). The
// player who asks settles that once and sends it with the offer, so both games always
// agree. A player whose own side is the other one sees the fight from the other side of
// the ring, with the health bars changed over. The fight itself is the same on both.

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Tekken6QuickMatch {

using MAC = std::array<uint8_t, 6>;

constexpr const char *QUEUE_GROUP = "T6QUICK1";
constexpr size_t MAX_LINE = 60;             // the server's chat text has room for 63
constexpr double HELLO_SECONDS = 2.0;
constexpr double LOST_SECONDS = 7.0;        // a player who said nothing for this long is gone
constexpr int MIN_PING_SAMPLES = 3;
// The ping goes through the server, twice there and back: from a far server even two players in
// one room have 500 ms and more. So a good ping comes first, but after a while everybody does;
// both see the ping before they accept.
constexpr double GOOD_PING_MS = 100.0;      // first part of the search
constexpr double WIDE_PING_MS = 180.0;      // after WIDER_AFTER_SECONDS
constexpr double WIDER_AFTER_SECONDS = 8.0;
constexpr double ANY_PING_MS = 2000.0;      // after ANY_AFTER_SECONDS
constexpr double ANY_AFTER_SECONDS = 16.0;
constexpr double PING_LOST_SECONDS = 3.0;   // no answer to a ping: it is lost, send another
constexpr double OFFER_SECONDS = 3.0;
constexpr double IGNORE_BUTTONS_SECONDS = 1.0;  // accept is also a kick button
constexpr double ACCEPT_SECONDS = 11.0;     // 10 s to answer, after the second above
constexpr double ANSWER_GRACE_SECONDS = 3.0;
constexpr double DECLINED_SECONDS = 120.0;  // the same two do not meet again this soon
constexpr double BUSY_SECONDS = 1.0;        // the other one could not say yes yet: ask again after this

enum class State {
	SEARCHING,
	OFFERING,   // asked one player, waiting for the answer
	FOUND,      // both know each other, waiting for this player to accept
	ACCEPTED,   // this player accepted, waiting for the opponent
	READY,      // both accepted: enter the room
	STOPPED,    // no answer from this player: the search is over
};

// What a player chose before the search. It cannot change while searching.
struct Choice {
	static constexpr uint8_t MAX_CHARACTERS = 0x2A;
	uint8_t side = 0;       // 0 player 1 side (left), 1 player 2 side (right), on the own screen
	uint8_t character = 0;  // the game's number
	uint8_t costume = 0;    // 0 the P1 model, 1 the P2 model
	bool Valid() const { return side < 2 && character < MAX_CHARACTERS && costume < 2; }
};

struct Match {
	uint32_t id = 0;
	std::string name;
	MAC mac{};
	std::string room;      // 8 characters
	bool asker = false;    // this player's app settled the assignment
	double pingMs = 0.0;
	Choice opponent;       // what the opponent chose
	bool askerIsP1 = true; // the same on both devices
	// The game makes the player who sends the invite player 1.
	bool IsP1() const { return asker == askerIsP1; }
	// This screen shows the fight from the other side.
	bool Turned(const Choice &own) const { return IsP1() != (own.side == 0); }
	bool OpponentTurned() const { return IsP1() == (opponent.side == 0); }
	// Whose left and right are the other way round: bit 0 player 1, bit 1 player 2. The same on both devices.
	uint8_t TurnedFighters(const Choice &own) const {
		return (uint8_t)((IsP1() ? Turned(own) : OpponentTurned()) | (IsP1() ? OpponentTurned() : Turned(own)) << 1);
	}
};

class Matcher {
public:
	// `game`: players only meet others with the same code. `seed` makes the room names.
	Matcher(uint32_t id, const MAC &mac, uint32_t game, uint32_t seed, double now, const Choice &choice = {})
		: id_(id), mac_(mac), game_(game), random_(seed | 1), choice_(choice), started_(now) {}

	const Choice &GetChoice() const { return choice_; }
	State GetState() const { return state_; }
	const Match &GetMatch() const { return match_; }
	double SearchSeconds(double now) const { return now - started_; }
	double PingLimit(double now) const {
		return SearchSeconds(now) < WIDER_AFTER_SECONDS ? GOOD_PING_MS : SearchSeconds(now) < ANY_AFTER_SECONDS ? WIDE_PING_MS : ANY_PING_MS;
	}
	// Others who are here with the same game (searching or just being paired).
	int PlayersWaiting() const {
		return (int)std::count_if(peers_.begin(), peers_.end(), [&](const auto &p) { return p.second.game == game_; });
	}
	int OtherGamePlayers() const { return (int)peers_.size() - PlayersWaiting(); }
	double SecondsToAnswer(double now) const { return std::max(0.0, foundAt_ + ACCEPT_SECONDS - now); }
	bool ButtonsReady(double now) const { return now - foundAt_ >= IGNORE_BUTTONS_SECONDS; }
	bool OpponentLeft() const { return opponentLeft_; }  // since the last opponent was found

	void Accept(double now) {
		if (state_ != State::FOUND) return;
		state_ = peerAccepted_ ? State::READY : State::ACCEPTED;
		SendAbout('Y', now);
	}
	void Decline(double now) {
		if (state_ != State::FOUND && state_ != State::ACCEPTED) return;
		SendAbout('N', now);
		Block(match_.id, now + DECLINED_SECONDS);
		opponentLeft_ = false;
		Search();
	}
	// Leaving the search for good.
	void Bye() { Send("B" + Hex(id_)); }
	// Not this player before `until`.
	void Block(uint32_t id, double until) { double &t = blocked_[id]; t = std::max(t, until); }

	void Receive(std::string_view name, std::string_view line, double now) {
		if (line.size() < 14 || line.substr(0, 5) != "T6QM2") return;
		const char type = line[5];
		uint32_t from = 0, to = 0;
		if (!ParseHex(line.substr(6), &from) || from == id_) return;
		const std::string_view rest = line.substr(14);
		if (type == 'H') {
			uint32_t game = 0;
			MAC mac{};
			uint32_t wish = 0;
			if (rest.size() != 25 || !ParseMac(rest, &mac) || !ParseHex(rest.substr(12), &game) || (rest[20] != '0' && rest[20] != '1') ||
				!ParseHex(rest.substr(21), &wish, 4)) return;
			Choice choice;
			choice.side = (uint8_t)(wish >> 12);
			choice.character = (uint8_t)(wish >> 4);
			choice.costume = (uint8_t)(wish & 15);
			if (!choice.Valid()) return;
			const bool isNew = !peers_.count(from);
			if (isNew && peers_.size() >= MAX_PEERS) return;
			Peer &p = peers_[from];
			p.name.assign(name.substr(0, 32));
			p.mac = mac;
			p.game = game;
			p.searching = rest[20] == '0';
			p.choice = choice;
			p.heard = now;
			if (isNew) nextHello_ = std::min(nextHello_, now + 0.2);  // so they see us soon, too
			return;
		}
		if (type == 'B') {
			peers_.erase(from);
			// After both accepted, everybody leaves the search: that is no refusal.
			if (match_.id == from && (state_ == State::FOUND || state_ == State::ACCEPTED || state_ == State::OFFERING)) LoseOpponent();
			return;
		}
		// An offer and its answer say behind the room who is player 1: 1 the one who asks.
		const bool withOrder = type == 'O' || type == 'T';
		uint32_t askerIsP1 = 0;
		if (rest.size() != (withOrder ? 17u : 16u) || !ParseHex(rest, &to) || to != id_) return;
		if (withOrder && (!ParseHex(rest.substr(16), &askerIsP1, 1) || askerIsP1 > 1)) return;
		const std::string room(rest.substr(8, 8));
		const auto found = peers_.find(from);
		if (found == peers_.end()) {
			if (type == 'O') SendTo('N', from, room);
			return;
		}
		Peer &p = found->second;
		const bool aboutMatch = match_.id == from && match_.room == room;
		switch (type) {
		case 'P':
			SendTo('Q', from, room);
			break;
		case 'Q': {
			uint32_t nonce = 0;
			if (!ParseHex(room, &nonce) || nonce != p.pingNonce || p.pingSent < 0.0) break;
			p.samples.push_back((now - p.pingSent) * 1000.0);
			if (p.samples.size() > 7) p.samples.erase(p.samples.begin());
			p.pingSent = -1.0;
			break;
		}
		case 'O':
			if (state_ == State::SEARCHING && ValidRoom(room) && Suitable(from, p, now)) {
				Meet(from, p, room, false, askerIsP1 != 0, now);
				SendOrder('T');
			} else {
				SendTo('N', from, room);
			}
			break;
		case 'T':
			// Only the very order that was offered counts.
			if (aboutMatch && state_ == State::OFFERING && (askerIsP1 != 0) == match_.askerIsP1) Meet(from, p, room, true, match_.askerIsP1, now);
			break;
		case 'Y':
			if (!aboutMatch) break;
			if (state_ == State::FOUND) peerAccepted_ = true;
			else if (state_ == State::ACCEPTED) state_ = State::READY;
			break;
		case 'N':
			if (!aboutMatch) break;
			if (state_ == State::OFFERING) {
				Block(from, now + BUSY_SECONDS);
				Search();
			} else if (state_ == State::FOUND || state_ == State::ACCEPTED) {
				Block(from, now + DECLINED_SECONDS);
				LoseOpponent();
			}
			break;
		default:
			break;
		}
	}

	// Call often. What to send is taken with TakeLines().
	void Step(double now) {
		for (auto it = peers_.begin(); it != peers_.end();) {
			if (now - it->second.heard <= LOST_SECONDS) { ++it; continue; }
			const uint32_t gone = it->first;
			it = peers_.erase(it);
			if (match_.id == gone && state_ != State::READY && state_ != State::STOPPED) LoseOpponent();
		}
		for (auto it = blocked_.begin(); it != blocked_.end();)
			it = now >= it->second ? blocked_.erase(it) : std::next(it);
		if (state_ == State::STOPPED) return;

		if (state_ == State::SEARCHING) {
			for (auto &[id, p] : peers_) {
				if (p.game != game_ || now < p.nextPing) continue;
				// One at a time: the answer to an older one would not count, and with a ping
				// above 0.3 s every answer would be to an older one.
				if (p.pingSent >= 0.0 && now - p.pingSent < PING_LOST_SECONDS) continue;
				p.pingNonce = Random();
				p.pingSent = now;
				p.nextPing = now + (p.samples.size() < 5 ? 0.3 : 3.0);
				SendTo('P', id, Hex(p.pingNonce));
			}
			// Of any two players only the one with the lower id asks.
			const Peer *best = nullptr;
			uint32_t bestId = 0;
			for (const auto &[id, p] : peers_) {
				if (id > id_ && p.searching && Suitable(id, p, now) && (!best || Ping(p) < Ping(*best))) { best = &p; bestId = id; }
			}
			if (best) {
				match_ = { bestId, best->name, best->mac, NewRoom(), true, Ping(*best), best->choice, PlayerOneIsAsker(best->choice) };
				state_ = State::OFFERING;
				foundAt_ = now;
				SendOrder('O');
			}
		} else if (state_ == State::OFFERING && now - foundAt_ > OFFER_SECONDS) {
			SendAbout('N', now);
			Block(match_.id, now + BUSY_SECONDS);
			Search();
		} else if (state_ == State::FOUND && now - foundAt_ > ACCEPT_SECONDS) {  // nobody at this device
			SendAbout('N', now);
			Bye();
			state_ = State::STOPPED;
			return;
		} else if (state_ == State::ACCEPTED && now - foundAt_ > ACCEPT_SECONDS + ANSWER_GRACE_SECONDS) {
			SendAbout('N', now);
			Block(match_.id, now + DECLINED_SECONDS);
			LoseOpponent();
		}
		// The yes again and again: the opponent must not miss it.
		if ((state_ == State::ACCEPTED || state_ == State::READY) && now - lastYes_ > 0.5) SendAbout('Y', now);

		const bool searching = state_ == State::SEARCHING;
		if (now >= nextHello_ || searching != helloSearching_) {
			char text[56];
			snprintf(text, sizeof(text), "H%08X%02X%02X%02X%02X%02X%02X%08X%c%X%02X%X", id_, mac_[0], mac_[1], mac_[2], mac_[3], mac_[4], mac_[5],
				game_, searching ? '0' : '1', choice_.side & 15, choice_.character, choice_.costume & 15);
			Send(text);
			helloSearching_ = searching;
			nextHello_ = now + HELLO_SECONDS;
		}
	}

	std::vector<std::string> TakeLines() { return std::exchange(out_, {}); }

private:
	static constexpr size_t MAX_PEERS = 256;
	struct Peer {
		std::string name;
		MAC mac{};
		uint32_t game = 0, pingNonce = 0;
		Choice choice;
		bool searching = false;
		double heard = 0.0, pingSent = -1.0, nextPing = 0.0;
		std::vector<double> samples;
	};

	static double Ping(const Peer &p) {
		std::vector<double> s = p.samples;
		std::sort(s.begin(), s.end());
		return s.empty() ? 1e9 : s[s.size() / 2];
	}
	bool Suitable(uint32_t id, const Peer &p, double now) const {
		return p.game == game_ && p.samples.size() >= (size_t)MIN_PING_SAMPLES && Ping(p) <= PingLimit(now) && !blocked_.count(id);
	}
	// Different sides: nobody's view has to be turned. The same side twice: a draw.
	bool PlayerOneIsAsker(const Choice &other) { return choice_.side != other.side ? choice_.side == 0 : (Random() >> 9 & 1) != 0; }
	void Meet(uint32_t id, const Peer &p, const std::string &room, bool asker, bool askerIsP1, double now) {
		match_ = { id, p.name, p.mac, room, asker, Ping(p), p.choice, askerIsP1 };
		peerAccepted_ = opponentLeft_ = false;
		foundAt_ = now;
		state_ = State::FOUND;
	}
	void Search() { state_ = State::SEARCHING; match_ = {}; peerAccepted_ = false; }
	void LoseOpponent() {
		opponentLeft_ = state_ != State::OFFERING;  // an offer was never on the screen
		Search();
	}

	uint32_t Random() {  // xorshift: only has to differ between players and matches
		random_ ^= random_ << 13; random_ ^= random_ >> 17; random_ ^= random_ << 5;
		return random_;
	}
	std::string NewRoom() {
		static const char chars[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
		std::string room = "Q";
		while (room.size() < 8) room += chars[(Random() >> 7) & 31];
		return room;
	}
	static bool ValidRoom(const std::string &room) {
		return room.size() == 8 && room[0] == 'Q' && std::all_of(room.begin(), room.end(), [](char c) {
			return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); });
	}
	static std::string Hex(uint32_t v) { char t[12]; snprintf(t, sizeof(t), "%08X", v); return t; }
	static bool ParseHex(std::string_view s, uint32_t *out, size_t digits = 8) {
		if (s.size() < digits) return false;
		uint32_t v = 0;
		for (size_t i = 0; i < digits; ++i) {
			const char c = s[i];
			if (c >= '0' && c <= '9') v = v << 4 | (uint32_t)(c - '0');
			else if (c >= 'A' && c <= 'F') v = v << 4 | (uint32_t)(c - 'A' + 10);
			else return false;
		}
		*out = v;
		return true;
	}
	static bool ParseMac(std::string_view s, MAC *mac) {
		for (size_t i = 0; i < mac->size(); ++i) {
			uint32_t v = 0;
			if (s.size() < i * 2 + 2 || !ParseHex(s.substr(i * 2), &v, 2)) return false;
			(*mac)[i] = (uint8_t)v;
		}
		return true;
	}
	void Send(const std::string &body) { out_.push_back("T6QM2" + body); }
	void SendTo(char type, uint32_t to, const std::string &eight) { Send(type + Hex(id_) + Hex(to) + eight); }
	void SendOrder(char type) { SendTo(type, match_.id, match_.room + (match_.askerIsP1 ? '1' : '0')); }
	void SendAbout(char type, double now) {
		if (type == 'Y') lastYes_ = now;
		SendTo(type, match_.id, match_.room);
	}

	uint32_t id_;
	MAC mac_;
	uint32_t game_, random_;
	Choice choice_;
	double started_, nextHello_ = 0.0, foundAt_ = 0.0, lastYes_ = 0.0;
	State state_ = State::SEARCHING;
	bool helloSearching_ = true, peerAccepted_ = false, opponentLeft_ = false;
	Match match_;
	std::map<uint32_t, Peer> peers_;
	std::map<uint32_t, double> blocked_;
	std::vector<std::string> out_;
};

// The block of memory shared with the game code (quick_match.h has the same layout).
enum Keys : uint32_t { KEY_OK = 1, KEY_BACK = 2, KEY_UP = 4, KEY_DOWN = 8, KEY_LEFT = 16, KEY_RIGHT = 32, KEY_SQUARE = 64, KEY_TRIANGLE = 128, KEY_START = 256 };
enum Page : uint32_t { PAGE_SIDE, PAGE_CHARACTER, PAGE_SEARCH };
struct Mail {
	uint32_t magic, version;
	uint32_t search;      // game -> app: start the search with `choice`
	uint32_t keys;        // game -> app: Keys pressed on the search screen
	uint32_t left;        // game -> app: the search screen was left
	uint32_t back;        // app -> game: 1 back to the character screen, 2 to the Network menu
	uint32_t resume;      // app -> game: search again after coming back to the menu
	uint32_t role;        // app -> game: Role
	uint32_t enter;       // app -> game: open the Battle Lobby in `group`
	uint8_t peer[8];      // app -> game: the opponent's MAC
	uint8_t group[8];     // app -> game: the room
	uint8_t choice[4];    // game -> app: side, character, costume
	uint8_t turned;       // app -> game: this screen shows the fight from the other side
	uint8_t turnedFighters;  // app -> game: Match::TurnedFighters
	uint8_t fighters[2];  // app -> game: of player 1 and 2: the character, and 0x80 for the P2 outfit
	uint32_t frames, invited, started;  // game -> app: counters
	uint32_t allowed;     // app -> game: Keys that do something now
	int32_t number;       // app -> game: top right of the screen, -1 none
	char title[24];
	uint32_t list;        // game -> app: room for the texts in the window (Screen), 0 there is no window
	uint16_t width, height, unusedSizes[2];  // app -> game: of the window
	uint32_t page;        // game -> app: Page
	char ok[12], cancel[12];
	char help[88];
	// The player lobby (Core/Tekken6Lobby.h)
	uint32_t lobby;       // game -> app: 1 PLAYER LOBBY was chosen, 0 QUICK MATCH
	uint32_t choose;      // app -> game: 1 ask for side and character
	char extra[12], extra2[12];  // what square (or START) and triangle do
	// A question in the game's YES / NO box, on NO at first; in a fight, too.
	uint32_t ask;         // app -> game: 1 show `question`, 2 take it away; 0 again when it is answered or gone
	uint32_t answer;      // game -> app: 1 yes, 2 no
	char question[96];
	char player[16];      // game -> app: the player's own name in the game
	char mapName[28];     // app -> game: on the map select
	uint32_t spectators;  // app -> game: how many watch this fight
	char hud[48];         // app -> game: a spectator's text in the fight
	char fighterNames[2][16];  // app -> game: for a spectator
	uint32_t watchReady;  // app -> game: the start of the fight to watch is here
	uint32_t watchStop;   // app -> game: the fight to watch is over
	uint32_t watchNext;   // app -> game: then wait in the room for the next one
	uint32_t checkRound;
	struct Check { uint32_t key, sum; };
	struct Fighters { uint8_t block[0xF8], own[0xF8]; };
	union {  // a spectator's game has read the second one before the fight fills the first one
		Check checks[64];  // game -> app: a sum of the fight's state for each frame
		Fighters watch;    // app -> game
	};
	uint8_t watchRoom[0x12C];
	uint32_t hurry;       // app -> game: on the pages for side and character: 1 take what is chosen now, 2 leave them
	uint32_t map;         // app -> game: of the first battle in the room; not a map: a random one
	uint32_t maps[2];     // game -> app: bit n: there is a map n, and it can be loaded online
	uint32_t battles;     // game -> app: how many have begun in this room
	uint32_t series;      // app -> game: 1 the players of a lobby choose what comes after this battle, 0 back to the lobby
	uint32_t box;         // app -> game: the game's own map select with `mapName`: 1 to look at, 2 to choose
	uint32_t other;       // app -> game: there the opponent's character, 0xFF not known yet
	uint8_t rounds, time, unused[2];  // app -> game: to win a battle, 1 to 5; TIMES[time] seconds
	uint32_t after;       // game -> app: 0x100 when they have: this player's choice, and the opponent's << 4; 3 is the lobby
	struct Box { uint16_t x, y, width, height; } boxes[3];  // app -> game: more boxes beside the window, on the screen; width 0: none
};
static_assert(sizeof(Mail) == 1388, "the game code has the same layout");
constexpr uint32_t MAIL_MAGIC = 0x4D513654;  // "T6QM"
constexpr uint32_t MAIL_VERSION = 10;
enum Role : uint32_t { ROLE_OFF = 0, ROLE_INVITER = 1, ROLE_GUEST = 2, ROLE_PLAYED = 3, ROLE_WATCH = 4 };
// The usual place, and the one in system memory that already modded ISOs get.
constexpr uint32_t MAIL_ADDRESSES[] = { 0x08C69000, 0x08269000 };

// Emu thread, every flip outside a rollback fight. Does nothing until Quick Match is used.
void Poll();
void Shutdown();  // the game was closed

// --- Shared with the player lobby. Emu thread. ------------------------------------------

Mail *FindMail();
// Players with the same number have the same game and the same match features.
uint32_t GameCode();
uint32_t PlayerID();  // of this app, another one after every start
std::string CharacterName(uint8_t character);
const char *MapName(uint8_t map);  // as the game writes them; nullptr: not known
const char *SideName(uint8_t side);
// Width in pixels on the PSP's screen (480 x 272), in the font of the lists.
int TextWidth(std::string_view text);
// At most `room` pixels: what does not fit ends in "..".
std::string FitText(std::string_view text, int room);
constexpr uint32_t WHITE = 0xFFFFFFFF, BLUE = 0xFF00CCFF, GREEN = 0xFF00FF80, GOLD = 0xFFFFCC00, GREY = 0xFF808080;
enum Align { LEFT_OF, CENTER, RIGHT_OF };  // as the game has them: x is the left end, the middle, the right end
// One picture of a page with a window: its title, texts, the help line and the buttons. Rows are lines
// of a name on the left and a value on the right, in a window for five of them unless Size says more.
struct Screen {
	Screen(Mail *m, std::string_view title, std::string_view help);
	~Screen();
	Screen &Row(std::string_view name, std::string_view value);
	void Picked(int n) { picked_ = n; }  // the row the player is on
	void Size(int width, int height) { mail->width = (uint16_t)width; mail->height = (uint16_t)height; }
	void Box(int n, int x, int y, int width, int height) { mail->boxes[n] = { (uint16_t)x, (uint16_t)y, (uint16_t)width, (uint16_t)height }; }  // one more beside the window
	void Text(int x, int y, uint32_t color, Align align, std::string_view text, int size = 100, int font = 1);
	void Hole(int left, int top, int right, int bottom) { hole_[0] = left; hole_[1] = top; hole_[2] = right; hole_[3] = bottom; }  // no texts there: something lies over them
	void Keys(uint32_t allowed, std::string_view ok, std::string_view cancel, std::string_view extra = "", std::string_view extra2 = "");
	static constexpr int FIRST_ROW = 49, ROW = 16;  // pixels
	Mail *mail;
private:
	std::vector<std::pair<std::string, std::string>> rows_;
	std::vector<uint8_t> list_;
	int picked_ = -1;
	int hole_[4]{};
};
// The page for the side, which the game shows by itself.
void ShowSides(Mail *mail);
constexpr uint8_t TIMES[] = { 30, 40, 60, 80, 99 };  // what the game has
void ShowOpponent(Mail *mail, const Match &match, const Choice &own, const char *title, const char *help, uint32_t allowed, int seconds);
// Sends the game into the private room of `match`, as after ACCEPT.
void EnterRoom(Mail *mail, const Match &match, const Choice &own);
// Any thread, takes up to 5 s: a connection of its own to the server; ConnectServer: logged in with `mac`. -1 none.
int OpenSocket(const std::string &server, uint16_t port, const std::atomic<bool> &quit);
int ConnectServer(const std::string &server, const std::string &nick, const MAC &mac, const std::atomic<bool> &quit);
bool JoinGroup(int sock, const char *group);
// Only what the game's text drawing takes as text; a new line stays one.
std::string Plain(std::string_view text);

}  // namespace Tekken6QuickMatch
