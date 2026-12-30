#include "Core/Tekken6QuickMatch.h"

#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <random>
#include <thread>

#include "Common/Crypto/sha256.h"
#include "Common/Log.h"
#include "Common/StringUtils.h"
#include "Common/Net/Resolve.h"
#include "Common/Net/SocketCompat.h"
#include "Common/Thread/ThreadUtil.h"
#include "Common/TimeUtil.h"
#include "Core/Config.h"
#include "Core/HLE/proAdhoc.h"
#include "Core/MemMap.h"
#include "Core/Tekken6Chat.h"
#include "Core/Tekken6Lobby.h"
#include "Core/Tekken6Mods.h"

namespace Tekken6QuickMatch {

namespace {
bool Write(int sock, const void *data, size_t size) {
	return send(sock, (const char *)data, (int)size, MSG_NOSIGNAL) == (int)size;
}
}  // namespace

int OpenSocket(const std::string &server, uint16_t port, const std::atomic<bool> &quit) {
	SockAddrIN4 address{};
	addrinfo *resolved = nullptr;
	std::string error;
	if (!net::DNSResolve(server, "", &resolved, error)) return (int)INVALID_SOCKET;
	bool found = false;
	for (addrinfo *a = resolved; a && !found; a = a->ai_next) {
		if (a->ai_family != AF_INET) continue;
		address.in = *(sockaddr_in *)a->ai_addr;
		found = true;
	}
	net::DNSResolveFree(resolved);
	if (!found) return (int)INVALID_SOCKET;
	address.in.sin_port = htons(port);

	const int sock = (int)socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (sock == (int)INVALID_SOCKET) return sock;
	setSockNoDelay(sock, 1);
	changeBlockingMode(sock, 1);
	setSockNoSIGPIPE(sock, 1);
	if (isLoopbackIP(address.in.sin_addr.s_addr)) {  // several players on this PC: each has its own address, as in the game
		SockAddrIN4 local = g_localhostIP;
		local.in.sin_family = AF_INET;
		local.in.sin_port = 0;
		bind(sock, &local.addr, sizeof(local.in));
	}
	connect(sock, &address.addr, sizeof(address.in));
	const double start = time_now_d();
	bool open = false;
	while (!quit && !open && time_now_d() - start < 5.0) {
		if (IsSocketReady(sock, false, true, nullptr, 50000) <= 0) continue;
		int soError = 0;
		socklen_t length = sizeof(soError);
		sockaddr_in peer{};
		socklen_t peerLength = sizeof(peer);
		if (getsockopt(sock, SOL_SOCKET, SO_ERROR, (char *)&soError, &length) != 0 || soError != 0 ||
			getpeername(sock, (sockaddr *)&peer, &peerLength) == SOCKET_ERROR) break;
		open = true;
	}
	if (open) return sock;
	closesocket(sock);
	return (int)INVALID_SOCKET;
}

int ConnectServer(const std::string &server, const std::string &nick, const MAC &mac, const std::atomic<bool> &quit) {
	const int sock = OpenSocket(server, SERVER_PORT, quit);
	if (sock == (int)INVALID_SOCKET) return sock;
	SceNetAdhocctlLoginPacketC2S login{};
	login.base.opcode = OPCODE_LOGIN;
	memcpy(login.mac.data, mac.data(), mac.size());
	strncpy((char *)login.name.data, nick.c_str(), ADHOCCTL_NICKNAME_LEN - 1);
	memcpy(login.game.data, "ULUS10466", sizeof(login.game.data));
	if (Write(sock, &login, sizeof(login))) return sock;
	closesocket(sock);
	return (int)INVALID_SOCKET;
}

bool JoinGroup(int sock, const char *group) {
	SceNetAdhocctlConnectPacketC2S join{};
	join.base.opcode = OPCODE_CONNECT;
	strncpy((char *)join.group.data, group, ADHOCCTL_GROUPNAME_LEN);
	return Write(sock, &join, sizeof(join));
}

Mail *FindMail() {
	for (const uint32_t address : MAIL_ADDRESSES) {
		if (!Memory::IsValidRange(address, sizeof(Mail))) continue;
		Mail *mail = (Mail *)Memory::GetPointerWriteUnchecked(address);
		if (mail->magic == MAIL_MAGIC && mail->version == MAIL_VERSION) return mail;
	}
	return nullptr;
}

// Only players whose fight would be the same meet: same game, same match features, and the
// same rules of Quick Match itself. Another number whenever both devices must do something new.
constexpr uint32_t MATCH_RULES = 4;
uint32_t GameCode() {
	const auto &identity = Tekken6Mods::GameIdentity();
	const uint32_t features = Tekken6Mods::ActiveFeatures() & Tekken6Mods::MATCH_FEATURES;
	sha256_context hash;
	sha256_starts(&hash);
	sha256_update(&hash, identity.data(), (uint32_t)identity.size());
	sha256_update(&hash, (const uint8_t *)&features, sizeof(features));
	sha256_update(&hash, (const uint8_t *)&MATCH_RULES, sizeof(MATCH_RULES));
	uint8_t digest[32];
	sha256_finish(&hash, digest);
	uint32_t code;
	memcpy(&code, digest, sizeof(code));
	return code;
}

uint32_t PlayerID() {
	static const uint32_t id = [] { std::random_device r; return (uint32_t)r() | 1; }();
	return id;
}

namespace {
// --- What the search screen shows. The game draws it in its own window. ----------------

// Other players' names and server names go into the game's text drawing, where % and <
// start commands: only plain characters get there.
template <size_t N> void Put(char (&to)[N], std::string_view text) {
	size_t n = 0;
	for (const char c : text) {
		if (n + 1 >= N) break;
		const bool plain = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || strchr(" .,:-_!?'()/+&\"#$*;=>@^~[]{}|", c);  // the others start commands
		if ((uint8_t)c < 0x80) to[n++] = plain && c ? c : '?';
		else if (((uint8_t)c >> 6) != 2) to[n++] = '?';  // one ? for a whole character
	}
	memset(to + n, 0, N - n);
}
}  // namespace

Screen::Screen(Mail *m, std::string_view title, std::string_view help) : mail(m) {
	Put(mail->title, title);
	Put(mail->help, help);
	mail->number = -1;
	mail->allowed = 0;
	mail->box = 0;
	Size(320, 128);
	for (auto &box : mail->boxes) box = {};
}
Screen &Screen::Row(std::string_view name, std::string_view value) {
	rows_.push_back({ std::string(name), std::string(value) });
	return *this;
}
void Screen::Text(int x, int y, uint32_t color, Align align, std::string_view text, int size, int font) {
	if (text.empty()) return;
	if (hole_[2]) {
		const int width = TextWidth(text) * size / 100, left = align == RIGHT_OF ? x - width : align == CENTER ? x - width / 2 : x;
		if (left < hole_[2] && left + width > hole_[0] && y - 6 < hole_[3] && y + 6 > hole_[1]) return;
	}
	const uint32_t words[] = { color, (uint32_t)x | (uint32_t)y << 10 | (uint32_t)align << 18 | (uint32_t)font << 20 | (uint32_t)size << 24 };
	list_.insert(list_.end(), (const uint8_t *)words, (const uint8_t *)(words + 2));
	list_.insert(list_.end(), text.begin(), text.end());
	list_.push_back(0);
	while (list_.size() % 4) list_.push_back(0);
}

// Of the characters from space to '~' in the game's font for the lists, at size 100 (measured in the game).
static constexpr uint8_t WIDTHS[95] = {
	4, 6, 4, 8, 10, 12, 11, 2, 7, 7, 7, 9, 5, 5, 5, 7, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 5, 5, 8, 9, 8, 10,
	11, 10, 10, 10, 11, 9, 9, 10, 11, 6, 8, 10, 8, 14, 11, 10, 10, 10, 10, 10, 9, 10, 10, 13, 10, 9, 10, 7, 6, 8, 10, 5,
	5, 8, 8, 8, 8, 8, 4, 8, 8, 4, 5, 7, 4, 12, 8, 9, 8, 8, 6, 8, 6, 9, 6, 10, 7, 7, 7, 6, 5, 7, 8,
};
int TextWidth(std::string_view text) {
	int width = 0;
	for (const char c : text) width += c >= ' ' && c <= '~' ? WIDTHS[c - ' '] : 10;
	return width;
}
std::string FitText(std::string_view text, int room) {
	if (TextWidth(text) <= room) return std::string(text);
	while (!text.empty() && TextWidth(text) + TextWidth("..") > room) text.remove_suffix(1);
	while (!text.empty() && text.back() == ' ') text.remove_suffix(1);
	return std::string(text) + "..";
}
void ShowSides(Mail *mail) {
	const bool right = mail->choice[0] != 0;
	Screen screen(mail, "PLAYER SIDE", right ? "You play on the right side. Your opponent has a free choice, too." : "You play on the left side. Your opponent has a free choice, too.");
	screen.Size(320, 80);
	screen.Row("PLAYER 1 SIDE", right ? "" : "YOU").Row("PLAYER 2 SIDE", right ? "YOU" : "").Picked(right);
}
std::string Plain(std::string_view text) {
	char out[128];
	std::string all;
	while (!text.empty()) {
		const size_t end = std::min(text.find('\n'), text.size());
		Put(out, text.substr(0, end));
		all += out;
		if (end < text.size()) all += '\n';
		text.remove_prefix(std::min(end + 1, text.size()));
	}
	return all;
}
void Screen::Keys(uint32_t allowed, std::string_view ok, std::string_view cancel, std::string_view extra, std::string_view extra2) {
	Put(mail->ok, ok);
	Put(mail->cancel, cancel);
	Put(mail->extra, extra);
	Put(mail->extra2, extra2);
	mail->allowed = allowed;
}
Screen::~Screen() {
	for (size_t i = 0; i < rows_.size(); ++i) {  // players and servers can have long names
		const int y = FIRST_ROW + ROW * (int)i, room = 258 - 12;
		const std::string name = FitText(rows_[i].first, room);
		Text(27, y, (int)i == picked_ ? BLUE : WHITE, LEFT_OF, name);
		Text(285, y, GREEN, RIGHT_OF, FitText(rows_[i].second, room - TextWidth(name)));
	}
	constexpr uint32_t LIST_BYTES = 0x1400;
	if (!mail->list || !Memory::IsValidRange(mail->list, LIST_BYTES)) return;
	if (list_.size() > LIST_BYTES - 4) { _dbg_assert_(false); list_.clear(); }
	if (!list_.empty()) memcpy(Memory::GetPointerWriteUnchecked(mail->list), list_.data(), list_.size());
	Memory::WriteUnchecked_U32(0, mail->list + (uint32_t)list_.size());
}

std::string CharacterName(uint8_t character) {
	constexpr uint32_t NAMES = 0x08BE52C0;  // the game's own table
	const uint32_t at = Memory::IsValidAddress(NAMES + 4 * character) ? Memory::ReadUnchecked_U32(NAMES + 4 * character) : 0;
	std::string name;
	for (uint32_t i = 0; i < 20 && Memory::IsValidAddress(at + i); ++i) {
		const char c = (char)Memory::ReadUnchecked_U8(at + i);
		if (!c) break;
		name += c;
	}
	return name;
}
const char *SideName(uint8_t side) { return side ? "PLAYER 2 (RIGHT)" : "PLAYER 1 (LEFT)"; }

void ShowOpponent(Mail *mail, const Match &match, const Choice &own, const char *title, const char *help, uint32_t allowed, int seconds) {
	Screen screen(mail, title, help);
	screen.Row("OPPONENT", match.name).Row("CHARACTER", CharacterName(match.opponent.character));
	if (match.pingMs >= 0.0) screen.Row("PING", StringFromFormat("%d MS  %s", (int)(match.pingMs + 0.5), match.pingMs <= 70 ? "GOOD" : match.pingMs <= 120 ? "OK" : "HIGH"));
	screen.Row("YOU", CharacterName(own.character) + (own.costume ? " (P2 MODEL)" : " (P1 MODEL)")).Row("YOUR SIDE", SideName(own.side));
	screen.Keys(allowed, "ACCEPT", "DECLINE");
	mail->number = seconds;
}

const char *MapName(uint8_t map) {
	switch (map) {
	case 0: return "Mystical Forest";
	case 1: return "High Roller's Club";
	case 2: return "Temple Grounds";
	case 3: return "Cemetery";
	case 4: return "City After Dark";
	case 5: return "Fiesta del Tomate";
	case 6: return "Rustic Asia";
	case 7: return "Manji Valley";
	case 8: return "Noh Theater";
	case 9: return "Fallen Colony";
	case 10: return "Urban War Zone";
	case 11: return "Gargoyle's Perch";
	case 16: return "Lightning Storm";
	case 17: return "Tunnel Disaster";
	case 18: return "Electric Fountain";
	case 19: return "Anger of the Earth";
	case 20: return "Hidden Retreat (Sheep)";
	case 26: return "Practice (Wall On)";
	case 27: return "Practice (Wall Off)";
	case 28: return "Wild Kingdom";
	case 29: return "Hidden Retreat";
	case 30: return "Mishima Estate";
	case 31: return "Azazel's Temple";
	default: return nullptr;
	}
}

void EnterRoom(Mail *mail, const Match &match, const Choice &own) {
	memset(mail->peer, 0, sizeof(mail->peer));
	memcpy(mail->peer, match.mac.data(), match.mac.size());
	memcpy(mail->group, match.room.data(), sizeof(mail->group));
	mail->turned = match.Turned(own);
	mail->turnedFighters = match.TurnedFighters(own);
	const auto fighter = [](const Choice &c) { return (uint8_t)(c.character | (c.costume ? 0x80 : 0)); };
	mail->fighters[match.IsP1() ? 0 : 1] = fighter(own);
	mail->fighters[match.IsP1() ? 1 : 0] = fighter(match.opponent);
	mail->map = 0xFF;
	mail->rounds = 3;
	mail->time = 2;
	mail->role = match.IsP1() ? ROLE_INVITER : ROLE_GUEST;
	mail->enter = 1;
	NOTICE_LOG(Log::sceNet, "Quick Match: entering room %s as player %d, own side %d%s, ping %d ms", match.room.c_str(), match.IsP1() ? 1 : 2,
		own.side + 1, mail->turned ? " (turned view)" : "", (int)(match.pingMs + 0.5));
}

namespace {

constexpr double ENTER_SECONDS = 25.0;    // from both accepting to the battle settings
constexpr double NO_SHOW_SECONDS = 30.0;  // then the same two may try again: often there is nobody else
constexpr double MESSAGE_SECONDS = 6.0;
constexpr double RETRY_SECONDS = 3.0;

// The connection to the Ad Hoc server while searching: its own thread, its own socket.
class Client {
public:
	Client(uint32_t id, const MAC &mac, uint32_t game, uint32_t seed, const Choice &choice, const std::map<uint32_t, double> &blocked)
		: matcher_(id, mac, game, seed, time_now_d(), choice), server_(g_Config.sProAdhocServer), nick_(g_Config.sNickName) {
		for (const auto &[other, until] : blocked) matcher_.Block(other, until);
		// The server does not take two players with one MAC, so this connection has its own
		// (like the GLOBAL chat bridge). The game never sees it: it stays in its own group.
		mac_ = Tekken6Chat::BridgeMAC(mac.data());
		mac_[3] = 'Q';
		thread_ = std::thread([this] { Run(); });
	}
	~Client() {
		quit_ = true;
		if (thread_.joinable()) thread_.join();
	}
	Client(const Client &) = delete;
	Client &operator=(const Client &) = delete;

