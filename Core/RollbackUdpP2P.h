// Copyright (c) 2026- PPSSPP RollbackPSPTekken Project.
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 2.0 or later versions.

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <deque>
#include <mutex>
#include <random>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "Common/TimeUtil.h"
#include "Core/Tekken6RollbackInput.h"

namespace Tekken6Rollback {

// Host control message (32 bytes, distinct from 20, 24, 40, 80, 96, 116, 144)
// exchanged over the existing TCP relay control channel to establish a direct
// UDP P2P connection (LAN or NAT hole-punched). Older builds ignore it cleanly.
struct UdpEndpointOffer {
	static constexpr size_t BYTES = 32;
	using Packet = std::array<uint8_t, BYTES>;
	uint64_t sessionTag = 0;
	uint32_t publicIP = 0;   // network byte order
	uint16_t publicPort = 0; // network byte order
	uint32_t localIP = 0;    // network byte order
	uint16_t localPort = 0;  // network byte order

	bool Encode(Packet *out) const {
		if (!out || !sessionTag) return false;
		Packet p{};
		p[0] = 'T'; p[1] = '6'; p[2] = 'U'; p[3] = 'P';
		p[4] = 1;
		WriteWord(p.data() + 8, uint32_t(sessionTag));
		WriteWord(p.data() + 12, uint32_t(sessionTag >> 32));
		std::memcpy(p.data() + 16, &publicIP, 4);
		std::memcpy(p.data() + 20, &publicPort, 2);
		std::memcpy(p.data() + 22, &localIP, 4);
		std::memcpy(p.data() + 26, &localPort, 2);
		*out = p;
		return true;
	}

	static bool Decode(const uint8_t *bytes, size_t size, UdpEndpointOffer *out) {
		if (!bytes || !out || size != BYTES) return false;
		if (bytes[0] != 'T' || bytes[1] != '6' || bytes[2] != 'U' || bytes[3] != 'P' || bytes[4] != 1) return false;
		if (bytes[5] || bytes[6] || bytes[7]) return false;
		if (bytes[28] || bytes[29] || bytes[30] || bytes[31]) return false;
		UdpEndpointOffer offer;
		offer.sessionTag = uint64_t(ReadWord(bytes + 8)) | (uint64_t(ReadWord(bytes + 12)) << 32);
		if (!offer.sessionTag) return false;
		std::memcpy(&offer.publicIP, bytes + 16, 4);
		std::memcpy(&offer.publicPort, bytes + 20, 2);
		std::memcpy(&offer.localIP, bytes + 22, 4);
		std::memcpy(&offer.localPort, bytes + 26, 2);
		*out = offer;
		return true;
	}
};

// Host control message (32 bytes, as the offer, which older builds do not take for one and ignore):
// whether this player has the direct connection switched on. Older builds never send it.
struct DirectSettingMessage {
	static constexpr size_t BYTES = 32;
	using Packet = std::array<uint8_t, BYTES>;
	bool enabled = false;
	Packet Encode() const {
		Packet p{};
		p[0] = 'T'; p[1] = '6'; p[2] = 'U'; p[3] = 'S';
		p[4] = 1;
		p[5] = enabled ? 1 : 0;
		return p;
	}
	static bool Decode(const uint8_t *bytes, size_t size, DirectSettingMessage *out) {
		if (!bytes || !out || size != BYTES) return false;
		if (bytes[0] != 'T' || bytes[1] != '6' || bytes[2] != 'U' || bytes[3] != 'S' || bytes[4] != 1 || bytes[5] > 1) return false;
		for (size_t i = 6; i < BYTES; ++i) if (bytes[i]) return false;
		out->enabled = bytes[5] == 1;
		return true;
	}
};

// Direct UDP P2P transport sidecar with RFC 5389 STUN discovery, simultaneous
// LAN + WAN NAT hole-punching, 3-frame input redundancy, and automatic silent
// fallback to the existing TCP relay if UDP is blocked or times out.
class UdpP2P {
public:
	static constexpr size_t MAX_INPUT_PAYLOAD = 320;
	static constexpr size_t MAX_CONTROL_PAYLOAD = 256;
	static constexpr size_t REDUNDANCY_COUNT = 3;
	static constexpr double CONNECT_TIMEOUT_SEC = 1.5;
	static constexpr double HELLO_SEC = 0.25;          // asks the other side for an answer this often
	static constexpr double SILENT_PATH_SEC = 0.6;     // then another address that answers is taken
	static constexpr double STUN_AGAIN_SEC = 8.0;      // while there is no direct connection
	static constexpr double FAILED_SEC = 6.0;          // without one for this long: tell the player
	static constexpr double IDLE_SEC = 180.0;          // kept open after the last fight

