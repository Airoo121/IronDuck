#include "Core/RollbackLogs.h"
#include "Core/Tekken6Lobby.h"

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <thread>

#include "Common/File/FileUtil.h"
#include "Common/Log.h"
#include "Common/Net/Resolve.h"
#include "Common/Net/SocketCompat.h"
#include "Common/StringUtils.h"
#include "Common/Thread/ThreadUtil.h"
#include "Common/TimeUtil.h"
#include "Core/Config.h"
#include "Core/HLE/proAdhoc.h"
#include "Core/HLE/sceCtrl.h"
#include "Core/HLE/sceNetAdhoc.h"
#include "Core/MemMap.h"
#include "Core/MIPS/JitCommon/JitCommon.h"
#include "Core/RollbackWriteTracker.h"
#include "Core/System.h"

namespace Tekken6Lobby {

using namespace Tekken6QuickMatch;

namespace {

constexpr double RETRY_SECONDS = 2.0, SCAN_SECONDS = 1.5;
constexpr double NO_LIST_SECONDS = 6.0;    // the server answers every question for its rooms, else the connection is dead
constexpr double ENTER_SECONDS = 40.0;     // from ACCEPT to the battle settings
constexpr size_t FRAMES_FIRST = 1;         // a spectator's game loads the fight when it has begun: what comes while it loads is the reserve
constexpr double START_SECONDS = 60.0;     // a spectator waits this long for the fighters: with a far server they need 20 s and more
constexpr double LATE_SECONDS = 12.0;      // who starts to watch later than this is long behind: nobody waits for them
constexpr double SPECTATE_SECONDS = 10.0;  // to answer "do you want to spectate?"
constexpr double NOTICE_SECONDS = 7.0;
constexpr double BUTTONS_SECONDS = 0.7;    // a new question does not take a button that was for something else
constexpr double SHOW_SECONDS = 0.8, MOVE_SECONDS = 1.3;  // back in the lobby: the old order for a moment, then the names move
constexpr const char *ICON_X = "\xEE\x80\xA5", *ICON_O = "\xEE\x80\xA4";  // the buttons, letters of the game's font
constexpr int CODE_TRIES = 3;
constexpr double FROZEN_SECONDS = 5.0;     // a game that stands still for this long says nothing any more: for the others it is gone
constexpr double CODE_LOCK_SECONDS = 5.0;  // after that many wrong passcodes
constexpr double NOTHING_SECONDS = 30.0;   // a spectator who hears nothing for this long goes back

// The adhoc server takes a MAC once, and the game's own is needed for the game. The list of rooms
// shows this one, and whoever sees it can work out the real one.
MAC Other(MAC mac) { mac[0] ^= 0x04; return mac; }

// What the lobby's two connections did, for Report a Problem: tekken6-lobby.txt, without names or addresses.
class Story {
public:
	void Add(const std::string &what) {
		std::lock_guard<std::mutex> guard(lock_);
		if (!lines_.empty() && lines_.back().second == what) return;
		char when[16];
		const time_t now = time(nullptr);
		strftime(when, sizeof(when), "%H:%M:%S ", localtime(&now));
		lines_.push_back({ when, what });
		if (lines_.size() > 300) lines_.erase(lines_.begin(), lines_.begin() + 100);
		news_ = true;
	}
	void Write() {  // on the finder's thread: files can be slow on a phone
		std::string text;
		{
			std::lock_guard<std::mutex> guard(lock_);
			if (!news_ || time_now_d() - written_ < 2.0) return;
			news_ = false;
			written_ = time_now_d();
			for (const auto &line : lines_) text += line.first + line.second + "\n";
		}
		// On Android a folder that the player picked is reached through Java, and the app is ended when this
		// thread is not known there. Only for the write, so that its Java references do not pile up.
		AndroidJNIThreadContext jni;
		File::WriteStringToFile(true, text, RollbackLogs::LobbyDir() / "tekken6-lobby.txt");
	}
private:
	std::mutex lock_;
	std::vector<std::pair<std::string, std::string>> lines_;
	double written_ = 0.0;
	bool news_ = false;
} story;

// A session at the server's packet relay, as its protocol has it: after a greeting with our MAC and
// port every packet goes with the MAC and port of the other end. The game's network (and the
// rollback) uses a library with one table for all sessions, which it empties whenever the game starts
// its network. Ours must live on through that and must never be in its way, so it is separate.
class RelaySession {
public:
	~RelaySession() { Close(); }
	bool Open(const std::string &server, const MAC &mac, const std::atomic<bool> &quit) {
		Close();
		sock_ = OpenSocket(server, __NetAdhocRelayPort(), quit);
		if (sock_ == -1) return false;
		Bytes hello(24);
		memcpy(hello.data() + 4, mac.data(), 6);
		Put16(hello.data() + 12, RELAY_PORT_NUMBER);
		tx_ = hello;
		mac_ = mac;
		heardAt_ = time_now_d();
		helloAt_ = 0.0;
		heard_ = false;
		return Flush();
	}
	// A connection can look open while the relay does not pass anything on (seen once: nobody could see
	// that lobby). So we send ourselves a packet now and then; when nothing at all comes, connect again.
	// A relay that never brings such a packet back is tried again only now and then.
	void Check(double now) {
		if (sock_ == -1) return;
		if (now >= helloAt_) {
			helloAt_ = now + (heard_ ? CHECK_SECONDS : 1.0);
			Send(mac_, CHECK_BYTES);
		}
		if (now - heardAt_ < (heard_ ? SILENT_SECONDS : everHeard_ || triesLeft_ > 0 ? DEAF_SECONDS : SELDOM_SECONDS)) return;
		if (triesLeft_ > 0) --triesLeft_;
		story.Add(heard_ ? "messages: silent, connecting again" : "messages: dead from the start, connecting again");
		WARN_LOG(Log::sceNet, "Tekken 6 lobby: the relay connection is silent for %.0f s, connecting again", now - heardAt_);
		Close();
	}
	bool IsOpen() const { return sock_ != -1; }
	void Close() {
		if (sock_ != -1) { shutdown(sock_, SD_BOTH); closesocket(sock_); }
		sock_ = -1;
		tx_.clear(); rx_.clear();
	}
	void Send(const MAC &to, const Bytes &bytes) {
		if (sock_ == -1 || tx_.size() > MOST_WAITING) return;  // everything here is said again later
		uint8_t head[14]{};
		memcpy(head, to.data(), 6);
		Put16(head + 8, RELAY_PORT_NUMBER);
		for (int i = 0; i < 4; ++i) head[10 + i] = (uint8_t)(bytes.size() >> (8 * i));
		tx_.insert(tx_.end(), head, head + sizeof(head));
		tx_.insert(tx_.end(), bytes.begin(), bytes.end());
	}
	bool Flush() {
		while (sock_ != -1 && !tx_.empty()) {
			const int sent = (int)send(sock_, (const char *)tx_.data(), (int)tx_.size(), MSG_NOSIGNAL);
			if (sent > 0) { tx_.erase(tx_.begin(), tx_.begin() + sent); continue; }
			if (sent < 0 && (socket_errno == EAGAIN || socket_errno == EWOULDBLOCK)) break;
			Close();
		}
		return sock_ != -1;
	}
	// Waits a little for something to come. `f` gets every packet.
	template <class F> void Receive(int waitUs, F f) {
		if (sock_ == -1 || IsSocketReady(sock_, true, false, nullptr, waitUs) <= 0) return;
		uint8_t data[8192];
		const int received = (int)recv(sock_, (char *)data, sizeof(data), MSG_NOSIGNAL);
		if (received == 0 || (received < 0 && socket_errno != EAGAIN && socket_errno != EWOULDBLOCK)) return Close();
		if (received < 0) return;
		rx_.insert(rx_.end(), data, data + received);
		size_t at = 0;
		while (rx_.size() - at >= 14) {
			const uint8_t *p = rx_.data() + at;
			const uint32_t size = (uint32_t)p[10] | (uint32_t)p[11] << 8 | (uint32_t)p[12] << 16 | (uint32_t)p[13] << 24;
			if (size > MOST_BYTES) return Close();
			if (rx_.size() - at < 14 + size) break;
			MAC from;
			memcpy(from.data(), p, from.size());
			heardAt_ = time_now_d();
			heard_ = everHeard_ = true;
			if ((p[8] | p[9] << 8) == RELAY_PORT_NUMBER && size && from != mac_) f(from, p + 14, size);
			at += 14 + size;
		}
		rx_.erase(rx_.begin(), rx_.begin() + at);
	}
private:
	static constexpr size_t MOST_WAITING = 64 * 1024, MOST_BYTES = 10 * 1024;
	static constexpr double CHECK_SECONDS = 5.0, DEAF_SECONDS = 3.0, SILENT_SECONDS = 20.0, SELDOM_SECONDS = 60.0;
	inline static const Bytes CHECK_BYTES{ 'T', '6', 'M', 'E' };
	static void Put16(uint8_t *p, int v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
	int sock_ = -1;
	Bytes tx_, rx_;
	MAC mac_{};
	double heardAt_ = 0.0, helloAt_ = 0.0;
	bool heard_ = false, everHeard_ = false;  // on this connection, on any
	int triesLeft_ = 3;
};

// The packets of the lobby: its own thread and its own session at the relay.
class Link {
public:
	Link(uint32_t id, const MAC &mac, const std::string &name, uint32_t game, uint32_t seed)
		: lobby_(id, mac, name, game, seed), mac_(mac), server_(g_Config.sProAdhocServer) {
		thread_ = std::thread([this] { Run(); });
	}
	~Link() {
		quit_ = true;
		if (thread_.joinable()) thread_.join();
	}
	Link(const Link &) = delete;
	Link &operator=(const Link &) = delete;
	template <class F> void With(F f) { std::lock_guard<std::mutex> guard(lock_); f(lobby_); }
	void Runs() { ranAt_ = time_now_d(); }  // the game shows a picture
	bool Connected() const { return connected_; }
	const std::string &Server() const { return server_; }