	// Says goodbye and ends by itself; the destructor then does not have to wait.
	void Finish() { quit_ = true; }
	template <class F> void With(F f) { std::lock_guard<std::mutex> guard(lock_); f(matcher_); }
	bool Connected() const { return connected_; }
	const std::string &Server() const { return server_; }

private:
	void Run() {
		SetCurrentThreadName("T6QuickMatch");
		while (!quit_) {
			const int sock = ConnectServer(server_, nick_, mac_, quit_);
			if (sock != (int)INVALID_SOCKET && !JoinGroup(sock, QUEUE_GROUP)) {
				closesocket(sock);
			} else if (sock != (int)INVALID_SOCKET) {
				INFO_LOG(Log::sceNet, "Quick Match: searching in %s", QUEUE_GROUP);
				connected_ = true;
				Talk(sock);
				connected_ = false;
				shutdown(sock, SD_BOTH);
				closesocket(sock);
			}
			for (double until = time_now_d() + RETRY_SECONDS; !quit_ && time_now_d() < until;) sleep_ms(20, "quick-match-retry");
		}
	}

	static bool SendLine(int sock, const std::string &line) {
		SceNetAdhocctlChatPacketC2S chat{};
		chat.base.opcode = OPCODE_CHAT;
		strncpy(chat.message, line.c_str(), sizeof(chat.message) - 1);
		return Write(sock, &chat, sizeof(chat));
	}
	bool SendAll(int sock) {
		std::vector<std::string> lines;
		{ std::lock_guard<std::mutex> guard(lock_); lines = matcher_.TakeLines(); }
		for (const auto &line : lines) if (!SendLine(sock, line)) return false;
		return true;
	}