	// What the player and the report are told.
	enum class State : uint8_t { OFF, TRYING, CONNECTED, PEER_OFF, FAILED, PEER_UNKNOWN };
	struct StunHost { uint32_t ipHostOrder; uint16_t port; };
	struct Event { double at = 0.0; const char *what = ""; };  // never an address
	static constexpr size_t MOST_EVENTS = 40;

	struct InputDatagram {
		std::array<uint8_t, MAX_INPUT_PAYLOAD> bytes{};
		size_t size = 0;
	};
	struct ControlDatagram {
		std::array<uint8_t, MAX_CONTROL_PAYLOAD> bytes{};
		size_t size = 0;
	};
	struct Stats {
		bool active = false;
		bool connected = false;
		bool directLan = false;
		bool stunResolved = false;
		uint64_t inputsSent = 0;
		uint64_t inputsReceived = 0;
		uint64_t controlsSent = 0;
		uint64_t controlsReceived = 0;
		uint32_t connects = 0, drops = 0, moves = 0, stunRounds = 0;  // of this round, as every round has a session of its own
		bool peerKnown = false, peerEnabled = false;
		bool strictRouter = false;  // another outside port for every destination
		State state = State::OFF;
	};
	static const char *StateText(State state) {
		switch (state) {
		case State::OFF: return "off";
		case State::TRYING: return "Trying the direct connection";
		case State::CONNECTED: return "Direct connected";
		case State::PEER_OFF: return "The other player has it off";
		case State::FAILED: return "Direct connection failed";
		case State::PEER_UNKNOWN: return "Direct connection: unknown (the other player may have it off or an older version)";
		}
		return "";
	}

	static UdpP2P &Global() {
		static UdpP2P instance;
		return instance;
	}

	void Start(uint64_t sessionTag) {
		std::lock_guard<std::mutex> lock(mutex_);
		if (!sessionTag) return;
		const double now = time_now_d();
		usedAt_ = now;
		if (active_ && sessionTag_ == sessionTag && IsValidSock(sock_)) return;
		// The bound socket stays for the next match, with its hole in the router. What is known about
		// addresses does not: the router may have given the socket another outside port meanwhile, and
		// inputs must never go to the last opponent.
		if (!active_ || !IsValidSock(sock_)) {
			CloseLocked();
			SockType s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
			if (!IsValidSock(s)) return;
			SetNonBlocking(s);
			sockaddr_in bindAddr{};
			bindAddr.sin_family = AF_INET;
			bindAddr.sin_addr.s_addr = htonl(INADDR_ANY);
			bindAddr.sin_port = 0;
			sockaddr_in actual{};
			socklen_t actualLen = sizeof(actual);
			if (::bind(s, reinterpret_cast<sockaddr *>(&bindAddr), sizeof(bindAddr)) != 0 ||
				::getsockname(s, reinterpret_cast<sockaddr *>(&actual), &actualLen) != 0) {
				CloseSock(s);
				return;
			}
			sock_ = s;
			localPort_ = actual.sin_port;
		}
		active_ = true;
		sessionTag_ = sessionTag;
		localIP_ = DiscoverLocalIPv4();  // Wi-Fi can have changed since the last match
		connected_.store(false, std::memory_order_relaxed);
		peerAddr_ = {};
		peerAddrValid_ = directLan_ = false;
		candidate_ = {};
		candidateAt_ = 0.0;
		peerPublicIP_ = peerLocalIP_ = 0;
		peerPublicPort_ = peerLocalPort_ = 0;
		answeredAt_ = lastPunchTx_ = lastHelloTx_ = 0.0;
		startedAt_ = lostAt_ = now;
		peerKnown_ = peerEnabled_ = strictRouter_ = false;
		recentInputs_.clear();
		rxInputs_.clear();
		rxControls_.clear();
		std::fill(std::begin(recentInputSigs_), std::end(recentInputSigs_), 0);
		inputsSent_ = inputsReceived_ = controlsSent_ = controlsReceived_ = 0;
		connects_ = drops_ = moves_ = stunRounds_ = 0;
		events_.clear();
		NoteLocked(now, "round starts");
		AskPublicAddressLocked(now);
	}

