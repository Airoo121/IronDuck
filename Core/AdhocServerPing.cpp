#include "Core/AdhocServerPing.h"

#include <algorithm>
#include <thread>

#include "Common/Net/Resolve.h"
#include "Common/Net/SocketCompat.h"
#include "Common/StringUtils.h"
#include "Common/Thread/ThreadUtil.h"
#include "Common/TimeUtil.h"
#include "Core/HLE/proAdhoc.h"

#include "ext/aemu_postoffice/ext/enet/enet.h"

static constexpr double AGAIN_SECONDS = 60.0, ANSWER_SECONDS = 1.5, BETWEEN_SECONDS = 0.1;
static constexpr int TRIES = 3;

struct Known { AdhocServerPinger::Result result; double at = 0.0; };
static std::mutex g_pingLock;
static std::map<std::string, Known> g_pings;

// How long the server took to accept a connection: one way there and back. -1: no answer.
static double ConnectSeconds(const sockaddr_in &address, const std::atomic<bool> &quit) {
	const int sock = (int)socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (sock == (int)INVALID_SOCKET) return -1.0;
	changeBlockingMode(sock, 1);
	setSockNoSIGPIPE(sock, 1);
	const double start = time_now_d();
	double took = -1.0;
	const int status = connect(sock, (const sockaddr *)&address, sizeof(address));
	if (status == 0) took = time_now_d() - start;
	else if (connectInProgress(socket_errno)) {
		while (!quit && time_now_d() - start < ANSWER_SECONDS) {
			int error = 0;
			const int ready = IsSocketReady(sock, false, true, &error, 20000);
			if (ready < 0) break;
			if (ready == 0) continue;
			const double now = time_now_d();
			sockaddr_in peer{};
			socklen_t size = sizeof(peer);
			if (getpeername(sock, (sockaddr *)&peer, &size) == 0) took = now - start;
			break;
		}
	}
	closesocket(sock);
	return took;
}

static bool AnswersUdp(const sockaddr_in &address, double seconds, const std::atomic<bool> &quit) {
	if (enet_initialize() != 0) return false;
	bool answers = false;
	if (ENetHost *host = enet_host_create(nullptr, 1, 1, 0, 0)) {
		ENetAddress to{};
		// The library is built for both kinds of addresses: this is IPv4 inside IPv6.
		uint8_t *bytes = (uint8_t *)&to.host;
		static_assert(sizeof(to.host) == 16, "ENet with IPv6");
		bytes[10] = bytes[11] = 0xFF;
		memcpy(bytes + 12, &address.sin_addr, 4);
		to.port = ntohs(address.sin_port);
		if (ENetPeer *peer = enet_host_connect(host, &to, 1, 0)) {
			const double start = time_now_d();
			while (!quit && !answers && time_now_d() - start < seconds) {
				ENetEvent event{};
				const int got = enet_host_service(host, &event, 20);
				if (got < 0) break;
				if (got > 0 && event.type == ENET_EVENT_TYPE_CONNECT) answers = true;
				else if (got > 0 && event.type != ENET_EVENT_TYPE_NONE) break;
			}
			enet_peer_disconnect_now(peer, 0);
		}
		enet_host_destroy(host);
	}
	enet_deinitialize();
	return answers;
}

AdhocServerPinger::Result AdhocServerPinger::Measure(const Server &server, const std::atomic<bool> &quit) {
	Result result;
	result.state = Result::State::NO_ANSWER;
	addrinfo *resolved = nullptr;
	std::string error;
	if (!net::DNSResolve(server.host, "", &resolved, error, net::DNSType::IPV4) || !resolved) {
		if (resolved) net::DNSResolveFree(resolved);
		return result;
	}
	sockaddr_in address = *(const sockaddr_in *)resolved->ai_addr;
	net::DNSResolveFree(resolved);
	address.sin_port = htons(server.port);
	double best = -1.0;
	for (int i = 0; i < TRIES && !quit; ++i) {
		const double took = ConnectSeconds(address, quit);
		if (took < 0.0) break;
		best = best < 0.0 ? took : std::min(best, took);
	}
	if (best < 0.0) return result;
	result.state = Result::State::ANSWERED;
	result.ms = std::max(1, (int)(best * 1000.0 + 0.5));
	result.udp = server.relay && !quit && AnswersUdp(address, std::clamp(best * 4.0, 0.4, ANSWER_SECONDS), quit);
	return result;
}

void AdhocServerPinger::Start(std::vector<Server> servers, std::function<bool()> pause) {
	Stop();
	quit_ = std::make_shared<std::atomic<bool>>(false);
	std::thread([quit = quit_, servers = std::move(servers), pause = std::move(pause)] {
		SetCurrentThreadName("ServerPing");
		for (const Server &server : servers) {
			if (*quit || pause()) return;
			{
				std::lock_guard<std::mutex> guard(g_pingLock);
				const auto known = g_pings.find(server.host);
				if (known != g_pings.end() && time_now_d() - known->second.at < AGAIN_SECONDS) continue;
			}
			const Result result = Measure(server, *quit);
			if (*quit) return;  // half a measurement
			{
				std::lock_guard<std::mutex> guard(g_pingLock);
				g_pings[server.host] = { result, time_now_d() };
			}
			sleep_ms((int)(BETWEEN_SECONDS * 1000.0), "server-ping");
		}
	}).detach();
}

void AdhocServerPinger::Stop() {
	if (quit_) *quit_ = true;
	quit_.reset();
}

AdhocServerPinger::Result AdhocServerPinger::Get(const std::string &host) {
	std::lock_guard<std::mutex> guard(g_pingLock);
	const auto known = g_pings.find(host);
	return known == g_pings.end() ? Result() : known->second.result;
}

std::string AdhocServerPinger::Text(const Result &result) {
	switch (result.state) {
	case Result::State::ANSWERED: return StringFromFormat("%d ms", result.ms);
	case Result::State::NO_ANSWER: return "-";
	default: return "";
	}
}