	void Talk(int sock) {
		uint8_t rx[2048];
		size_t have = 0;
		double lastPing = time_now_d();
		while (true) {
			const bool leaving = quit_;
			const double now = time_now_d();
			{
				std::lock_guard<std::mutex> guard(lock_);
				matcher_.Step(now);
				if (leaving) matcher_.Bye();
			}
			if (!SendAll(sock) || leaving) return;
			if (now - lastPing >= PSP_ADHOCCTL_PING_TIMEOUT / 1000000.0) {
				const uint8_t opcode = OPCODE_PING;
				if (!Write(sock, &opcode, 1)) return;
				lastPing = now;
			}
			if (IsSocketReady(sock, true, false, nullptr, 10000) <= 0) continue;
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
				default: return;  // Unknown stream: connect again.
				}
				if (have - at < size) break;
				if (rx[at] == OPCODE_CHAT) {
					SceNetAdhocctlChatPacketS2C chat;
					memcpy(&chat, rx + at, sizeof(chat));
					const char *name = (const char *)chat.name.data;
					const std::string shown = Tekken6Chat::Sanitize(std::string_view(name, strnlen(name, sizeof(chat.name.data))), 32);
					std::lock_guard<std::mutex> guard(lock_);
					matcher_.Receive(shown, std::string_view(chat.base.message, strnlen(chat.base.message, sizeof(chat.base.message))), time_now_d());
				}
				at += size;
			}
			memmove(rx, rx + at, have - at);
			have -= at;
		}
	}