	void Stop() {
		std::lock_guard<std::mutex> lock(mutex_);
		CloseLocked();
	}

	bool IsActive() const {
		std::lock_guard<std::mutex> lock(mutex_);
		return active_;
	}

	bool IsConnected() const {
		return connected_.load(std::memory_order_relaxed);
	}

	bool BuildLocalOffer(UdpEndpointOffer *out) const {
		std::lock_guard<std::mutex> lock(mutex_);
		if (!active_ || !out || !sessionTag_) return false;
		out->sessionTag = sessionTag_;
		out->publicIP = publicIP_;
		out->publicPort = publicPort_;
		out->localIP = localIP_;
		out->localPort = localPort_;
		return true;
	}

	// The other player's app told whether it has the direct connection on.
	void ReceivePeerSetting(bool enabled) {
		std::lock_guard<std::mutex> lock(mutex_);
		if (!active_) return;
		if (!peerKnown_ || peerEnabled_ != enabled) NoteLocked(time_now_d(), enabled ? "the other player has it on" : "the other player has it off");
		peerKnown_ = true;
		peerEnabled_ = enabled;
	}

	void ReceivePeerOffer(const UdpEndpointOffer &offer) {
		std::lock_guard<std::mutex> lock(mutex_);
		if (!active_ || offer.sessionTag != sessionTag_) return;
		peerKnown_ = peerEnabled_ = true;  // only who has it on sends one
		if (offer.publicIP && offer.publicPort) {
			peerPublicIP_ = offer.publicIP;
			peerPublicPort_ = offer.publicPort;
		}
		if (offer.localIP && offer.localPort) {
			peerLocalIP_ = offer.localIP;
			peerLocalPort_ = offer.localPort;
		}
		if (!connected_.load(std::memory_order_relaxed)) SendPunchLocked(time_now_d());
	}

	// Non-blocking poll: drains incoming STUN, hole-punch, input, and control packets.
	void Poll() {
		std::lock_guard<std::mutex> lock(mutex_);
		PollLocked(time_now_d());
	}
	// Every picture, also between rounds and matches: nothing else would keep the router's port open there
	// or answer the other side. Some minutes after the last fight the socket is closed.
	void PollIdle() {
		std::lock_guard<std::mutex> lock(mutex_);
		if (!active_) return;
		const double now = time_now_d();
		if (now - usedAt_ > IDLE_SEC) return CloseLocked();
		if (now - polledAt_ >= 0.05) PollLocked(now);
	}

	// Mirror a native Tekken input payload over direct UDP P2P with 3-frame redundancy.
	bool MirrorInput(const uint8_t *bytes, size_t size) {
		if (!bytes || !size || size > MAX_INPUT_PAYLOAD) return false;
		if (!connected_.load(std::memory_order_relaxed)) return false;
		std::lock_guard<std::mutex> lock(mutex_);
		if (!active_ || !IsValidSock(sock_) || !peerAddrValid_ || !connected_.load(std::memory_order_relaxed)) return false;

		InputDatagram item;
		std::memcpy(item.bytes.data(), bytes, size);
		item.size = size;
		recentInputs_.push_back(item);
		while (recentInputs_.size() > REDUNDANCY_COUNT) recentInputs_.pop_front();

		uint8_t pkt[1200];
		size_t pos = 0;
		pkt[0] = 'T'; pkt[1] = '6'; pkt[2] = 'U'; pkt[3] = 'I';
		pkt[4] = (uint8_t)recentInputs_.size();
		pkt[5] = pkt[6] = pkt[7] = 0;
		WriteWord(pkt + 8, uint32_t(sessionTag_));
		WriteWord(pkt + 12, uint32_t(sessionTag_ >> 32));
		pos = 16;
		// Pack oldest -> newest so receiver processes them in chronological order.
		for (const auto &entry : recentInputs_) {
			if (pos + 2 + entry.size > sizeof(pkt)) break;
			pkt[pos] = uint8_t(entry.size & 0xFF);
			pkt[pos + 1] = uint8_t(entry.size >> 8);
			std::memcpy(pkt + pos + 2, entry.bytes.data(), entry.size);
			pos += 2 + entry.size;
		}
		const int sent = ::sendto(sock_, reinterpret_cast<const char *>(pkt), (int)pos, 0,
			reinterpret_cast<const sockaddr *>(&peerAddr_), sizeof(peerAddr_));
		if (sent > 0) {
			++inputsSent_;
			return true;
		}
		return false;
	}

