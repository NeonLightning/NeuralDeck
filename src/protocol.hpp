#pragma once
#include "updates.hpp"
#include "task_alert.hpp"
#include <nlohmann/json.hpp>
#include <string>
namespace cloudcli {
inline nlohmann::json signedOutConfig(const nlohmann::json &config) {
  auto prefs = nlohmann::json::object();
  for (auto key : {"theme", "font", "show_sessions", "codex_ssh", "codex_directory", updates::preference, alerts::preference})
    if (config.contains(key))
      prefs[key] = config.at(key);
  return prefs;
}

inline bool validDirectory(const std::string &path) {
  return path.empty() || path.starts_with("/");
}

inline std::string loginDirectory(const nlohmann::json &old,
                                  const std::string &url, const std::string &user) {
  if (old.value("url", url) != url || old.value("username", user) != user)
    return {};
  return old.value("project", "");
}

inline nlohmann::json initialize(const std::string &project,
                                 const std::string &sid, bool plain,
                                 bool restart, int cols, int rows, bool light) {
  nlohmann::json msg = {
      {"type", "init"},
      {"sessionId", sid.empty() ? (plain ? "plain-shell" : "new-codex") : sid},
      {"hasSession", !sid.empty() && !plain},
      {"provider", plain ? "plain-shell" : "codex"},
      {"isPlainShell", plain},
      {"initialCommand", plain ? "exec bash -l" : ""},
      {"cols", cols},
      {"rows", rows},
      {"colorScheme", light ? "light" : "dark"},
      {"forceRestart", restart}};
  if (!project.empty())
    msg["projectPath"] = project;
  return msg;
}
} // namespace cloudcli