	std::mutex lock_;
	Matcher matcher_;  // guarded by lock_
	const std::string server_, nick_;
	MAC mac_{};
	std::atomic<bool> quit_{false}, connected_{false};
	std::thread thread_;
};

enum class Stage {
	OFF,
	SEARCH,    // searching, or an opponent was found
	LEAVING,   // both accepted: the search connection is being closed
	ENTERING,  // on the way into the room, up to the battle settings
	MATCH,     // in the match, with all its rematches
	MESSAGE,   // a message on the search screen
};

// Emu thread only.
struct Session {
	Stage stage = Stage::OFF;
	double since = 0.0;
	std::unique_ptr<Client> client;
	uint32_t startedBefore = 0;
	Choice choice;
	Match match;
	std::string message;
	std::map<uint32_t, double> blocked;  // opponents who never came to the room, or who do not fight on
};
Session g;

void Go(Stage stage) {
	g.stage = stage;
	g.since = time_now_d();
}

void Say(const char *message) {
	if (g.client) g.client->Finish();
	g.message = message;
	Go(Stage::MESSAGE);
}

void Start(const Mail *mail) {
	g.choice = Choice{ mail->choice[0], mail->choice[1], mail->choice[2] };
	g.match = {};
	if (!g.choice.Valid()) return Say("Please choose your character again.");
	if (!g_Config.bEnableWlan) return Say("Networking is off. Turn it on in Settings, Networking.");
	if (!IsUsableMAC(g_Config.sMACAddress)) return Say("Your MAC address can't be used. See Settings, Networking.");
	if (!g_Config.bEnableTekken6Rollback) return Say("Turn on Enable Rollback Netcode in Settings, Networking.");
	std::random_device random;
	SceNetEtherAddr local;
	getLocalMac(&local);
	MAC mac;
	memcpy(mac.data(), local.data, mac.size());
	g.client = std::make_unique<Client>(PlayerID(), mac, GameCode(), (uint32_t)random(), g.choice, g.blocked);
	Go(Stage::SEARCH);
}