	bool SendControl(const uint8_t *bytes, size_t size) {
		if (!bytes || !size || size > MAX_CONTROL_PAYLOAD) return false;
		if (!connected_.load(std::memory_order_relaxed)) return false;
		std::lock_guard<std::mutex> lock(mutex_);
		if (!active_ || !IsValidSock(sock_) || !peerAddrValid_ || !connected_.load(std::memory_order_relaxed)) return false;

		uint8_t pkt[16 + MAX_CONTROL_PAYLOAD];
		pkt[0] = 'T'; pkt[1] = '6'; pkt[2] = 'U'; pkt[3] = 'C';
		pkt[4] = uint8_t(size & 0xFF);
		pkt[5] = uint8_t(size >> 8);
		pkt[6] = pkt[7] = 0;
		WriteWord(pkt + 8, uint32_t(sessionTag_));
		WriteWord(pkt + 12, uint32_t(sessionTag_ >> 32));
		std::memcpy(pkt + 16, bytes, size);
		const int sent = ::sendto(sock_, reinterpret_cast<const char *>(pkt), (int)(16 + size), 0,
			reinterpret_cast<const sockaddr *>(&peerAddr_), sizeof(peerAddr_));
		if (sent > 0) {
			++controlsSent_;
			return true;
		}
		return false;
	}

	bool PopInput(InputDatagram *out) {
		std::lock_guard<std::mutex> lock(mutex_);
		if (!out || rxInputs_.empty()) return false;
		*out = rxInputs_.front();
		rxInputs_.pop_front();
		return true;
	}

	bool PopControl(ControlDatagram *out) {
		std::lock_guard<std::mutex> lock(mutex_);
		if (!out || rxControls_.empty()) return false;
		*out = rxControls_.front();
		rxControls_.pop_front();
		return true;
	}

	Stats GetStats() const {
		std::lock_guard<std::mutex> lock(mutex_);
		return {
			active_,
			connected_.load(std::memory_order_relaxed),
			directLan_,
			publicIP_ != 0 && publicPort_ != 0,
			inputsSent_,
			inputsReceived_,
			controlsSent_,
			controlsReceived_,
			connects_, drops_, moves_, stunRounds_,
			peerKnown_, peerEnabled_,
			strictRouter_,
			StateLocked(time_now_d()),
		};
	}
	// What happened in this round, with the seconds since its start.
	std::vector<Event> Events() const {
		std::lock_guard<std::mutex> lock(mutex_);
		std::vector<Event> all(events_.begin(), events_.end());
		for (auto &event : all) event.at -= startedAt_;
		return all;
	}
	// Unit tests have a server of their own.
	void UseStunHosts(std::vector<StunHost> hosts) {
		std::lock_guard<std::mutex> lock(mutex_);
		stunHosts_ = std::move(hosts);
	}

private:
#ifdef _WIN32
	using SockType = SOCKET;
	static constexpr SockType kInvalidSock = INVALID_SOCKET;
	static bool IsValidSock(SockType s) { return s != INVALID_SOCKET; }
	static void CloseSock(SockType s) { ::closesocket(s); }
	static void SetNonBlocking(SockType s) {
		u_long nb = 1;
		::ioctlsocket(s, FIONBIO, &nb);
	}
#else
	using SockType = int;
	static constexpr SockType kInvalidSock = -1;
	static bool IsValidSock(SockType s) { return s >= 0; }
	static void CloseSock(SockType s) { ::close(s); }
	static void SetNonBlocking(SockType s) {
		const int flags = ::fcntl(s, F_GETFL, 0);
		if (flags >= 0) ::fcntl(s, F_SETFL, flags | O_NONBLOCK);
	}
#endif

