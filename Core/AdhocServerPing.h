#pragma once

// The player's own ping to the ad hoc servers, for the server list. A connection to the server's port is
// opened and closed again, without a login; nothing of a game or a match is involved.

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

class AdhocServerPinger {
public:
	struct Server {
		std::string host;
		uint16_t port = 0;
		bool relay = false;  // may answer on UDP, too
	};
	struct Result {
		enum class State { WAITING, ANSWERED, NO_ANSWER };
		State state = State::WAITING;
		int ms = 0;
		bool udp = false;
	};

	~AdhocServerPinger() { Stop(); }
	// One server after the other, on a thread of its own, the first one first. Who was asked less than a
	// minute ago is not asked again. `pause` ends it early (a game has started).
	void Start(std::vector<Server> servers, std::function<bool()> pause);
	// Does not wait: a name lookup without internet can take many seconds.
	void Stop();

	// Any thread.
	static Result Get(const std::string &host);
	static std::string Text(const Result &result);  // "21 ms", "-", or nothing yet
	// Takes up to some seconds. For unit tests, too.
	static Result Measure(const Server &server, const std::atomic<bool> &quit);

private:
	std::shared_ptr<std::atomic<bool>> quit_;
};