void Enter(Mail *mail) {
	EnterRoom(mail, g.match, g.choice);
	g.startedBefore = mail->started;
	Go(Stage::ENTERING);
}

void Search(Mail *mail, uint32_t keys, double now) {
	State state = State::SEARCHING;
	int players = 0, otherGame = 0, seconds = 0, answer = 0;
	bool ready = false, left = false;
	double limit = 0.0;
	g.client->With([&](Matcher &m) {
		if (m.GetState() == State::FOUND) {
			if (m.ButtonsReady(now) && (keys & KEY_OK)) m.Accept(now);
			else if (m.ButtonsReady(now) && (keys & KEY_BACK)) m.Decline(now);
			keys = 0;
		}
		state = m.GetState();
		players = m.PlayersWaiting() + 1;  // with this player
		otherGame = m.OtherGamePlayers();
		seconds = (int)m.SearchSeconds(now);
		answer = (int)std::min(10.0, m.SecondsToAnswer(now) + 0.999);
		ready = m.ButtonsReady(now);
		left = m.OpponentLeft();
		limit = m.PingLimit(now);
		if (state == State::FOUND || state == State::ACCEPTED || state == State::READY) g.match = m.GetMatch();
	});
	switch (state) {
	case State::READY:
		g.client->Finish();
		ShowOpponent(mail, g.match, g.choice, "OPPONENT FOUND", "Starting the match...", 0, -1);
		return Go(Stage::LEAVING);
	case State::STOPPED:
		return Say("The search was stopped, because nobody answered here.");
	case State::FOUND:
		return ShowOpponent(mail, g.match, g.choice, "OPPONENT FOUND", "Do you want to fight this player?", ready ? KEY_OK | KEY_BACK : 0, answer);
	case State::ACCEPTED:
		return ShowOpponent(mail, g.match, g.choice, "OPPONENT FOUND", "Waiting for the opponent...", 0, answer);
	default:
		break;
	}
	if (keys & (KEY_BACK | KEY_START)) {
		g.client->Finish();
		mail->back = keys & KEY_START ? 2 : 1;  // to the Network menu at once, or to the character select
		return Go(Stage::OFF);
	}
	const bool connected = g.client->Connected();
	Screen screen(mail, "QUICK MATCH", !connected ? "Connecting to the ad hoc server..." : left ? "The opponent did not accept. Searching again..." :
		otherGame ? "Players with another game version or other features are waiting, too." :
		limit <= GOOD_PING_MS ? "Looking for an opponent with a ping up to 100 ms." :
		limit <= WIDE_PING_MS ? "Looking for an opponent with a ping up to 180 ms." : "Looking for an opponent with any ping.");
	screen.Row(connected ? "SEARCHING" : "CONNECTING", StringFromFormat("%d:%02d", seconds / 60, seconds % 60))
		.Row("PLAYERS WAITING", connected ? StringFromFormat("%d", players) : "-").Row("SERVER", g.client->Server())
		.Row("YOU", CharacterName(g.choice.character) + (g.choice.costume ? " (P2 MODEL)" : " (P1 MODEL)")).Row("YOUR SIDE", SideName(g.choice.side));
	screen.Keys(KEY_BACK | KEY_START, "", "CANCEL", "NETWORK");
}

}  // namespace