	static uint32_t DiscoverLocalIPv4() {
		SockType probe = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
		if (!IsValidSock(probe)) return 0;
		sockaddr_in dst{};
		dst.sin_family = AF_INET;
		dst.sin_port = htons(53);
		dst.sin_addr.s_addr = htonl(0x08080808u); // 8.8.8.8 (no packet sent)
		uint32_t ip = 0;
		if (::connect(probe, reinterpret_cast<sockaddr *>(&dst), sizeof(dst)) == 0) {
			sockaddr_in local{};
			socklen_t len = sizeof(local);
			if (::getsockname(probe, reinterpret_cast<sockaddr *>(&local), &len) == 0) {
				ip = local.sin_addr.s_addr;
			}
		}
		CloseSock(probe);
		return ip;
	}

	static bool IsPrivateIPv4(uint32_t ipNetOrder) {
		const uint32_t ip = ntohl(ipNetOrder);
		const uint8_t a = uint8_t(ip >> 24);
		const uint8_t b = uint8_t((ip >> 16) & 0xFF);
		return a == 10 || a == 127 || (a == 172 && b >= 16 && b <= 31) || (a == 192 && b == 168);
	}

	static bool Same(const sockaddr_in &a, const sockaddr_in &b) { return a.sin_addr.s_addr == b.sin_addr.s_addr && a.sin_port == b.sin_port; }
	void NoteLocked(double now, const char *what) {
		if (events_.size() < MOST_EVENTS) events_.push_back({ now, what });
	}
	State StateLocked(double now) const {
		if (!active_) return State::OFF;
		if (connected_.load(std::memory_order_relaxed)) return State::CONNECTED;
		if (peerKnown_ && !peerEnabled_) return State::PEER_OFF;
		if (now - std::max(startedAt_, lostAt_) < FAILED_SEC) return State::TRYING;
		return peerKnown_ ? State::FAILED : State::PEER_UNKNOWN;
	}

	void PollLocked(double now) {
		if (!active_ || !IsValidSock(sock_)) return;
		polledAt_ = now;
		uint8_t buf[1400];
		for (int iter = 0; iter < 64; ++iter) {
			sockaddr_in from{};
			socklen_t fromLen = sizeof(from);
			const int n = ::recvfrom(sock_, reinterpret_cast<char *>(buf), sizeof(buf), 0,
				reinterpret_cast<sockaddr *>(&from), &fromLen);
			if (n <= 0) break;
			HandlePacketLocked(buf, (size_t)n, from, now);
		}

		if (connected_.load(std::memory_order_relaxed) && now - answeredAt_ > CONNECT_TIMEOUT_SEC) {
			// The relay has every input too, so the fight goes on. Both sides may have new addresses now.
			connected_.store(false, std::memory_order_relaxed);
			peerAddrValid_ = directLan_ = false;
			lostAt_ = now;
			++drops_;
			NoteLocked(now, "dropped: no answer");
			AskPublicAddressLocked(now);
		}
		const bool connected = connected_.load(std::memory_order_relaxed);
		if (!publicIP_ && stunAttempts_ < 4 && now - lastStunTx_ >= 0.4) SendStunRequestsLocked(now);
		else if (!connected && now - stunRoundAt_ >= STUN_AGAIN_SEC) AskPublicAddressLocked(now);

		if (connected) {
			if (now - lastHelloTx_ >= HELLO_SEC) SendQuestionLocked(peerAddr_, now);
		} else if ((peerPublicIP_ || peerLocalIP_) && now - lastPunchTx_ >= (now - std::max(startedAt_, lostAt_) < 20.0 ? 0.10 : 0.50)) {
			SendPunchLocked(now);
		}
	}

