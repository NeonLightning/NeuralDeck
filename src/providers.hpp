#pragma once
#include <nlohmann/json.hpp>
#include <string>
namespace providers {
enum Id { Cloud, Hermes, Freebuff, Copilot, Gemini, Native, SSH, Shell, RemoteHermes, RemoteCopilot, RemoteGemini, Claude, Count };
// Full-screen TUIs expose relative page navigation, not a document length.
inline constexpr int pageRadius = 8;
inline std::string pageKeys(int delta) {
  std::string keys;
  for (int i = 0; i < pageRadius * 2 && (i < delta || i < -delta); ++i)
    keys += delta < 0 ? "\033[5~" : "\033[6~";
  return keys;
}
inline bool deviceCode = false;
inline Id current = Cloud;
inline bool local() { return current != Cloud; }
inline bool gemini() { return current == Gemini || current == RemoteGemini; }
inline bool copilot() { return current == Copilot || current == RemoteCopilot; }
inline bool claude() { return current == Claude; }
inline bool freebuff() { return current == Freebuff; }
inline const char *name() {
  if (claude()) return "Claude";
  if (current == Shell) return "Shell";
  return current == Native || current == SSH ? "Codex" : gemini() ? "Gemini" : copilot() ? "Copilot" : freebuff() ? "Freebuff" : local() ? "Hermes" : "Codex";
}
inline const char *key() {
  if (claude()) return "claude";
  if (current == RemoteHermes) return "hermes-ssh";
  if (current == RemoteCopilot) return "copilot-ssh";
  if (current == RemoteGemini) return "gemini-ssh";
  if (current == Shell) return "shell-ssh";
  return current == Native ? "codex-local" : current == SSH ? "codex-ssh" : gemini() ? "gemini" : copilot() ? "copilot" : freebuff() ? "freebuff" : local() ? "hermes" : "codex";
}
inline Id next(bool hermes, bool github, bool google = false, bool fb = false, bool anthropic = false) {
  for (int i = 1; i <= Count; ++i) {
    auto p = Id(((current == Native || current == SSH ? Cloud : current) + i) % Count);
    if ((p == Claude && anthropic) || p == Cloud || (p == Hermes && hermes) || (p == Freebuff && fb) ||
        (p == Copilot && github) || (p == Gemini && google))
      return p;
  }
  return current;
}
inline constexpr char copilotSql[] = R"(
 SELECT id, COALESCE(NULLIF(summary,''),id), COALESCE(cwd,''), 0
 FROM sessions WHERE id IS NOT NULL AND id <> ''
 ORDER BY updated_at DESC, id DESC LIMIT 1000)";
inline nlohmann::json commands(bool skills) {
  if (skills)
    return nlohmann::json::array({{"/skills", "Manage Copilot skills"},
                                  {"/agent", "Choose an agent"},
                                  {"/mcp", "Manage MCP servers"}});
  return nlohmann::json::array({{"/help", "Show Copilot commands"},
                                {"/login", "Sign in to GitHub"},
                                {"/logout", "Sign out of GitHub"},
                                {"/user", "Manage GitHub accounts"},
                                {"/resume", "Resume a session"},
                                {"/model", "Select a model"},
                                {"/new", "Start a session"},
                                {"/usage", "Show usage"},
                                {"/compact", "Summarize context"},
                                {"/diff", "Review changes"}});
}
} // namespace providers