void Poll() {
	if (!(Tekken6Mods::ActiveFeatures() & Tekken6Mods::FEATURE_QUICK_MATCH)) return;
	Mail *mail = FindMail();
	if (!mail) return;
	if (mail->page == PAGE_SIDE && mail->list) ShowSides(mail);
	if (mail->lobby || Tekken6Lobby::Active()) return Tekken6Lobby::Poll(mail);
	if (mail->search) {
		mail->search = 0;
		Start(mail);
	}
	if (g.stage == Stage::OFF) return;

	const double now = time_now_d();
	const uint32_t keys = std::exchange(mail->keys, 0);
	if (mail->left && (g.stage == Stage::SEARCH || g.stage == Stage::LEAVING || g.stage == Stage::MESSAGE)) {
		if (g.client) g.client->Finish();  // the screen is gone, and with it the search
		return Go(Stage::OFF);
	}
	switch (g.stage) {
	case Stage::SEARCH:
		Search(mail, keys, now);
		break;
	case Stage::LEAVING:
		// Many servers take only one connection from one address: the search has to be gone
		// before the game connects.
		if (!g.client->Connected()) Enter(mail);
		break;
	case Stage::ENTERING:
		if (mail->started != g.startedBefore) {
			Go(Stage::MATCH);
		} else if (mail->role == ROLE_OFF) {
			g.blocked[g.match.id] = now + NO_SHOW_SECONDS;
			Go(Stage::OFF);  // this player did not want to wait: the search starts again
		} else if (now - g.since > ENTER_SECONDS) {
			WARN_LOG(Log::sceNet, "Quick Match: the opponent did not come to the room");
			g.blocked[g.match.id] = now + NO_SHOW_SECONDS;
			mail->resume = 1;
			mail->role = ROLE_PLAYED;  // leaves the room and searches again
			mail->enter = 0;
			Go(Stage::OFF);
		}
		break;
	case Stage::MATCH:
		if (mail->role != ROLE_PLAYED) {  // back in the search: nothing of this match stays
			// Somebody chose FIND NEW MATCH: not the same two again at once. After a lost connection they may.
			constexpr uint32_t CHOSEN = 0x100, FIND = 3;
			if ((mail->after & CHOSEN) && ((mail->after & 15) == FIND || (mail->after >> 4 & 15) == FIND)) g.blocked[g.match.id] = now + NO_SHOW_SECONDS;
			Go(Stage::OFF);
		}
		break;
	case Stage::MESSAGE: {
		Screen screen(mail, "QUICK MATCH", g.message);
		screen.Keys(KEY_OK | KEY_BACK, "OK", "BACK");
		if (keys || now - g.since > MESSAGE_SECONDS) {
			mail->back = 1;
			Go(Stage::OFF);
		}
		break;
	}
	default:
		break;
	}
}

void Shutdown() {
	Tekken6Lobby::Shutdown();
	g.client.reset();
	g = {};
}

}  // namespace Tekken6QuickMatch