	// This device's outside address, new: the old one is not told to anybody meanwhile.
	void AskPublicAddressLocked(double now) {
		publicIP_ = 0;
		publicPort_ = 0;
		std::random_device random;
		for (size_t i = 0; i < sizeof(stunTxId_); i += 4) {
			const uint32_t word = (uint32_t)random() ^ (uint32_t)(++stunCount_ * 2654435761u);
			std::memcpy(stunTxId_ + i, &word, 4);
		}
		stunAttempts_ = 0;
		stunRoundAt_ = now;
		++stunRounds_;
		SendStunRequestsLocked(now);
	}

	void CloseLocked() {
		if (IsValidSock(sock_)) {
			CloseSock(sock_);
			sock_ = kInvalidSock;
		}
		active_ = false;
		connected_.store(false, std::memory_order_relaxed);
		peerAddrValid_ = false;
		directLan_ = false;
		sessionTag_ = 0;
		recentInputs_.clear();
		rxInputs_.clear();
		rxControls_.clear();
	}

	void SendStunRequestsLocked(double now) {
		// RFC 5389 STUN Binding Request (20 bytes).
		uint8_t req[20]{};
		req[0] = 0x00; req[1] = 0x01; // Binding Request
		req[2] = 0x00; req[3] = 0x00; // Length 0
		req[4] = 0x21; req[5] = 0x12; req[6] = 0xA4; req[7] = 0x42; // Magic Cookie
		std::memcpy(req + 8, stunTxId_, 12);

		// Well-known public STUN IPv4 endpoints (Google & Cloudflare) — zero blocking DNS.
		static constexpr StunHost kStunHosts[] = {
			{ 0x4A7DFA81u, 19302 }, // 74.125.250.129 (stun.l.google.com)
			{ 0x8EFA527Fu, 19302 }, // 142.250.82.127 (stun1.l.google.com)
			{ 0xA29FCF00u, 3478  }, // 162.159.207.0  (stun.cloudflare.com)
		};
		const auto send = [&](const StunHost &h) {
			sockaddr_in dst{};
			dst.sin_family = AF_INET;
			dst.sin_addr.s_addr = htonl(h.ipHostOrder);
			dst.sin_port = htons(h.port);
			::sendto(sock_, reinterpret_cast<const char *>(req), sizeof(req), 0,
				reinterpret_cast<const sockaddr *>(&dst), sizeof(dst));
		};
		if (stunHosts_.empty()) for (const auto &h : kStunHosts) send(h);
		else for (const auto &h : stunHosts_) send(h);
		lastStunTx_ = now;
		++stunAttempts_;
	}

	// Kind 1 is a question, every build answers it with kind 2. Since v1.0.8 the answer brings back the
	// question's number: older builds also send kind 2 unasked, and that proves less.
	void SendQuestionLocked(const sockaddr_in &dst, double now) {
		SendHelloToLocked(dst, 1, ++question_);
		lastHelloTx_ = now;
	}
	void SendHelloToLocked(const sockaddr_in &dst, uint8_t kind, uint16_t number) {
		uint8_t pkt[16]{};
		pkt[0] = 'T'; pkt[1] = '6'; pkt[2] = 'U'; pkt[3] = 'H';
		pkt[4] = kind;
		pkt[5] = uint8_t(number); pkt[6] = uint8_t(number >> 8);
		pkt[7] = 1;
		WriteWord(pkt + 8, uint32_t(sessionTag_));
		WriteWord(pkt + 12, uint32_t(sessionTag_ >> 32));
		::sendto(sock_, reinterpret_cast<const char *>(pkt), sizeof(pkt), 0,
			reinterpret_cast<const sockaddr *>(&dst), sizeof(dst));
	}

	void SendPunchLocked(double now) {
		if (peerLocalIP_ && peerLocalPort_) {
			sockaddr_in dst{};
			dst.sin_family = AF_INET;
			dst.sin_addr.s_addr = peerLocalIP_;
			dst.sin_port = peerLocalPort_;
			SendQuestionLocked(dst, now);
		}
		if (peerPublicIP_ && peerPublicPort_ &&
			(peerPublicIP_ != peerLocalIP_ || peerPublicPort_ != peerLocalPort_)) {
			sockaddr_in dst{};
			dst.sin_family = AF_INET;
			dst.sin_addr.s_addr = peerPublicIP_;
			dst.sin_port = peerPublicPort_;
			SendQuestionLocked(dst, now);
		}
		lastPunchTx_ = now;
	}

