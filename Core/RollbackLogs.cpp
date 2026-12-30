#include "Core/RollbackLogs.h"

#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "Common/File/DirListing.h"
#include "Common/File/FileUtil.h"
#include "Common/Log.h"
#include "Common/StringUtils.h"
#include "Common/Thread/ThreadManager.h"
#include "Core/Tekken6RollbackSession.h"
#include "Core/Util/PathUtil.h"

namespace RollbackLogs {

static constexpr const char *FOLDER = "ROLLBACK_LOGS", *LOBBY_FOLDER = "LOBBY";
static constexpr std::string_view MATCH_PREFIX = "tekken6-rollback-auto-", FIRST_STALL = ".first-stall.json";

static Path Ready(const Path &path) {
	// Asking the file system each time would be slow in a folder that the player picked on Android.
	static std::mutex lock;
	static std::map<std::string, bool> made;
	std::lock_guard<std::mutex> guard(lock);
	bool &there = made[path.ToString()];
	if (!there) there = File::CreateFullPath(path) && File::Exists(path);
	return path;
}
Path OldDir() { return GetSysDirectory(DIRECTORY_SYSTEM); }
Path Dir() { return Ready(OldDir() / FOLDER); }
Path LobbyDir() { return Ready(Dir() / LOBBY_FOLDER); }

// Android makes "name.json (1)" in a folder that the player picked, when it thinks that the name is taken.
static std::string_view WithoutNumber(std::string_view name) {
	const size_t open = name.rfind(" (");
	if (open == name.npos || name.back() != ')' || open + 3 >= name.size()) return name;
	for (size_t i = open + 2; i + 1 < name.size(); ++i) if (name[i] < '0' || name[i] > '9') return name;
	return name.substr(0, open);
}

Kind KindOf(std::string_view name) {
	name = WithoutNumber(name);
	if (startsWith(name, MATCH_PREFIX) && endsWith(name, ".json")) return Kind::MATCH;
	if (name == "latency-stats.json" || name == "latency-trace.json" || name == "latency-trace-rollback.json" || name == "rollback-device-speed.txt") return Kind::LATENCY;
	if (name == "tekken6-relay-lobby.json" || name == "tekken6-lobby.txt") return Kind::LOBBY;
	return Kind::NOT_OURS;
}

// The old file goes only when the new one is complete.
static bool MoveFile(const Path &from, const Path &to) {
	if (File::Exists(to)) return false;
	const bool sameName = from.GetFilename() == to.GetFilename();
	if (File::MoveIfFast(from, to)) return true;
	if (File::Exists(to)) return false;  // half done: both stay, nothing is lost
	const uint64_t size = File::GetFileSize(from);
	// In a folder that the player picked on Android, File::Copy keeps the old name whatever we ask for.
	std::string text;
	const bool copied = sameName ? File::Copy(from, to) : File::ReadBinaryFileToString(from, &text) && File::WriteStringToFile(false, text, to);
	if (!copied) {
		if (File::Exists(to)) File::Delete(to, true);
		return false;
	}
	if (File::GetFileSize(to) != size) {
		File::Delete(to, true);
		return false;
	}
	return File::Delete(from, true);
}

static std::vector<File::FileInfo> OurFiles(const Path &dir) {
	std::vector<File::FileInfo> all, ours;
	File::GetFilesInDir(dir, &all);
	for (const auto &file : all) if (!file.isDirectory && KindOf(file.name) != Kind::NOT_OURS) ours.push_back(file);
	// The oldest first: where a move is a copy, the new times keep the order.
	std::sort(ours.begin(), ours.end(), [](const File::FileInfo &a, const File::FileInfo &b) { return a.mtime < b.mtime; });
	return ours;
}

Result Tidy(const Path &system, const std::function<bool()> &stop) {
	Result result;
	const Path logs = system / FOLDER, lobby = logs / LOBBY_FOLDER;
	const auto old = OurFiles(system);
	if (!old.empty()) Ready(lobby);  // one at a time: Android makes "ROLLBACK_LOGS (1)" of a second one
	for (const auto &file : old) {
		if (stop()) return result;
		const Path &dir = KindOf(file.name) == Kind::LOBBY ? lobby : logs;
		Path to = dir / file.name;
		if (File::Exists(to)) {  // the new version has written one already: the old one stays beside it
			const size_t dot = file.name.rfind('.');
			to = dir / (file.name.substr(0, dot) + "-old" + file.name.substr(dot));
		}
		if (MoveFile(system / file.name, to)) ++result.moved;
		else ++result.left;
	}
	// A match and its log of the first stop count as one.
	std::map<std::string, std::pair<uint64_t, std::vector<std::string>>> matches;
	for (const auto &file : OurFiles(logs)) {
		if (KindOf(file.name) != Kind::MATCH) continue;
		auto &match = matches[endsWith(file.name, FIRST_STALL) ? file.name.substr(0, file.name.size() - FIRST_STALL.size()) : file.name];
		match.first = std::max(match.first, (uint64_t)file.mtime);
		match.second.push_back(file.name);
	}
	std::vector<std::pair<uint64_t, std::vector<std::string>>> order;
	for (auto &match : matches) order.push_back(std::move(match.second));
	std::sort(order.begin(), order.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
	for (size_t i = KEEP_MATCHES; i < order.size(); ++i) {
		for (const auto &name : order[i].second) {
			if (stop()) return result;
			if (File::Delete(logs / name, true)) ++result.deleted;
		}
	}
	return result;
}

void TidyInBackground() {
	static std::atomic<bool> running{false};
	if (!g_threadManager.IsInitialized() || running.exchange(true)) return;
	class TidyTask : public Task {
	public:
		TaskType Type() const override { return TaskType::IO_BLOCKING; }
		TaskPriority Priority() const override { return TaskPriority::LOW; }
		void Run() override {
			const Result result = Tidy(OldDir(), [] { return Tekken6Rollback::InRollbackFight(); });
			if (result.moved || result.left || result.deleted)
				NOTICE_LOG(Log::System, "Rollback logs: %d moved, %d not moved yet, %d old ones deleted", result.moved, result.left, result.deleted);
			running = false;
		}
	};
	g_threadManager.EnqueueTask(new TidyTask());
}

}  // namespace RollbackLogs