	void SendFight(uint32_t fight) { std::lock_guard<std::mutex> guard(lock_); sender_.Reset(fight); }
	void WatchFight(uint32_t fight, const MAC &a, const MAC &b) { std::lock_guard<std::mutex> guard(lock_); receiver_.Reset(fight, lobby_.ID(), a, b, time_now_d()); }
	int Watching() const { return watching_; }  // how many watch the fight that is running
	double Silent() { std::lock_guard<std::mutex> guard(lock_); return receiver_.Silent(time_now_d()); }

private:
	void Run() {
		SetCurrentThreadName("T6Lobby");
		RelaySession session;
		double next = 0.0;
		bool wasFrozen = false;
		while (true) {
			const bool leaving = quit_, frozen = !leaving && time_now_d() - ranAt_ > FROZEN_SECONDS;
			if (frozen != wasFrozen) story.Add(frozen ? "game: stands still, silent for the others" : "game: runs again");
			wasFrozen = frozen;
			if (!session.IsOpen() && !leaving && time_now_d() >= next) {
				session.Open(server_, mac_, quit_);
				next = time_now_d() + RETRY_SECONDS;
			}
			if (connected_ != session.IsOpen()) story.Add(session.IsOpen() ? "messages: connected" : "messages: not connected");
			connected_ = session.IsOpen();
			if (!session.IsOpen()) sleep_ms(8, "t6-lobby");
			std::vector<std::pair<MAC, Bytes>> in;
			session.Receive(8000, [&](const MAC &from, const uint8_t *data, size_t size) { in.push_back({ from, Bytes(data, data + size) }); });
			std::vector<Packet> out;
			// This thread lives on when the game is stuck or paused. Then nobody may wait for this player. When
			// the game runs again it is as after a lost connection: the lobby takes the player back.
			if (!frozen) {
				std::lock_guard<std::mutex> guard(lock_);
				const double now = time_now_d();
				for (const auto &[from, bytes] : in) Take(from, bytes, now);
				if (leaving) lobby_.Leave(now);
				if (Tekken6Watch::Recording()) lobby_.SetScore((uint8_t)Tekken6Watch::RoundsWon(lobby_.Get().player1 == lobby_.Self() ? 0 : 1));
				lobby_.Step(now);
				watching_ = lobby_.GetStatus() == Lobby::Status::INSIDE ? lobby_.Get().Watching() : 0;
				out = lobby_.TakePackets();
				if (sender_.Watchers()) Tekken6Watch::WithRecorded([&](Tekken6Watch::Fight &f) { sender_.Step(f, lobby_.Self(), now, &out); });
				if (receiver_.Fight()) Tekken6Watch::WithWatched([&](Tekken6Watch::Fight &f) { receiver_.Step(f, lobby_.Self(), now, &out); });
			}
			for (const auto &p : out) session.Send(p.to, p.bytes);
			if (!leaving) session.Check(time_now_d());
			session.Flush();
			if (leaving) return;
		}
	}
	void Take(const MAC &from, const Bytes &bytes, double now) {
		if (lobby_.Receive(from, bytes.data(), bytes.size(), now)) return;
		Reader r(bytes.data(), bytes.size());
		Header h;
		ReadHeader(&r, &h);
		if (h.type == 'W') { if (h.lobby == lobby_.ID() && lobby_.Get().Find(h.from)) sender_.Want(from, h, &r, now); }
		else Tekken6Watch::WithWatched([&](Tekken6Watch::Fight &f) { receiver_.Receive(from, h, &r, &f, now); });
	}