	void HandlePacketLocked(const uint8_t *buf, size_t n, const sockaddr_in &from, double now) {
		// 1. Check RFC 5389 STUN Binding Response (0x0101 + magic cookie 0x2112A442).
		if (n >= 20 && buf[0] == 0x01 && buf[1] == 0x01 &&
			buf[4] == 0x21 && buf[5] == 0x12 && buf[6] == 0xA4 && buf[7] == 0x42 &&
			std::memcmp(buf + 8, stunTxId_, 12) == 0) {
			ParseStunResponseLocked(buf, n, now);
			return;
		}
		if (n < 16 || buf[0] != 'T' || buf[1] != '6' || buf[2] != 'U') return;
		const uint64_t tag = uint64_t(ReadWord(buf + 8)) | (uint64_t(ReadWord(buf + 12)) << 32);
		if (tag != sessionTag_) return;

		if (buf[3] == 'H') {
			if (buf[4] == 1) {
				const bool numbered = buf[7] == 1;
				SendHelloToLocked(from, 2, numbered ? uint16_t(buf[5] | buf[6] << 8) : 0);
			} else if (buf[4] == 2) {
				// Only an answer to a question of the last seconds proves that both directions work.
				if (buf[7] != 1 || uint16_t(question_ - uint16_t(buf[5] | buf[6] << 8)) < 64) AnsweredLocked(from, now);
			}
		}
		// The other side can come from a new address (its router changed the port, or the home network is
		// there after all). It is asked first, and taken only when it answers.
		const bool known = connected_.load(std::memory_order_relaxed) && Same(from, peerAddr_);
		const bool answer = buf[3] == 'H' && buf[4] == 2;  // no question for an answer, or it would never end
		if (!known && !answer && (!Same(from, candidate_) || now - candidateAt_ >= 0.10)) {
			candidate_ = from;
			candidateAt_ = now;
			SendHelloToLocked(from, 1, ++question_);
		}

		if (buf[3] == 'I') {
			const uint8_t count = buf[4];
			size_t pos = 16;
			for (uint8_t i = 0; i < count && i < 6 && pos + 2 <= n; ++i) {
				const size_t len = size_t(buf[pos]) | (size_t(buf[pos + 1]) << 8);
				pos += 2;
				if (!len || len > MAX_INPUT_PAYLOAD || pos + len > n) break;
				// R27: Deduplicate 3x redundant UDP inputs before queuing/decoding.
				uint64_t sig = 14695981039346656037ULL ^ (uint64_t)len;
				for (size_t b = 0; b < len; ++b) {
					sig ^= (uint64_t)buf[pos + b];
					sig *= 1099511628211ULL;
				}
				bool duplicate = false;
				for (uint64_t prev : recentInputSigs_) {
					if (prev == sig && sig != 0) { duplicate = true; break; }
				}
				if (!duplicate) {
					recentInputSigs_[recentInputSigPos_++ & 31] = sig;
					if (rxInputs_.size() < 128) {
						InputDatagram item;
						std::memcpy(item.bytes.data(), buf + pos, len);
						item.size = len;
						rxInputs_.push_back(item);
					}
					++inputsReceived_;
				}
				pos += len;
			}
		} else if (buf[3] == 'C') {
			const size_t len = size_t(buf[4]) | (size_t(buf[5]) << 8);
			if (len > 0 && len <= MAX_CONTROL_PAYLOAD && 16 + len <= n && rxControls_.size() < 64) {
				ControlDatagram item;
				std::memcpy(item.bytes.data(), buf + 16, len);
				item.size = len;
				rxControls_.push_back(item);
				++controlsReceived_;
			}
		}
	}

