#pragma once

// Where the rollback's own logs are: PSP/SYSTEM/ROLLBACK_LOGS, and what belongs to the lobbies in
// LOBBY inside it. Before v1.0.8 they were in PSP/SYSTEM itself, between the settings.

#include <functional>
#include <string_view>

#include "Common/File/Path.h"

namespace RollbackLogs {

constexpr size_t KEEP_MATCHES = 30;  // more than Report a Problem packs

// Both make the folder when it is not there.
Path Dir();
Path LobbyDir();

// Where a file was before, for one that could not be moved yet.
Path OldDir();

enum class Kind { NOT_OURS, MATCH, LATENCY, LOBBY };
Kind KindOf(std::string_view name);

struct Result { int moved = 0, left = 0, deleted = 0; };
// Moves our own files out of `system`, and deletes the oldest match logs. Never writes over a file, and
// touches nothing that is not ours. Ends when `stop` says so; the rest is for the next time.
Result Tidy(const Path &system, const std::function<bool()> &stop);
// The same for the memory stick, on a background thread and not during a match. After the start of the
// app and after every match.
void TidyInBackground();

}  // namespace RollbackLogs