	std::mutex lock_;
	Lobby lobby_;            // these three guarded by lock_
	FightSender sender_;
	FightReceiver receiver_;
	const MAC mac_;
	const std::string server_;
	std::atomic<bool> quit_{false}, connected_{false};
	std::atomic<int> watching_{0};
	std::atomic<double> ranAt_{time_now_d()};
	std::thread thread_;
};

// The connection to the Ad Hoc server while the game has none: finds lobbies, or shows ours.
class Finder {
public:
	Finder(Link *link, const MAC &mac) : link_(link), mac_(Other(mac)), server_(g_Config.sProAdhocServer), nick_(g_Config.sNickName) {
		thread_ = std::thread([this] { Run(); });
	}
	~Finder() {
		quit_ = true;
		if (thread_.joinable()) thread_.join();
	}
	Finder(const Finder &) = delete;
	Finder &operator=(const Finder &) = delete;
	void Off() { Set(""); }
	void Search() { Set("?"); }
	void Show(const std::string &room) { Set(room); }
	bool Gone() { std::lock_guard<std::mutex> guard(lock_); return want_.empty() && !connected_; }
	bool Connected() const { return connected_; }
private:
	void Set(const std::string &want) { std::lock_guard<std::mutex> guard(lock_); want_ = want; stop_ = want_ != have_; }
	void Run() {
		SetCurrentThreadName("T6LobbyFinder");
		while (!quit_) {
			std::string want;
			{ std::lock_guard<std::mutex> guard(lock_); want = have_ = want_; stop_ = false; }
			story.Write();
			if (want.empty()) { sleep_ms(20, "t6-finder"); continue; }
			connected_ = true;  // from now on the game has to wait for us
			const int sock = ConnectServer(server_, nick_, mac_, quit_);
			story.Add(std::string(want == "?" ? "list: looking for lobbies" : "list: showing the lobby") + (sock != -1 ? "" : ", no connection to the server"));
			if (sock != -1) {
				if (want == "?" || JoinGroup(sock, want.c_str())) Talk(sock, want == "?");
				story.Add(stop_ || quit_ ? "list: done" : "list: the connection ended");
				shutdown(sock, SD_BOTH);
				closesocket(sock);
			}
			connected_ = false;
			for (double until = time_now_d() + (stop_ ? 0.0 : RETRY_SECONDS); !quit_ && !stop_ && time_now_d() < until;) sleep_ms(20, "t6-finder");
		}
	}
	void Talk(int sock, bool search) {
		uint8_t rx[2048];
		size_t have = 0;
		double ping = time_now_d(), scan = 0.0, answered = ping;
		int waiting = 0, fighting = 0;  // rooms in this answer
		while (!quit_ && !stop_) {
			const double now = time_now_d();
			story.Write();
			if (search && now - answered > NO_LIST_SECONDS) return story.Add("list: no answer from the server");
			const auto say = [&](uint8_t opcode) { return send(sock, (const char *)&opcode, 1, MSG_NOSIGNAL) == 1; };
			if (search && now >= scan) { scan = now + SCAN_SECONDS; if (!say(OPCODE_SCAN)) return; }
			// Without a word for 15 seconds the server ends the connection, and the lobby is not in the list any more.
			if (now - ping >= PSP_ADHOCCTL_PING_TIMEOUT / 1000000.0) { ping = now; if (!say(OPCODE_PING)) return; }
			if (IsSocketReady(sock, true, false, nullptr, 20000) <= 0) continue;
			const int received = (int)recv(sock, (char *)rx + have, (int)(sizeof(rx) - have), MSG_NOSIGNAL);
			if (received == 0 || (received < 0 && socket_errno != EAGAIN && socket_errno != EWOULDBLOCK)) return;
			if (received < 0) continue;
			have += received;
			size_t at = 0;
			while (at < have) {
				size_t size = 0;
				switch (rx[at]) {
				case OPCODE_PING: case OPCODE_SCAN_COMPLETE: size = 1; break;
				case OPCODE_CONNECT: size = sizeof(SceNetAdhocctlConnectPacketS2C); break;
				case OPCODE_DISCONNECT: size = sizeof(SceNetAdhocctlDisconnectPacketS2C); break;
				case OPCODE_SCAN: size = sizeof(SceNetAdhocctlScanPacketS2C); break;
				case OPCODE_CONNECT_BSSID: size = sizeof(SceNetAdhocctlConnectBSSIDPacketS2C); break;
				case OPCODE_CHAT: size = sizeof(SceNetAdhocctlChatPacketS2C); break;
				default: return;
				}
				if (have - at < size) break;
				if (rx[at] == OPCODE_SCAN_COMPLETE) {
					answered = now;
					size_t lobbies = 0;
					link_->With([&](Lobby &l) { lobbies = l.List().size(); });
					story.Add(StringFromFormat("list: %d rooms of lobbies, %d of battles; %d lobbies answered", waiting, fighting, (int)lobbies));
					waiting = fighting = 0;
				}
				if (rx[at] == OPCODE_SCAN) {
					SceNetAdhocctlScanPacketS2C room;
					memcpy(&room, rx + at, sizeof(room));
					const char kind = (char)room.group.data[0];
					bool ours = kind == 'L' || kind == 'K' || kind == 'W';
					for (int i = 0; i < ADHOCCTL_GROUPNAME_LEN; ++i) {
						const char c = (char)room.group.data[i];
						if (!((c >= 'A' && c <= 'Z') || (c >= '2' && c <= '9'))) ours = false;
					}
					MAC mac;
					memcpy(mac.data(), room.mac.data, mac.size());
					if (!ours) { at += size; continue; }
					++(kind == 'L' ? waiting : fighting);
					link_->With([&](Lobby &l) { l.Ask(kind == 'L' ? Other(mac) : mac); });
				}
				at += size;
			}
			memmove(rx, rx + at, have - at);
			have -= at;
		}
	}
	Link *link_;
	const MAC mac_;
	const std::string server_, nick_;
	std::mutex lock_;
	std::string want_, have_;
	std::atomic<bool> quit_{false}, stop_{false}, connected_{false};
	std::thread thread_;
};

enum class Stage {
	OFF,
	LIST,     // the lobbies there are
	NAME,     // writing the name of a new one, on the game's keyboard
	SETTINGS, // how many battles a series has
	CODE,     // typing a passcode: for a new lobby, or to join one
	JOINING,
	PICK,     // side and character for the next series, on the game's pages
	CANCEL,   // back from there: cancel the battle?
	ROOM,     // in the lobby
	LEAVING,  // on the way into a fight or to watch one: our connection to the server is being closed
	FIGHT,
	WATCH,
	MESSAGE,
};

enum class Question { NONE, LEAVE, SPECTATE, STOP, CATCH_UP, CANCEL };

struct Ui {
	Stage stage = Stage::OFF;
	double since = 0.0;
	std::unique_ptr<Link> link;
	std::unique_ptr<Finder> finder;   // before `link` goes
	Choice choice;
	std::string player, message;      // `player`: the name in the game
	std::string lobbyName;            // of the one that is being made
	Rules rules;
	int setting = 0;                  // the row on its page
	uint16_t code = NO_CODE;          // the passcode of the one that is being made; `useCode`: it is on
	bool useCode = false;
	std::string digits;               // on the passcode page
	bool joinCode = false;            // it is for joining `target`, not for our own lobby
	Found target;
	std::string text;                 // on the keyboard
	int keyRow = 0, keyColumn = 0;
	uint32_t pick = 0;                // the fight we choose for, or have chosen for
	bool picked = false, pickedMap = false, seesMap = false;
	double pickAt = 0.0, mapAt = 0.0;
	size_t map = 0;                   // the row on the page of the maps
	uint32_t battle = 0, won[2]{}, last = 0;  // of our own series: which one runs, wins, winner of the last one
	bool first = false;               // we are player 1
	bool announced = false;           // the others know that this battle has begun
	bool counted = false;             // the winner of this battle is in `won`
	std::string showRoom;             // the room on the server that shows our lobby
	size_t cursor = 0;
	State state;                      // as of this flip
	Lobby::Status status = Lobby::Status::OUTSIDE;
	uint32_t self = 0, fight = 0;     // the last fight we went to
	uint32_t watched = 0;             // the last battle we watched, State::Battle()
	uint32_t ran = 0;                 // the last battle that runs or ran
	double ranAt = 0.0;               // seen since
	uint32_t seenFight = 0;           // the last one that began (or was there when we came)
	uint32_t decided = 0, wanted = 0; // the last one with an answer to "spectate?", and the last yes
	bool sawStart = false;
	double secondsToStart = 0.0;
	std::array<uint32_t, 3> invite{}; // the opponent who is ready, the press it was, and the series before: asked once
	double inviteAt = 0.0;
	bool inviteOpen = false;
	Question question = Question::NONE;
	double questionAt = 0.0;
	double windowsFrom = 0.0;         // the game has its windows for our pages since then, 0: not now
	uint32_t startedBefore = 0;
	bool watch = false, entered = false;
	uint32_t held = ~0u;              // buttons that were down the last time
	double emptySince = 0.0, movedAt = 0.0;
	uint32_t place = 0;               // in the watched fight
	std::string notice;               // on the help line for a while
	double noticeAt = 0.0;
	uint32_t refusedSeen = 0, overSeen = 0, hostSeen = 0;
	// The players on the lobby's page, as they are drawn: a new order moves them to their places.
	std::vector<uint32_t> order;
	struct Spot { float x = 0, y = 0, end = 0, size = 0; };  // a name: its left end, height on the screen, the status' right end, size
	std::map<uint32_t, Spot> from, spots;
	double moveAt = 0.0;
	bool between = false;             // a spectator on the way out of one battle, for the next one of the same two
	bool stays = false;               // the room is the one of the battle before
	bool newsKnown = false;
} ui;

// Wrong passcodes count on when the page or the lobbies are left, and a lobby we were in knows us.
struct {
	int wrong = 0;
	double lockedUntil = 0.0;
	uint32_t lobby = 0;
	uint16_t code = NO_CODE;
} codes;

void Go(Stage stage) { ui.stage = stage; ui.since = time_now_d(); }

void Close() {
	ui.finder.reset();
	ui.link.reset();
	Tekken6Watch::StopRecording();
	Tekken6Watch::StopWatching();
	MIPSComp::SetSameMathEverywhere(false);
	ui = Ui();
}
void Notice(const std::string &text) { ui.notice = text; ui.noticeAt = time_now_d(); }

// --- Questions, in the game's own YES / NO box --------------------------------------------

template <size_t N> void Text(char (&to)[N], const std::string &text) {
	char now[N]{};
	memcpy(now, text.data(), std::min(text.size(), N - 1));
	if (!memcmp(to, now, N)) return;
	RollbackWriteTracker::HostWriteScope write(to, N);  // it can be in the middle of a rollback fight
	memcpy(to, now, N);
}
void Ask(Mail *mail, Question question, const std::string &text) {
	Text(mail->question, Plain(text));
	mail->answer = 0;
	mail->ask = 1;
	ui.question = question;
	ui.questionAt = time_now_d();
}
// The game stacks its boxes in the order they are made. A question that comes together with a new page
// (a player joins while two fight) would lie under the page's boxes: first they have to be there.
bool PageStands(double now) { return ui.windowsFrom > 0.0 && now - std::max(ui.since, ui.windowsFrom) > 0.4; }
void Unask(Mail *mail) {
	if (ui.question == Question::NONE) return;
	ui.question = Question::NONE;
	mail->answer = 0;
	if (mail->ask) mail->ask = 2;
}
// 0 not yet, 1 yes, 2 no.
uint32_t Answer(Mail *mail, Question question) {
	if (ui.question != question || !mail->answer) return 0;
	ui.question = Question::NONE;
	return std::exchange(mail->answer, 0);
}

void Say(const char *message) { ui.message = message; Go(Stage::MESSAGE); }

std::string Clean(std::string_view text, size_t most) {
	std::string out;
	for (char c : text) {
		if (c >= 'a' && c <= 'z') c = (char)(c - 32);
		if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '.' || c == '!') out += c;
		if (out.size() >= most) break;
	}
	return out;
}

std::string TimeText(const Rules &rules) { return StringFromFormat("%d SECONDS", TIMES[rules.time]); }
std::string BestOf(uint8_t n) { return n == UNLIMITED ? "UNLIMITED" : StringFromFormat("BEST OF %d", n); }

void Open(const Mail *mail) {
	if (!g_Config.bEnableWlan) return Say("Networking is off. Turn it on in Settings, Networking.");
	if (!IsUsableMAC(g_Config.sMACAddress)) return Say("Your MAC address can't be used. See Settings, Networking.");
	if (!g_Config.bEnableTekken6Rollback) return Say("Turn on Enable Rollback Netcode in Settings, Networking.");
	SceNetEtherAddr local;
	getLocalMac(&local);
	MAC mac;
	memcpy(mac.data(), local.data, mac.size());
	std::random_device random;
	MIPSComp::SetSameMathEverywhere(true);  // everybody in a lobby plays or watches the same fight
	ui.self = PlayerID();
	ui.choice = Choice{ mail->choice[0], mail->choice[1], mail->choice[2] };  // the last one
	if (!ui.choice.Valid()) ui.choice = { 0, 9, 0 };
	ui.player = Plain(std::string_view(mail->player, strnlen(mail->player, sizeof(mail->player))));
	if (ui.player.empty()) ui.player = Clean(g_Config.sNickName, MAX_NAME);
	ui.link = std::make_unique<Link>(ui.self, mac, ui.player, GameCode(), (uint32_t)random());
	ui.finder = std::make_unique<Finder>(ui.link.get(), mac);
	ui.finder->Search();
	Go(Stage::LIST);
}

void OpenCode(bool join) {
	ui.joinCode = join;
	ui.digits.clear();
	ui.keyRow = 0;
	ui.keyColumn = 0;
	Go(Stage::CODE);
}
void Join(uint16_t code) {
	codes.code = code;
	ui.link->With([&](Lobby &l) { l.Join(ui.target, time_now_d(), code); });
	ui.finder->Off();
	Go(Stage::JOINING);
}

void List(Mail *mail, uint32_t keys) {
	std::vector<Found> list;
	ui.link->With([&](Lobby &l) { list = l.List(); });
	const size_t count = list.size() + 1;
	ui.cursor = std::min(ui.cursor, count - 1);
	if (keys & KEY_UP) ui.cursor = (ui.cursor + count - 1) % count;
	if (keys & KEY_DOWN) ui.cursor = (ui.cursor + 1) % count;
	if (keys & KEY_BACK) { mail->back = 2; return Close(); }
	if (keys & KEY_OK) {
		if (!ui.cursor) {
			ui.text = ui.player.substr(0, MAX_NAME);  // a good name is there already: DONE is enough
			ui.rules = Rules();  // every new lobby starts with best of 3, first to 3
			ui.setting = 0;
			ui.useCode = false;
			ui.code = NO_CODE;
			ui.keyRow = 5;
			ui.keyColumn = 17;
			return Go(Stage::NAME);
		}
		const Found &found = list[ui.cursor - 1];
		if (!found.sameGame) ui.message = "This lobby has another game version or other features.";
		else if (found.members >= found.rules.slots) ui.message = "This lobby is full.";
		else {
			ui.target = found;
			ui.message.clear();
			if (found.locked && codes.lobby != found.lobby) return OpenCode(true);
			return Join(found.locked ? codes.code : NO_CODE);
		}
	}
	if (keys & (KEY_UP | KEY_DOWN)) ui.message.clear();
	const bool locked = ui.cursor && list[ui.cursor - 1].locked;
	const bool on = ui.link->Connected() && ui.finder->Connected();
	constexpr size_t LINES = 9;
	const size_t first = ui.cursor >= LINES ? ui.cursor - (LINES - 1) : 0;
	Screen screen(mail, "PLAYER LOBBY", !ui.message.empty() ? ui.message : !on ? "Connecting to the ad hoc server..." :
		locked ? std::string("This lobby has a passcode. Ask the host for the 4 numbers.") :
		(list.empty() ? "No lobbies yet. Create one, your friends can join. Server: " : "Create a lobby or join one. Server: ") + ui.link->Server());
	screen.Size(494, 48 + Screen::ROW * (int)LINES);
	for (size_t i = first; i < std::min(count, first + LINES); ++i) {
		const int y = Screen::FIRST_ROW + Screen::ROW * (int)(i - first);
		const uint32_t color = i == ui.cursor ? BLUE : WHITE;
		if (!i) { screen.Text(27, y, color, LEFT_OF, "CREATE A LOBBY"); continue; }
		const Found &f = list[i - 1];
		screen.Text(27, y, color, LEFT_OF, FitText(f.name, 150));
		screen.Text(190, y, WHITE, LEFT_OF, BestOf(f.rules.bestOf));
		screen.Text(346, y, GREEN, RIGHT_OF, StringFromFormat("%d / %d", f.members, f.rules.slots));
		screen.Text(452, y, GREEN, RIGHT_OF, !f.sameGame ? "OTHER GAME" : f.members >= f.rules.slots ? "FULL" : f.locked ? "PASSCODE" : f.fighting ? "FIGHTING" : "OPEN");
	}
	screen.Keys(on ? KEY_OK | KEY_BACK | KEY_UP | KEY_DOWN : KEY_BACK, ui.cursor ? "JOIN" : "CREATE", "BACK");
}

// The keyboard, as the game's EDIT PLAYER NAME, with its own letters. Behind them one more row.
void Name(Mail *mail, uint32_t keys) {
	static constexpr int ROWS = 5, COLUMNS = 21, WORDS = ROWS;  // WORDS: EXIT, SPACE, DONE
	static constexpr int WORD_COLUMN[] = { 3, 10, 17 };
	const auto letter = [](int row, int column) { return (char)Memory::ReadUnchecked_U8(0x08BCEC60 + COLUMNS * row + column); };
	const auto usable = [](char one) { return Plain(std::string(1, one))[0] == one; };  // some start a command in the game's texts
	const auto word = [&] { return ui.keyColumn < 7 ? 0 : ui.keyColumn < 14 ? 1 : 2; };
	const int right = keys & KEY_RIGHT ? 1 : keys & KEY_LEFT ? -1 : 0, down = keys & KEY_DOWN ? 1 : keys & KEY_UP ? -1 : 0;
	if (right && ui.keyRow == WORDS) ui.keyColumn = WORD_COLUMN[(word() + 3 + right) % 3];
	else if (right || down) {
		ui.keyRow = (ui.keyRow + WORDS + 1 + down) % (WORDS + 1);
		if (ui.keyRow == WORDS) ui.keyColumn = WORD_COLUMN[word()];
		else for (int n = 0; n < COLUMNS; ++n) {  // over the blanks
			ui.keyColumn = (ui.keyColumn + COLUMNS + (n || !down ? (right ? right : 1) : 0)) % COLUMNS;
			if (letter(ui.keyRow, ui.keyColumn) != ' ') break;
		}
	}
	bool done = (keys & KEY_START) != 0, exit = false;
	if (keys & KEY_OK) {
		if (ui.keyRow < WORDS || word() == 1) {
			const char one = ui.keyRow < WORDS ? letter(ui.keyRow, ui.keyColumn) : ' ';
			if (ui.text.size() < MAX_NAME && usable(one)) ui.text += one;
		}
		else if (word() == 0) exit = true;
		else done = true;
	} else if (keys & KEY_BACK) {
		if (ui.text.empty()) exit = true; else ui.text.pop_back();
	}
	if (exit) return Go(Stage::LIST);
	if (done) {
		std::string name = Plain(ui.text);
		while (!name.empty() && name.back() == ' ') name.pop_back();
		ui.lobbyName = name.find_first_not_of(' ') == std::string::npos ? ui.player.substr(0, MAX_NAME) : name;
		return Go(Stage::SETTINGS);
	}
	Screen screen(mail, "LOBBY NAME", "Write a name for your lobby. You can use up to 12 letters.");
	screen.Size(466, 196);
	for (int r = 0; r < ROWS; ++r) for (int i = 0; i < COLUMNS; ++i)
		if (const char one = letter(r, i); one != ' ') screen.Text(49 + 19 * i, 98 + 15 * r + 5 * (r / 2), r == ui.keyRow && i == ui.keyColumn ? BLUE : usable(one) ? WHITE : GREY, CENTER, std::string(1, one));
	static const char *const words[] = { "EXIT", "SPACE", "DONE" };
	for (int i = 0; i < 3; ++i) screen.Text(110 + 130 * i, 188, ui.keyRow == WORDS && word() == i ? BLUE : WHITE, CENTER, words[i]);
	for (size_t i = 0; i < MAX_NAME; ++i)
		screen.Text(163 + 14 * (int)i, 60, i < ui.text.size() ? WHITE : i == ui.text.size() ? BLUE : GREY, CENTER, std::string(1, i < ui.text.size() ? ui.text[i] : '_'), 100, 0);
	screen.Keys(KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT | KEY_OK | KEY_BACK | KEY_START, "OK", ui.text.empty() ? "EXIT" : "DELETE", "DONE");
}

void Settings(Mail *mail, uint32_t keys) {
	Rules &r = ui.rules;
	enum { BATTLES, ROUNDS, TIME, PLAYERS, PASSCODE, CREATE, COUNT };
	if (keys & KEY_DOWN) ui.setting = (ui.setting + 1) % COUNT;
	if (keys & KEY_UP) ui.setting = (ui.setting + COUNT - 1) % COUNT;
	if (const int step = keys & KEY_RIGHT ? 1 : keys & KEY_LEFT ? -1 : 0) {
		const auto turn = [&](int value, int low, int high) { return value + step > high ? low : value + step < low ? high : value + step; };
		if (ui.setting == BATTLES) { const int n = turn(r.bestOf == UNLIMITED ? MOST_BATTLES + 1 : r.bestOf, 1, MOST_BATTLES + 1); r.bestOf = n > MOST_BATTLES ? UNLIMITED : (uint8_t)n; }
		if (ui.setting == ROUNDS) r.rounds = (uint8_t)turn(r.rounds, 1, MAX_ROUNDS_TO_WIN);
		if (ui.setting == TIME) r.time = (uint8_t)turn(r.time, 0, (int)std::size(TIMES) - 1);
		if (ui.setting == PLAYERS) r.slots = (uint8_t)turn(r.slots, (int)MIN_MEMBERS, (int)MAX_MEMBERS);
		if (ui.setting == PASSCODE) {
			ui.useCode = !ui.useCode;
			if (ui.useCode && ui.code == NO_CODE) return OpenCode(false);
		}
	}
	if (keys & KEY_BACK) {
		ui.text = ui.lobbyName;
		ui.keyRow = 5;
		ui.keyColumn = 17;
		return Go(Stage::NAME);
	}
	if (keys & KEY_OK) {
		if (ui.setting == PASSCODE && ui.useCode) return OpenCode(false);
		if (ui.setting != CREATE) ++ui.setting;  // X goes down to CREATE
		else {
			ui.link->With([&](Lobby &l) { l.Create(ui.lobbyName, r, time_now_d(), ui.useCode ? ui.code : NO_CODE); ui.showRoom = l.NewRoom('L'); });
			ui.finder->Off();
			return Go(Stage::ROOM);
		}
	}
	const std::string help = ui.setting == CREATE ? "Everything is set. Press X to create your lobby." :
		ui.setting == PASSCODE ? (ui.useCode ? "Only players with these 4 numbers can join. X: change them." : "Everybody can join. Left / Right: use a passcode.") : ui.setting == ROUNDS ? "Rounds a player needs to win one battle." : ui.setting == TIME ? "Seconds for each round." :
		ui.setting == PLAYERS ? "How many players can be in the lobby. Two fight, the others watch." :
		r.bestOf == UNLIMITED ? StringFromFormat("The same two fight until one stops, up to %d battles.", MOST_BATTLES) : r.bestOf == 1 ? std::string("One battle. The winner stays, the next player comes.") :
		r.bestOf == 2 ? std::string("Two battles. After 1 - 1 the winner of the last one stays.") : StringFromFormat("Who wins %d battles first stays. Then the next player comes.", r.bestOf / 2 + 1);
	Screen screen(mail, "LOBBY SETTINGS", help);
	screen.Row("LOBBY NAME", ui.lobbyName);
	screen.Row("BATTLES", r.bestOf == UNLIMITED ? "< UNLIMITED >" : StringFromFormat("BEST OF  < %d >", r.bestOf));
	screen.Row("ROUNDS", StringFromFormat("FIRST TO  < %d >", r.rounds)).Row("TIME", StringFromFormat("< %d >  SECONDS", TIMES[r.time])).Row("PLAYERS", StringFromFormat("UP TO  < %d >", r.slots));
	screen.Row("PASSCODE", ui.useCode ? StringFromFormat("%04d   < ON >", ui.code) : "< OFF >");
	screen.Picked(ui.setting + 1);
	screen.Size(320, 176);
	screen.Text(285, 157, ui.setting == CREATE ? BLUE : WHITE, RIGHT_OF, "CREATE", 100, 3);
	screen.Keys(KEY_OK | KEY_BACK | KEY_LEFT | KEY_RIGHT | KEY_UP | KEY_DOWN, ui.setting == CREATE ? "CREATE" : ui.setting == PASSCODE && ui.useCode ? "CHANGE" : "NEXT", "BACK");
}

// Four numbers, on a keyboard like the one for the name: 1 to 9, and EXIT, 0, DONE.
void Code(Mail *mail, uint32_t keys, double now) {
	constexpr int COLUMNS = 3, ROWS = 4;
	constexpr size_t LENGTH = 4;
	static const char *const pad[ROWS][COLUMNS] = { { "1", "2", "3" }, { "4", "5", "6" }, { "7", "8", "9" }, { "EXIT", "0", "DONE" } };
	const bool waits = ui.joinCode && now < codes.lockedUntil;
	if (keys & KEY_DOWN) ui.keyRow = (ui.keyRow + 1) % ROWS;
	if (keys & KEY_UP) ui.keyRow = (ui.keyRow + ROWS - 1) % ROWS;
	if (keys & KEY_RIGHT) ui.keyColumn = (ui.keyColumn + 1) % COLUMNS;
	if (keys & KEY_LEFT) ui.keyColumn = (ui.keyColumn + COLUMNS - 1) % COLUMNS;
	const std::string_view key = pad[ui.keyRow][ui.keyColumn];
	bool done = (keys & KEY_START) != 0, exit = false;
	if (keys & KEY_OK) {
		if (key == "EXIT") exit = true;
		else if (key == "DONE") done = true;
		else if (!waits && ui.digits.size() < LENGTH) {
			ui.digits += key;
			ui.message.clear();
			if (ui.digits.size() == LENGTH) { ui.keyRow = ROWS - 1; ui.keyColumn = COLUMNS - 1; }  // on to DONE
		}
	} else if (keys & KEY_BACK) {
		if (ui.digits.empty()) exit = true; else ui.digits.pop_back();
	}
	if (exit) {
		ui.message.clear();
		if (ui.joinCode) return Go(Stage::LIST);
		if (ui.code == NO_CODE) ui.useCode = false;
		return Go(Stage::SETTINGS);
	}
	if (done && !waits && ui.digits.size() == LENGTH) {
		const uint16_t code = (uint16_t)atoi(ui.digits.c_str());
		ui.message.clear();
		if (ui.joinCode) return Join(code);
		ui.code = code;
		return Go(Stage::SETTINGS);
	}
	const int seconds = (int)(codes.lockedUntil - now + 0.999);
	Screen screen(mail, "PASSCODE", waits ? StringFromFormat("%d wrong passcodes. You can try again in %d...", CODE_TRIES, seconds) : !ui.message.empty() ? ui.message :
		ui.joinCode ? "Type the 4 numbers of this lobby. The host knows them." : "Choose 4 numbers. Tell them to your friends.");
	screen.Size(320, 176);
	if (ui.joinCode) screen.Text(285, 27, WHITE, RIGHT_OF, FitText(ui.target.name, 150));
	for (int i = 0; i < (int)LENGTH; ++i) {
		const bool typed = i < (int)ui.digits.size();
		screen.Text(112 + 32 * i, 62, waits ? GREY : typed ? WHITE : i == (int)ui.digits.size() ? BLUE : GREY, CENTER, typed ? std::string(1, ui.digits[i]) : "_", 140, 0);
	}
	for (int row = 0; row < ROWS; ++row) for (int column = 0; column < COLUMNS; ++column) {
		const bool number = pad[row][column][1] == 0;
		screen.Text(90 + 70 * column, 96 + 20 * row, row == ui.keyRow && column == ui.keyColumn ? BLUE : number && (waits || ui.digits.size() == LENGTH) ? GREY : WHITE, CENTER, pad[row][column]);
	}
	screen.Keys(KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT | KEY_OK | KEY_BACK | KEY_START, "OK", ui.digits.empty() ? "EXIT" : "DELETE", "DONE");
	if (waits) mail->number = seconds;
}

void Joining(Mail *mail, uint32_t keys) {
	switch (ui.status) {
	case Lobby::Status::INSIDE:
		codes.lobby = ui.target.lobby;
		codes.wrong = 0;
		ui.link->With([&](Lobby &l) { ui.showRoom = l.NewRoom('L'); });
		return Go(Stage::ROOM);
	case Lobby::Status::JOINING: {
		if (keys & KEY_BACK) { ui.link->With([](Lobby &l) { l.Leave(time_now_d()); }); break; }
		Screen screen(mail, "PLAYER LOBBY", "Joining the lobby...");
		screen.Keys(KEY_BACK, "", "CANCEL");
		return;
	}
	case Lobby::Status::WRONG_CODE:
		codes.lobby = 0;
		if (++codes.wrong >= CODE_TRIES) { codes.wrong = 0; codes.lockedUntil = time_now_d() + CODE_LOCK_SECONDS; }
		ui.message = !codes.wrong ? "" : codes.wrong == CODE_TRIES - 1 ? "Wrong passcode. You can try once more." : StringFromFormat("Wrong passcode. You can try %d more times.", CODE_TRIES - codes.wrong);
		ui.finder->Search();
		return OpenCode(true);
	case Lobby::Status::FULL: ui.message = "This lobby is full."; break;
	case Lobby::Status::OTHER_GAME: ui.message = "This lobby has another game version or other features."; break;
	default: ui.message = "This lobby is not there any more."; break;
	}
	ui.finder->Search();
	Go(Stage::LIST);
}

Match MakeMatch(const State &s) {
	const bool first = s.player1 == ui.self;
	const Member *other = s.Find(first ? s.player2 : s.player1);
	Match match;
	if (!other) return match;
	match.id = other->id; match.name = other->name; match.mac = other->mac; match.room = s.room;
	match.asker = first; match.askerIsP1 = true;
	match.opponent = other->choice;
	match.pingMs = -1.0;  // not measured here
	return match;
}

// What a fighter sees of the series in the menu after a battle: the own wins first.
void ShowSeries(Mail *mail) {
	if (ui.state.rules.bestOf == 1) return;
	Text(mail->hud, StringFromFormat("%s:  %d - %d", BestOf(ui.state.rules.bestOf).c_str(), ui.won[!ui.first], ui.won[ui.first]));
}
// A battle of our series. Everybody who watches gets it as a fight of its own.
void Begin(Mail *mail, uint32_t battle) {
	ui.battle = battle;
	ui.counted = false;
	mail->series = 1;
	Tekken6Watch::StopRecording();
	Tekken6Watch::StartRecording();
	ui.link->SendFight(ui.fight << 4 | battle);
	ui.announced = false;
	ui.link->With([&](Lobby &l) { l.SetScore(0); });
}
// Every flip of the fight and what comes behind it, but not while the rollback runs.
void Fighting(Mail *mail) {
	if (mail->battles > ui.battle && mail->battles < 16) Begin(mail, mail->battles);
	// Before it, the two may still choose their characters.
	if (!ui.announced && mail->battles) {
		Tekken6Watch::WithRecorded([&](Tekken6Watch::Fight &f) { ui.announced = f.started; });
		if (ui.announced) ui.link->With([&](Lobby &l) { l.SetBattle((uint8_t)ui.battle, (uint8_t)ui.won[0], (uint8_t)ui.won[1]); });
	}
	const uint32_t winner = Tekken6Watch::Winner();
	if (winner && !ui.counted) {
		ui.counted = true;
		ui.last = winner;
		++ui.won[winner - 1];
		mail->series = !SeriesOver(ui.state.rules.bestOf, ui.won[0], ui.won[1]);
		ui.link->With([&](Lobby &l) { l.SetBattle((uint8_t)ui.battle, (uint8_t)ui.won[0], (uint8_t)ui.won[1]); });
	}
	if (mail->battles) ShowSeries(mail);
}
// Back in the lobby: who stays there, and whether this player did not want to go on.
void Finish(const Mail *mail) {
	const uint32_t own = mail->after & 15, peer = mail->after >> 4 & 15;
	const bool over = SeriesOver(ui.state.rules.bestOf, ui.won[0], ui.won[1]);
	const bool theyLeft = !over && mail->after && peer == 3, left = !over && mail->after && (own == 3 || (!own && !theyLeft));
	const uint8_t me = ui.first ? 1 : 2;
	uint8_t stays = 0;
	if (over || (left && theyLeft)) stays = SeriesWinner(ui.won[0], ui.won[1], (uint8_t)ui.last);
	else if (left || theyLeft) stays = left ? 3 - me : me;
	NOTICE_LOG(Log::sceNet, "Lobby: series over after %u battles, %u - %u, player %d stays%s", ui.battle, ui.won[0], ui.won[1], stays, left ? ", this player went back" : "");
	ui.link->With([&](Lobby &l) { l.Done(ui.fight, stays, left); });
}

void Enter(Mail *mail, double now) {
	const State &s = ui.state;
	const Member *a = s.Find(s.player1), *b = s.Find(s.player2);
	if (!a || !b || s.phase != Phase::FIGHT || (ui.watch ? s.Battle() != ui.watched : s.fight != ui.fight)) return Go(Stage::ROOM);  // it was called off meanwhile
	mail->watchReady = mail->watchStop = mail->watchNext = mail->resume = mail->spectators = 0;
	ui.between = ui.stays = false;
	Text(mail->hud, "");
	ui.held = ~0u;
	ui.entered = false;
	ui.startedBefore = mail->started;
	ui.emptySince = 0.0;
	ui.movedAt = now;
	if (!ui.watch) {
		ui.won[0] = ui.won[1] = ui.last = ui.battle = mail->battles = mail->after = 0;
		ui.first = s.player1 == ui.self;
		Begin(mail, 1);
		EnterRoom(mail, MakeMatch(s), ui.choice);
		mail->map = s.map;
		mail->rounds = s.rules.rounds;
		mail->time = s.rules.time;
		return Go(Stage::FIGHT);
	}
	Tekken6Watch::StartWatching();
	ui.link->WatchFight(ui.watched, a->mac, b->mac);
	std::string room;
	ui.link->With([&](Lobby &l) { room = l.NewRoom('W'); });
	memset(mail->peer, 0, sizeof(mail->peer));
	memcpy(mail->group, room.data(), sizeof(mail->group));
	mail->turned = 0;
	mail->turnedFighters = (uint8_t)((a->choice.side != 0) | (b->choice.side != 1) << 1);
	Text(mail->fighterNames[0], a->name);
	Text(mail->fighterNames[1], b->name);
	mail->role = ROLE_WATCH;
	mail->enter = 1;
	NOTICE_LOG(Log::sceNet, "Lobby: watching fight %u battle %u", s.fight, s.battle);
	Go(Stage::WATCH);
}

std::string StatusOf(const Member &m) {
	const State &s = ui.state;
	if (s.phase == Phase::FIGHT && s.Fighter(m.id) && m.done != s.fight) return "FIGHTING";
	if (s.phase == Phase::PICK && s.Fighter(m.id)) return m.picked != s.fight ? "CHOOSING" : m.id == s.picker && m.mapFight != s.fight ? "CHOOSING THE MAP" : "READY";
	if (m.place == Place::WATCHING) return "SPECTATING";
	if (m.place == Place::FIGHTING) return "COMING BACK";
	const size_t place = &m - s.members.data();
	if (place < 2) return !m.Ready() ? "NOT READY" : m.wins ? "READY / WINNER" : "READY";
	return m.away ? "AWAY" : place == 2 ? "NEXT" : "WAITING";
}
std::string NameOf(uint32_t id) { const Member *m = ui.state.Find(id); return m ? m->name : "?"; }
std::string Versus() { return NameOf(ui.state.player1) + " VS " + NameOf(ui.state.player2); }

// Leaves the lobby and shows the list again.
void LeaveLobby(double now) {
	ui.link->With([&](Lobby &l) { l.Leave(now); });
	ui.message.clear();
	ui.notice.clear();
	ui.newsKnown = false;
	ui.order.clear();
	ui.spots.clear();
	ui.invite = {};
	ui.inviteOpen = false;
	ui.fight = ui.seenFight = ui.decided = ui.wanted = ui.watched = ui.ran = ui.pick = ui.hostSeen = 0;  // the next lobby counts from 1 again
	ui.finder->Search();
	Go(Stage::LIST);
}
constexpr const char *LEAVE_QUESTION = "Do you want to leave this lobby?";

// --- Side, character and map for the next series ------------------------------------------

// This player still has to choose for the fight, and the other one is there.
bool Picking(double now) {
	const State &s = ui.state;
	return ui.status == Lobby::Status::INSIDE && s.phase == Phase::PICK && s.fight == ui.pick && s.Fighter(ui.self) && s.Find(s.player1) && s.Find(s.player2);
}
int PickSeconds(double now) { return std::max(0, (int)(ui.pickAt + PICK_SECONDS - now + 0.999)); }
void OpenPages(Mail *mail) {
	mail->choice[0] = ui.choice.side; mail->choice[1] = ui.choice.character; mail->choice[2] = ui.choice.costume;
	mail->hurry = 0;
	mail->choose = 1;
	Go(Stage::PICK);
}
void Picked(const Mail *mail, double now) {
	const Choice choice{ mail->choice[0], mail->choice[1], mail->choice[2] };
	if (choice.Valid()) ui.choice = choice;
	ui.picked = true;
	ui.mapAt = now;
	ui.link->With([&](Lobby &l) { l.Pick(ui.pick, ui.choice); });
	Go(Stage::ROOM);
}
void Pick(Mail *mail, uint32_t keys, bool search, double now) {
	if (!Picking(now)) {  // the other one has gone: the pages close
		if (!search && !(keys & KEY_BACK)) { if (mail->choose) mail->choose = 0; else mail->hurry = 2; }
		return Go(Stage::ROOM);
	}
	mail->number = PickSeconds(now);
	if (search) return Picked(mail, now);
	if (keys & KEY_BACK) return Go(Stage::CANCEL);
	if (now - ui.pickAt > PICK_SECONDS && !mail->choose) mail->hurry = 1;
}
void Cancel(Mail *mail, double now) {
	if (!Picking(now)) { Unask(mail); return Go(Stage::ROOM); }
	Screen screen(mail, "NEXT BATTLE", "");
	mail->number = PickSeconds(now);
	if (now - ui.pickAt > PICK_SECONDS) { Unask(mail); return Picked(mail, now); }
	if (ui.question == Question::NONE && !mail->ask && PageStands(now)) Ask(mail, Question::CANCEL, "Do you want to cancel this battle\nand return to the lobby?");
	const uint32_t answer = Answer(mail, Question::CANCEL);
	if (answer == 1) { ui.link->With([&](Lobby &l) { l.Answer(ui.pick, false); }); ui.picked = true; Go(Stage::ROOM); }
	if (answer == 2) OpenPages(mail);
}
// The maps in the order of the game's own multiplayer map select, which already modded games may have changed.
std::vector<uint8_t> Maps(const Mail *mail) {
	constexpr uint32_t LIST = 0x08B9C7D8, RANDOM = 0x28;  // its address and length; lines: number, two places, previous, next
	std::vector<uint8_t> maps{ RANDOM_MAP };
	const uint32_t at = Memory::ReadUnchecked_U32(LIST), count = Memory::ReadUnchecked_U32(LIST + 4);
	const auto add = [&](uint32_t map) {
		if (map < MAPS && (mail->maps[map / 32] >> (map % 32) & 1) && MapName((uint8_t)map) && std::find(maps.begin(), maps.end(), map) == maps.end()) maps.push_back((uint8_t)map);
	};
	if (count && count <= 64 && Memory::IsValidRange(at, count * 8)) {
		uint32_t i = 0;
		while (i < count && Memory::ReadUnchecked_U32(at + 8 * i) != RANDOM) ++i;
		for (uint32_t left = count; i < count && left; --left) {
			i = Memory::ReadUnchecked_U8(at + 8 * i + 7);
			if (i < count) add(Memory::ReadUnchecked_U32(at + 8 * i));
		}
	}
	for (uint32_t map = 0; map < MAPS; ++map) add(map);  // a modded game can have a list of its own somewhere else
	return maps;
}
std::string MapText(uint8_t map) { const char *name = MapName(map); return name ? name : "RANDOM"; }
// The game's own map select, on both devices. One of the two chooses.
void ShowMaps(Mail *mail, const Member &other, uint8_t map, bool mine, double left) {
	const bool there = other.picked == ui.pick;
	Text(mail->mapName, MapText(map));
	Screen screen(mail, "STAGE SELECT", mine ? std::string("YOU CHOOSE THE MAP") : other.name + " CHOOSES THE MAP");
	screen.Row("MAP", MapText(map)).Row("YOU", CharacterName(ui.choice.character)).Row(other.name, there ? CharacterName(other.choice.character) : "CHOOSING");
	screen.Keys(mine ? KEY_OK | KEY_LEFT | KEY_RIGHT : 0, "OK", "");
	mail->map = map;
	mail->other = there ? other.choice.character : 0xFF;
	mail->box = mine ? 2 : 1;
	mail->number = std::max(0, (int)(left + 0.999));
}
void PickMap(Mail *mail, uint32_t keys, const Member &other, double now) {
	const std::vector<uint8_t> maps = Maps(mail);
	ui.map = std::min(ui.map, maps.size() - 1);
	if (keys & KEY_LEFT) ui.map = (ui.map + maps.size() - 1) % maps.size();
	if (keys & KEY_RIGHT) ui.map = (ui.map + 1) % maps.size();
	const double left = ui.mapAt + MAP_SECONDS - now;
	ui.pickedMap = ((keys & KEY_OK) && now - ui.mapAt > BUTTONS_SECONDS) || left < 0.0;
	ui.link->With([&](Lobby &l) { if (ui.pickedMap) l.PickMap(ui.pick, maps[ui.map]); else l.ShowMap(maps[ui.map]); });
	ShowMaps(mail, other, maps[ui.map], !ui.pickedMap, left);
}

// Three points and a base, out of letters and squares of the game's own font.
void Crown(Screen &screen, int x, int y) {
	for (int i = 0; i < 2; ++i) screen.Text(x + 5 * i, y - 2, GOLD, LEFT_OF, "V", 100, 0);
	for (int i = 0; i < 3; ++i) screen.Text(x + 1 + 4 * i, y + 2, GOLD, LEFT_OF, "\xE2\x96\xA0", 70, 0);
}

void Room(Mail *mail, uint32_t keys, double now) {
	const State &s = ui.state;
	if (ui.status != Lobby::Status::INSIDE) {
		Unask(mail);
		LeaveLobby(now);
		ui.message = "The connection to the lobby was lost.";
		return;
	}
	const Member *me = s.Find(ui.self), *a = s.Find(s.player1), *b = s.Find(s.player2);
	const bool fighter = s.Fighter(ui.self);
	const bool coming = s.phase == Phase::COUNTDOWN || s.phase == Phase::PICK, running = s.phase == Phase::FIGHT && a && b && a->done != s.fight && b->done != s.fight;
	if (!me) return;
	if (s.serial && !ui.newsKnown) { ui.newsKnown = true; ui.refusedSeen = s.refusals; ui.overSeen = s.overFight; }  // from before we came
	if (s.host != ui.hostSeen) {
		if (ui.hostSeen) Notice(s.host == ui.self ? "The host has left. You are the host now." : "The host has left. " + NameOf(s.host) + " is the host now.");
		ui.hostSeen = s.host;
	}
	if (s.overFight != ui.overSeen) {
		ui.overSeen = s.overFight;
		const Member *stays = s.Find(s.stays);
		const int high = std::max(s.won1, s.won2), low = std::min(s.won1, s.won2);
		if (stays) Notice(stays->name + (s.rules.bestOf == 1 && high ? " wins and stays." : SeriesOver(s.rules.bestOf, s.won1, s.won2) && high != low ? StringFromFormat(" wins %s, %d - %d, and stays.", BestOf(s.rules.bestOf).c_str(), high, low) :
			SeriesOver(s.rules.bestOf, s.won1, s.won2) ? StringFromFormat(" stays. It was a draw, %d - %d.", high, low) : " stays. The other player went back to the lobby."));
	}
	if (s.refusals != ui.refusedSeen) {  // told once
		ui.refusedSeen = s.refusals;
		if (s.refuser == ui.self) Notice(s.declined ? "You are at the end of the list now." : "The time was over. You are at the end of the list now.");
		else if (s.Find(s.refuser)) Notice(NameOf(s.refuser) + (s.declined ? " does not want to fight now." : " was not ready in time."));
	}
	if ((coming || running) && ui.seenFight != s.fight) {
		ui.seenFight = s.fight;
	}
	if (coming) ui.sawStart = true;
	if (running && ui.ran != s.Battle()) {
		ui.ran = s.Battle();
		ui.ranAt = now;
	}
	if (!coming && !running) ui.sawStart = false;

	// Into the fight, or watching it.
	const uint32_t spectate = Answer(mail, Question::SPECTATE);
	if (spectate) {
		ui.decided = ui.seenFight;
		if (spectate == 1) ui.wanted = ui.seenFight;
	}
	// Who watches a series watches all its battles, until START.
	const bool go = running && (fighter ? s.fight > ui.fight : ui.wanted == s.fight && ui.watched != s.Battle());
	if (go || (fighter && s.phase != Phase::WAITING) || (!coming && !running && ui.question == Question::SPECTATE)) Unask(mail);
	if (go) {
		if (mail->ask) return;  // the box goes first
		(fighter ? ui.fight : ui.watched) = fighter ? s.fight : s.Battle();
		ui.watch = !fighter;
		const bool late = !fighter && ((!ui.sawStart && s.battle == 1) || now - ui.ranAt > LATE_SECONDS);
		ui.link->With([&](Lobby &l) { l.SetLate(late); l.SetSelf(ui.choice, fighter ? Place::FIGHTING : Place::WATCHING); });
		ui.finder->Off();
		return Go(Stage::LEAVING);
	}
	const int count = std::max(1, (int)(ui.secondsToStart + 0.999));
	if (s.phase == Phase::PICK && fighter) {
		if (ui.pick != s.fight) {
			ui.pick = s.fight;
			ui.picked = ui.pickedMap = ui.seesMap = false;
			ui.link->With([](Lobby &l) { l.ShowMap(RANDOM_MAP); });
			ui.pickAt = now;
			ui.map = 0;
		}
		if (!ui.picked) { if (!mail->ask) OpenPages(mail); return; }
		const Member *other = s.Find(s.player1 == ui.self ? s.player2 : s.player1);
		if (!other) return;
		if (s.picker == ui.self && !ui.pickedMap) return PickMap(mail, keys, *other, now);
		const bool chosen = other->picked == s.fight;
		if (s.picker == other->id && chosen) {  // watches the other one choose
			if (!ui.seesMap) { ui.seesMap = true; ui.mapAt = now; }
			return ShowMaps(mail, *other, other->map, false, ui.mapAt + MAP_SECONDS - now);
		}
		Screen screen(mail, "PLEASE WAIT", !chosen ? other->name + " chooses side and character..." : "The battle starts...");
		screen.Row("YOU", CharacterName(ui.choice.character)).Row(other->name, chosen ? "READY" : "CHOOSING").Row("BATTLES", BestOf(s.rules.bestOf));
		screen.Row("MAP", ui.pickedMap ? MapText(Maps(mail)[ui.map]) : other->name + " CHOOSES");
		return;
	}

	if (!fighter && (coming || running) && ui.decided != s.fight) {
		if (ui.question == Question::LEAVE) {
			// one question after the other
		} else if (ui.question == Question::NONE && !mail->ask) {
			if (PageStands(now)) Ask(mail, Question::SPECTATE, Versus() + (ui.sawStart ? "\nThe battle is starting. Do you want to spectate?" : "\nA battle is running. Do you want to spectate?"));
		} else if (ui.question == Question::SPECTATE && now - ui.questionAt > SPECTATE_SECONDS) {
			Unask(mail);
			ui.decided = s.fight;
		}
	}
	const int place = (int)(me - s.members.data());
	const bool seat = place < 2;
	// Somebody is ready to fight this player: the window with the next battle, once for each time.
	bool popup = false;
	if (seat && s.phase == Phase::WAITING && !s.nextIn && s.members.size() > 1 && !me->Ready() && s.members[!place].Here()) {
		const Member &other = s.members[!place];
		if (const std::array<uint32_t, 3> now3{ other.id, other.readyCount, s.overFight }; ui.invite != now3) { ui.invite = now3; ui.inviteAt = now; ui.inviteOpen = true; }
		if (now - ui.inviteAt > SEAT_SECONDS + 1.0) ui.inviteOpen = false;
		popup = ui.inviteOpen && ui.question == Question::NONE && !mail->ask;
	} else ui.inviteOpen = false;
	if (popup && now - ui.inviteAt < BUTTONS_SECONDS) keys = 0;
	if (popup && (keys & KEY_BACK)) {
		ui.link->With([](Lobby &l) { l.Decline(); });
		ui.inviteOpen = popup = false;
		keys = 0;
	}
	const uint32_t leave = Answer(mail, Question::LEAVE);
	if (leave == 1) return LeaveLobby(now);
	if (ui.question == Question::NONE && !mail->ask) {
		if ((keys & KEY_BACK) && PageStands(now)) Ask(mail, Question::LEAVE, LEAVE_QUESTION);
		else if (keys & KEY_OK) {
			// ACCEPT in the window, or READY: the same. Who waits only tells that somebody is there again.
			if (seat) ui.link->With([&](Lobby &l) { l.SetReady(!me->Ready()); });
			else if (me->away) ui.link->With([&](Lobby &l) { l.SetReady(true); });
			ui.inviteOpen = false;
		}
		else if ((keys & KEY_TRIANGLE) && running) { ui.wanted = s.fight; ui.watched = 0; }
		if (keys & (KEY_OK | KEY_TRIANGLE)) ui.notice.clear();
	}

	const bool inFight = coming || running, waitsBack = std::any_of(s.members.begin(), s.members.end(), [](const Member &m) { return m.place == Place::FIGHTING || (m.place == Place::WATCHING && !m.late); });
	const bool pair = s.members.size() > 1;
	std::string help;
	if (popup) help = "Who accepts last chooses the map.";
	else if (s.phase == Phase::WAITING && s.nextIn && pair) help = StringFromFormat("Next battle: %s VS %s. Get ready!", NameOf(s.members[0].id).c_str(), NameOf(s.members[1].id).c_str());
	else if (!ui.notice.empty() && now - ui.noticeAt < NOTICE_SECONDS) help = ui.notice;
	else if (s.phase == Phase::COUNTDOWN) help = (fighter ? StringFromFormat("Choose your side and character in %d...  ", count) : StringFromFormat("%s starts in %d...  ", Versus().c_str(), count)) + NameOf(s.picker) + " chooses the map.";
	else if (coming) help = (a && b && a->picked == s.fight && b->picked == s.fight ? NameOf(s.picker) + " chooses the map." : Versus() + ": they choose their characters.") + (ui.wanted == s.fight ? " You will spectate." : "");
	else if (running) help = "The battle is running. Triangle: spectate." + (place > 1 ? StringFromFormat("  You are number %d in the list.", place - 1) : std::string());
	else if (!pair) help = "Waiting for other players. Up to " + std::to_string(s.rules.slots) + " can join.";
	else if (waitsBack) help = "Waiting for the others to come back...";
	else if (seat && !me->Ready()) help = "Press X when you are ready to fight." + (s.seatIn ? StringFromFormat(" The next player comes in %d...", s.seatIn) : std::string());
	else if (seat) help = "You are ready. Waiting for " + NameOf(s.members[!place].id) + "..." + (s.seatIn ? StringFromFormat(" %d", s.seatIn) : std::string());
	else if (me->away) help = "Are you there? Press X.";
	else help = place == 2 ? "You are next. When a place is free, you go up by yourself." : StringFromFormat("You are number %d in the list. You go up by yourself.", place - 1);

	if (ui.question == Question::SPECTATE) help = StringFromFormat("X: spectate.  Circle: stay in the lobby.  %d...", std::max(0, (int)(SPECTATE_SECONDS - (now - ui.questionAt) + 0.999)));

	// Three boxes: the two who fight, below them the ones who wait, and right what the lobby is.
	const int waiting = (int)s.rules.slots - 2;
	const bool wide = waiting > 5;  // two columns
	Screen screen(mail, "LOBBY: " + s.name, help);
	screen.Size(302, 104);
	screen.Box(0, 291, 12, 183, 104);
	if (waiting) screen.Box(1, 3, 126, wide ? 471 : 282, 104);
	if (popup) { screen.Box(2, 88, 65, 304, 122); screen.Hole(84, 59, 396, 185); }
	else if (mail->ask == 1) {  // the game's own box, as wide as the longer line
		const int half = ui.question == Question::LEAVE ? 118 : 162;
		screen.Hole(240 - half, 92, 240 + half, 178);
	}
	const std::string code = s.code == NO_CODE ? "PASSCODE OFF" : s.host == ui.self ? StringFromFormat("PASSCODE %04d", s.code) : "PASSCODE ON";  // the numbers only on the host's own screen
	constexpr int DETAILS = 307, DETAILS_ROOM = 152;  // as much room on the right as on the left
	screen.Text(DETAILS, 27, BLUE, LEFT_OF, "DETAILS", 100, 3);
	const std::string details[] = { BestOf(s.rules.bestOf), StringFromFormat("FIRST TO %d ROUND%s", s.rules.rounds, s.rules.rounds == 1 ? "" : "S"), "TIME " + TimeText(s.rules),
		StringFromFormat("PLAYERS %d / %d", (int)s.members.size(), s.rules.slots), code };
	for (int i = 0; i < 5; ++i) screen.Text(DETAILS, 48 + 14 * i, WHITE, LEFT_OF, FitText(details[i], DETAILS_ROOM));

	const auto spot = [&](size_t i) {
		if (i < 2) return Ui::Spot{ 46, i ? 97.0f : 55.0f, 271, 120 };
		const int n = (int)i - 2, column = wide ? n / 4 : 0, row = wide ? n % 4 : n;
		return Ui::Spot{ 44.0f + 236 * column, 160.0f + (wide ? 16 : 14) * row, wide ? 226.0f + 236 * column : 271.0f, 100 };
	};
	screen.Text(158, 76, GOLD, CENTER, s.phase == Phase::COUNTDOWN ? std::to_string(count) : "VS", 120, 3);
	if (inFight && running) {
		screen.Text(46, 76, BLUE, LEFT_OF, StringFromFormat("BATTLE %d", s.battle));
		screen.Text(271, 76, BLUE, RIGHT_OF, StringFromFormat("SCORE %d - %d", s.won1, s.won2));
	}
	if (waiting) {
		screen.Text(20, 141, BLUE, LEFT_OF, running ? "WAITING LIST / SPECTATORS" : "WAITING LIST", 100, 3);
		for (int i = 0; i < waiting; ++i) screen.Text((int)spot(i + 2).x - 9, (int)spot(i + 2).y, GREY, RIGHT_OF, std::to_string(i + 1));
	}
	for (size_t i = s.members.size(); i < s.rules.slots; ++i) screen.Text((int)spot(i).x, (int)spot(i).y, GREY, LEFT_OF, i < 2 ? "WAITING FOR A PLAYER..." : "-");

	// The list is the queue. When it changes, the names move to their new places: the next one goes up into
	// the box of the fighters, the loser goes down.
	std::vector<uint32_t> order;
	for (const auto &m : s.members) order.push_back(m.id);
	if (order != ui.order) {
		ui.from = ui.order.empty() ? std::map<uint32_t, Ui::Spot>() : ui.spots;
		ui.order = order;
		ui.moveAt = std::max(now, ui.since + SHOW_SECONDS);
	}
	const float part = (float)std::clamp((now - ui.moveAt) / MOVE_SECONDS, 0.0, 1.0), way = part * part * (3.0f - 2.0f * part);
	ui.spots.clear();
	const auto from = [&](size_t i) { const auto old = ui.from.find(s.members[i].id); return old == ui.from.end() ? spot(i) : old->second; };
	const auto before = [](const Ui::Spot &p, const Ui::Spot &q) { return p.x < q.x - 100 || (p.x < q.x + 100 && p.y < q.y); };  // in the order of the list
	bool moves = false;
	for (size_t i = 0; i < s.members.size(); ++i) moves |= part < 1.0f && (from(i).y != spot(i).y || from(i).x != spot(i).x);
	for (size_t i = 0; i < s.members.size(); ++i) {
		const Member &m = s.members[i];
		const bool mine = m.id == ui.self;
		const Ui::Spot start = from(i), to = spot(i);
		const auto between = [&](float p, float q) { return p + (q - p) * way; };
		const Ui::Spot at{ between(start.x, to.x), between(start.y, to.y), between(start.end, to.end), between(start.size, to.size) };
		ui.spots[m.id] = at;
		const bool up = moves && before(to, start), down = moves && before(start, to);
		// A new fighter flashes for a moment after the way up.
		const double here = now - ui.moveAt - MOVE_SECONDS;
		const bool rises = i < 2 && start.size < 110, flash = rises && here >= 0.0 && here < 1.2;
		const uint32_t color = up || flash ? (flash && (int)(here * 8) % 2 ? WHITE : GOLD) : down ? GREY : mine ? BLUE : WHITE;
		const std::string status = moves ? "" : StatusOf(m), name = m.name + (mine ? " (YOU)" : "");
		// A name that passes another one swings out to the right, the one on the way down further.
		bool passes = false;
		for (size_t j = 0; moves && j < s.members.size(); ++j) passes |= j != i && (j < i) != before(from(j), start);
		const int x = (int)at.x + (passes && (up || down) ? (int)((down ? 150.0f : 75.0f) * std::min(1.0f, 6.4f * way * (1.0f - way))) : 0), y = (int)(at.y + 0.5f), size = (int)(at.size + 0.5f);
		const bool big = size > 110;  // in the box of the fighters: the font of the titles
		const int room = ((int)at.end - x - 10 - TextWidth(status)) * 100 / size;
		if (m.id == s.host) Crown(screen, i < 2 || moves ? x - 19 : x + (TextWidth(name) <= room - 18 ? TextWidth(name) : room - 18) + 6, y);
		screen.Text(x, y, color, LEFT_OF, TextWidth(name) <= room ? name : FitText(m.name, room), 100, big ? 3 : 1);
		screen.Text((int)at.end, y, status == "NEXT" || status == "FIGHTING" || (m.wins && i < 2 && s.phase == Phase::WAITING) ? GOLD : status == "AWAY" || status == "NOT READY" ? GREY : GREEN, RIGHT_OF, status);
	}
	if (popup) {
		screen.Hole(0, 0, 0, 0);
		const Member &other = s.members[!place];
		const int seconds = s.seatIn ? s.seatIn : std::max(0, (int)(ui.inviteAt + SEAT_SECONDS - now + 0.999));
		screen.Text(104, 82, BLUE, LEFT_OF, "NEXT BATTLE", 100, 3);
		screen.Text(376, 82, GOLD, RIGHT_OF, std::to_string(seconds), 100, 3);
		const std::pair<const char *, std::string> rows[] = { { "OPPONENT", other.name }, { "BATTLES", BestOf(s.rules.bestOf) }, { "ROUNDS", StringFromFormat("FIRST TO %d", s.rules.rounds) },
			{ "TIME", TimeText(s.rules) } };
		int y = 105;
		for (const auto &row : rows) {
			screen.Text(108, y, WHITE, LEFT_OF, row.first);
			screen.Text(372, y, GREEN, RIGHT_OF, FitText(row.second, 245 - TextWidth(row.first)));
			y += 15;
		}
		screen.Text(170, 173, WHITE, CENTER, ICON_X + std::string("  ACCEPT"));
		screen.Text(310, 173, WHITE, CENTER, ICON_O + std::string("  DECLINE"));
		screen.Keys(KEY_OK | KEY_BACK, "ACCEPT", "DECLINE");
		return;
	}
	const bool canPress = !inFight && (seat ? pair : me->away);
	screen.Keys(KEY_BACK | (canPress ? KEY_OK : 0) | (running ? KEY_TRIANGLE : 0), !seat ? "I AM HERE" : me->Ready() ? "NOT READY" : "READY", "LEAVE", "", "SPECTATE");
}

void Watching(Mail *mail, double now) {
	const State &s = ui.state;
	// The same two may fight again. While they choose, the spectator's game waits in the room.
	const bool goesOn = ui.status == Lobby::Status::INSIDE && s.phase == Phase::FIGHT && s.fight == ui.watched >> 4 && !SeriesOver(s.rules.bestOf, s.won1, s.won2);
	const auto score = [&] { return BestOf(s.rules.bestOf) + StringFromFormat(":  %s  %d - %d  %s", FitText(NameOf(s.player1), 125).c_str(), s.won1, s.won2, FitText(NameOf(s.player2), 125).c_str()); };
	if (ui.between) {
		Text(mail->hud, score());
		if (Tekken6Watch::InBattle()) return;
		ui.between = false;
		if (!goesOn) { mail->role = ROLE_PLAYED; return; }  // out of there
		ui.watched = std::max(s.Battle(), ui.watched + 1);
		ui.stays = true;
		ui.since = ui.movedAt = now;
		ui.emptySince = 0.0;
		ui.held = ~0u;
		Tekken6Watch::StopWatching();
		Tekken6Watch::StartWatching();
		const Member *a = s.Find(s.player1), *b = s.Find(s.player2);
		ui.link->WatchFight(ui.watched, a ? a->mac : MAC{}, b ? b->mac : MAC{});
		mail->watchReady = mail->watchStop = mail->watchNext = 0;
		NOTICE_LOG(Log::sceNet, "Lobby: waiting for battle %u in the same room", ui.watched & 15);
	}
	bool started = false, over = false;
	Tekken6Watch::WithWatched([&](Tekken6Watch::Fight &f) {
		started = f.started;
		over = f.over;
		if (f.started && !mail->watchReady && (f.over || f.rounds.size() > 1 || (!f.rounds.empty() && f.rounds[0].frames.size() >= FRAMES_FIRST))) {
			memcpy(mail->watchRoom, f.start.room.data(), sizeof(mail->watchRoom));
			memcpy(mail->watch.block, f.start.block.data(), sizeof(mail->watch.block));
			memcpy(mail->watch.own, f.start.own.data(), sizeof(mail->watch.own));
			mail->watchReady = 1;
		}
	});
	const auto status = Tekken6Watch::GetWatchStatus();
	if (status.behind) ui.emptySince = 0.0;
	else if (ui.emptySince == 0.0) ui.emptySince = now;
	// Far behind: the fight goes on somewhere else, or is over there already.
	const bool inFight = status.playing && (status.round || status.frame > 10);  // not while it loads
	const bool here = s.phase == Phase::FIGHT && s.Battle() == ui.watched, running = !over && here;
	const bool soon = goesOn && s.Battle() < ui.watched;  // that battle has not begun yet: they may take their time
	if (soon) ui.since = now;
	Text(mail->hud, mail->watchStop ? score() : !status.playing ? (ui.stays ? score() : "") : status.catchingUp ? "CATCHING UP..." : !inFight ? "" : status.waiting ? "WAITING FOR THE CONNECTION..." : !status.farBehind ? "SPECTATING (START: EXIT)" :
		running ? "SPECTATING (TRIANGLE: CATCH UP, START: EXIT)" : "REPLAY: THIS BATTLE IS OVER (START: EXIT)");
	mail->spectators = Tekken6Watch::InBattle() ? ui.link->Watching() : 0;
	if (status.playing) ui.link->With([&](Lobby &l) { l.SetLate(status.farBehind); });  // live again: the others wait for this one, too
	// START asks whether to stop. Only a new press counts.
	// TRIANGLE asks whether to catch up.
	const uint32_t buttons = __CtrlPeekButtons(), pressed = buttons & ~ui.held;
	ui.held = buttons;
	if (inFight && ui.question == Question::NONE && !mail->ask && !mail->watchStop) {
		if (pressed & CTRL_START) Ask(mail, Question::STOP, "Do you want to stop spectating\nand return to the lobby?");
		else if ((pressed & CTRL_TRIANGLE) && running && status.farBehind && !status.catchingUp)
			Ask(mail, Question::CATCH_UP, "Do you want to catch up?\nThe battle plays fast until it is live.");
	}
	if (Answer(mail, Question::CATCH_UP) == 1) Tekken6Watch::CatchUp();
	const uint32_t place = status.round << 20 | status.frame;
	if (place != ui.place) { ui.place = place; ui.movedAt = now; }
	const char *why = nullptr;
	bool wanted = false;
	if (status.finished || (over && ((!status.behind && now - ui.emptySince > 1.0) || (status.playing && now - ui.movedAt > 5.0)))) why = "played to the end";
	else if (Answer(mail, Question::STOP) == 1) { why = "the player wants to"; wanted = true; ui.wanted = 0; }
	else if (status.different) why = "different from the fighters' game";
	else if (ui.status != Lobby::Status::INSIDE) why = "the lobby is gone";
	else if (started && !over && ui.link->Silent() > NOTHING_SECONDS) why = "no data from the fighters";
	else if (!started && !soon && (now - ui.since > START_SECONDS || !here)) why = "the fight did not start";
	if (!why || mail->watchStop) return;
	NOTICE_LOG(Log::sceNet, "Lobby: watching ends, %s; round %u frame %u, %u sums compared, %u waits, %u extra frames, %u not exact", why, status.round + 1, status.frame, status.checked, status.waits, status.extra, status.inexact);
	Unask(mail);
	ui.between = goesOn && !wanted && started;
	mail->watchNext = ui.between;
	mail->watchStop = 1;
	Tekken6Watch::StopFeeding();
	if (!status.finished && !over && !wanted && started)
		Notice(status.different ? "Spectating stopped: the fight was not the same here any more." : "Spectating stopped: the connection to the fighters was lost.");
	if (!ui.between && !Tekken6Watch::InBattle()) mail->role = ROLE_PLAYED;  // still in the lobby's player list: out of there
}

}  // namespace

bool Active() { return ui.stage != Stage::OFF; }

void Poll(Mail *mail) {
	const double now = time_now_d();
	const uint32_t keys = std::exchange(mail->keys, 0);
	const bool search = std::exchange(mail->search, 0) != 0;
	if (!mail->list) ui.windowsFrom = 0.0;
	else if (ui.windowsFrom == 0.0) ui.windowsFrom = now;
	if (ui.link) ui.link->With([&](Lobby &l) {
		ui.state = l.Get(); ui.status = l.GetStatus();
		ui.secondsToStart = l.SecondsToStart(now);
	});
	if (mail->left && (ui.stage == Stage::LIST || ui.stage == Stage::NAME || ui.stage == Stage::JOINING || ui.stage == Stage::ROOM || ui.stage == Stage::SETTINGS || ui.stage == Stage::CODE || ui.stage == Stage::CANCEL || ui.stage == Stage::LEAVING || ui.stage == Stage::MESSAGE || (ui.stage == Stage::PICK && !mail->choose))) return Close();
	// The host shows the lobby in the server's list of rooms, and so does the next member: whoever looks for
	// lobbies asks both, as both fighters in a battle. When one cannot be reached the lobby is still there.
	if (ui.finder && ui.stage != Stage::LIST && ui.stage != Stage::LEAVING && ui.stage != Stage::FIGHT && ui.stage != Stage::WATCH && ui.status == Lobby::Status::INSIDE) {
		const auto &members = ui.state.members;
		const auto second = std::find_if(members.begin(), members.end(), [](const Member &m) { return m.id != ui.state.host; });
		const bool shows = ui.state.host == ui.self || (second != members.end() && second->id == ui.self);
		if (shows && members.size() < MAX_MEMBERS) ui.finder->Show(ui.showRoom);
		else ui.finder->Off();
	}
	switch (ui.stage) {
	case Stage::OFF:
		if (search) Open(mail);
		break;
	case Stage::LIST:
		List(mail, keys);
		break;
	case Stage::NAME:
		Name(mail, keys);
		break;
	case Stage::JOINING:
		Joining(mail, keys);
		break;
	case Stage::SETTINGS:
		Settings(mail, keys);
		break;
	case Stage::CODE:
		Code(mail, keys, now);
		break;
	case Stage::PICK:
		Pick(mail, keys, search, now);
		break;
	case Stage::CANCEL:
		Cancel(mail, now);
		break;
	case Stage::ROOM:
		Room(mail, keys, now);
		break;
	case Stage::LEAVING: {
		Screen screen(mail, ui.watch ? "SPECTATING" : "BATTLE", ui.watch ? "Going to the battle..." : "The battle starts...");
		// Many servers take only one connection from one address: ours has to be gone first.
		if (ui.finder->Gone()) Enter(mail, now);
		break;
	}
	case Stage::FIGHT:
	case Stage::WATCH:
		if (ui.stage == Stage::WATCH) Watching(mail, now);
		else if (mail->started == ui.startedBefore && now - ui.since > ENTER_SECONDS && mail->role != ROLE_OFF) {
			WARN_LOG(Log::sceNet, "Lobby: the opponent did not come to the room");
			mail->role = ROLE_PLAYED;  // leaves the room
			mail->enter = 0;
			ui.since = now + 1000.0;
		} else if (!search) {
			Fighting(mail);
		}
		if (search) {  // back on our screen
			Tekken6Watch::StopRecording();
			Tekken6Watch::StopWatching();
			if (!ui.watch) Finish(mail);
			else ui.link->WatchFight(0, {}, {});
			ui.link->With([&](Lobby &l) { l.SetLate(false); l.SetScore(0); l.SetSelf(ui.choice, Place::LOBBY); });
			Go(Stage::ROOM);
		} else if (mail->role == ROLE_OFF && !mail->enter && !ui.entered) {
			// Back in the Network menu, which opens our screen again.
			ui.entered = true;
			if (ui.stage == Stage::WATCH && !mail->watchStop && !mail->watchReady) ui.wanted = 0;  // went back while waiting
			mail->resume = 1;
			mail->lobby = 1;
		}
		break;
	case Stage::MESSAGE: {
		Screen screen(mail, "PLAYER LOBBY", ui.message);
		screen.Keys(KEY_OK | KEY_BACK, "OK", "BACK");
		if (keys) { mail->back = 2; Close(); }
		break;
	}
	}
}

void Flip() {
	if (ui.link) ui.link->Runs();
	if (ui.stage != Stage::FIGHT || !ui.link) return;
	Mail *mail = FindMail();
	const uint32_t count = Tekken6Watch::InBattle() ? (uint32_t)ui.link->Watching() : 0;
	if (!mail || mail->spectators == count) return;
	RollbackWriteTracker::HostWriteScope write(&mail->spectators, sizeof(mail->spectators));
	mail->spectators = count;
}

void Shutdown() { Close(); }

}  // namespace Tekken6Lobby