	void AnsweredLocked(const sockaddr_in &from, double now) {
		const bool connected = connected_.load(std::memory_order_relaxed), lan = IsPrivateIPv4(from.sin_addr.s_addr);
		if (connected && Same(from, peerAddr_)) {
			answeredAt_ = now;
			return;
		}
		// While the present way works only the home network is better.
		if (connected && now - answeredAt_ < SILENT_PATH_SEC && !(lan && !directLan_)) return;
		peerAddr_ = from;
		peerAddrValid_ = true;
		directLan_ = lan;
		answeredAt_ = now;
		if (connected) {
			++moves_;
			NoteLocked(now, lan ? "changed to the home network" : "the other player's address changed, followed");
			return;
		}
		++connects_;
		NoteLocked(now, drops_ ? "connected again" : lan ? "connected in the home network" : "connected over the internet");
		connected_.store(true, std::memory_order_relaxed);
	}

	void ParseStunResponseLocked(const uint8_t *buf, size_t n, double now) {
		size_t pos = 20;
		while (pos + 4 <= n) {
			const uint16_t attrType = uint16_t((buf[pos] << 8) | buf[pos + 1]);
			const uint16_t attrLen = uint16_t((buf[pos + 2] << 8) | buf[pos + 3]);
			pos += 4;
			if (pos + attrLen > n) break;
			if ((attrType == 0x0020 || attrType == 0x0001) && attrLen >= 8 && buf[pos + 1] == 0x01) {
				uint16_t port = uint16_t((buf[pos + 2] << 8) | buf[pos + 3]);
				uint32_t ip = (uint32_t(buf[pos + 4]) << 24) | (uint32_t(buf[pos + 5]) << 16) |
					(uint32_t(buf[pos + 6]) << 8) | uint32_t(buf[pos + 7]);
				if (attrType == 0x0020) { // XOR-MAPPED-ADDRESS
					port ^= 0x2112u;
					ip ^= 0x2112A442u;
				}
				if (publicIP_) {  // from the next server
					if (publicPort_ != htons(port) && !strictRouter_) { strictRouter_ = true; NoteLocked(now, "this router uses another port for every address"); }
					return;
				}
				publicIP_ = htonl(ip);
				publicPort_ = htons(port);
				return;
			}
			pos += (attrLen + 3u) & ~3u;
		}
	}

	mutable std::mutex mutex_;
	SockType sock_ = kInvalidSock;
	bool active_ = false;
	std::atomic<bool> connected_{false};
	bool peerAddrValid_ = false;
	bool directLan_ = false;
	uint64_t sessionTag_ = 0;
	uint32_t localIP_ = 0, publicIP_ = 0;
	uint16_t localPort_ = 0, publicPort_ = 0;
	uint32_t peerLocalIP_ = 0, peerPublicIP_ = 0;
	uint16_t peerLocalPort_ = 0, peerPublicPort_ = 0;
	sockaddr_in peerAddr_{};
	uint8_t stunTxId_[12]{};
	sockaddr_in candidate_{};      // another address of the other side, asked but without an answer yet
	double candidateAt_ = 0.0;
	double answeredAt_ = 0.0;      // the other side answered a question over peerAddr_
	double lastStunTx_ = 0.0, lastPunchTx_ = 0.0, lastHelloTx_ = 0.0, stunRoundAt_ = 0.0;
	double usedAt_ = 0.0, polledAt_ = 0.0, startedAt_ = 0.0, lostAt_ = 0.0;
	int stunAttempts_ = 0;
	uint32_t stunCount_ = 0;
	uint16_t question_ = 0;
	bool peerKnown_ = false, peerEnabled_ = false, strictRouter_ = false;
	uint32_t connects_ = 0, drops_ = 0, moves_ = 0, stunRounds_ = 0;
	std::deque<Event> events_;
	std::vector<StunHost> stunHosts_;
	std::deque<InputDatagram> recentInputs_;
	uint64_t recentInputSigs_[32]{};
	uint32_t recentInputSigPos_ = 0;
	std::deque<InputDatagram> rxInputs_;
	std::deque<ControlDatagram> rxControls_;
	uint64_t inputsSent_ = 0, inputsReceived_ = 0;
	uint64_t controlsSent_ = 0, controlsReceived_ = 0;
};

}  // namespace Tekken6Rollback
