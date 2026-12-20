#pragma once
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <string>

namespace activeSession {
namespace fs = std::filesystem;
inline bool hermes(const fs::path &home, unsigned long pid,
                   const std::string &requested, const std::string &launched) {
  if (requested.empty()) return false;
  if (pid) {
    std::ifstream file(home / "runtime/active_sessions.json");
    if (file) {
      auto data = nlohmann::json::parse(file, nullptr, false);
      auto entries = data.is_object() && data.contains("entries") ? &data["entries"] : &data;
      if (entries->is_array()) {
        bool found = false;
        for (const auto &row : *entries) {
          if (!row.contains("pid") || !row.contains("session_id") ||
              !row["session_id"].is_string() || row["session_id"] == "" ||
              (row["pid"] != pid && row["pid"] != std::to_string(pid))) continue;
          if (row["session_id"] == requested) return true;
          found = true;
        }
        if (found) return false;
      }
    }
  }
  return launched == requested;
}

#ifdef __linux__
inline bool copilot(int pid, const std::string &requested, const std::string &launched) {
  if (requested.empty()) return false;
  if (pid > 0) {
    std::error_code ec;
    auto dir = fs::path("/proc") / std::to_string(pid) / "fd";
    std::string current;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
      std::error_code error;
      auto path = fs::read_symlink(it->path(), error);
      if (error || (path.filename() != "session.db" && path.filename() != "events.jsonl"))
        continue;
      auto parent = path.parent_path();
      if (parent.parent_path().filename() != "session-state") continue;
      // Multiple open sessions are ambiguous. Prefer the explicit launch ID.
      if (!current.empty() && current != parent.filename().string()) return launched == requested;
      current = parent.filename().string();
    }
    if (!current.empty()) return current == requested;
  }
  return launched == requested;
}
#endif
} // namespace activeSession
