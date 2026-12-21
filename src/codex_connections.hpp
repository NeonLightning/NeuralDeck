#pragma once
#include "providers.hpp"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <map>
#include <sstream>

namespace direct {
using namespace std;
using Json = nlohmann::json;
inline providers::Id choice = providers::Cloud;
inline string host, port, directory;
inline bool signingIn = false;
inline bool ssh(providers::Id id = providers::current) {
  return id == providers::SSH || id == providers::Shell ||
         id == providers::RemoteHermes || id == providers::RemoteCopilot || id == providers::RemoteGemini;
}
inline bool shell() { return providers::current == providers::Shell; }
inline bool remoteAgent() {
  return providers::current == providers::RemoteHermes ||
         providers::current == providers::RemoteCopilot || providers::current == providers::RemoteGemini;
}
inline const char *activity() {
  if (shell())
    return "SSH SHELL";
  if (providers::current == providers::RemoteGemini) return "GEMINI SSH";
  if (remoteAgent())
    return providers::copilot() ? "COPILOT SSH" : "HERMES SSH";
  return ssh() ? "CODEX SSH" : "CODEX LOCAL";
}
inline bool enabled() {
  return providers::current == providers::Native || ssh();
}
inline bool codex() {
  return providers::current == providers::Native ||
         providers::current == providers::SSH ||
         providers::current == providers::Cloud;
}
inline bool validHost(const string &s) {
  if (s.empty() || s.size() > 320 || s.front() == '-' || s.front() == '@' ||
      s.back() == '@' || s.find("@-") != string::npos ||
      count(s.begin(), s.end(), '@') > 1)
    return false;
  if (count(s.begin(), s.end(), ':') == 1)
    return false; // Port has its own field.
  return s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVW"
                             "XYZ0123456789._-@:") == string::npos;
}
inline bool validPort(const string &value) {
  if (value.empty())
    return true;
  unsigned n = 0;
  auto end = value.data() + value.size();
  auto r = from_chars(value.data(), end, n);
  return r.ec == errc{} && r.ptr == end && n > 0 && n <= 65535;
}
inline bool validId(const string &id) {
  if (id.size() != 36)
    return false;
  for (size_t i = 0; i < id.size(); ++i) {
    bool dash = i == 8 || i == 13 || i == 18 || i == 23;
    if (dash ? id[i] != '-' : !isxdigit((unsigned char)id[i]))
      return false;
  }
  return true;
}
inline vector<Json> parseIndex(istream &input, bool remote) {
  map<string, Json> latest;
  vector<string> order;
  string line;
  while (getline(input, line)) {
    auto j = Json::parse(line, nullptr, false);
    if (!j.is_object() || !j["id"].is_string())
      continue;
    auto id = j["id"].get<string>();
    if (!validId(id))
      continue;
    string name =
        j["thread_name"].is_string() ? j["thread_name"].get<string>() : "";
    string stamp =
        j["updated_at"].is_string() ? j["updated_at"].get<string>() : "";
    if (!latest.count(id)) order.push_back(id);
    latest[id] = {
        {"sessionId", id},
        {"sessionTitle", name.empty() ? id : name},
        {"provider", remote ? "codex-ssh" : "codex-local"},
        {"projectDisplayName", remote ? "Codex · SSH" : "Codex · Local"},
        {"lastActivity", stamp}};
  }
  vector<Json> rows;
  // Preserve server order for equal activity timestamps.
  for (const auto &id : order)
    rows.push_back(move(latest.at(id)));
  stable_sort(rows.begin(), rows.end(), [](auto &a, auto &b) {
    return a.at("lastActivity") > b.at("lastActivity");
  });
  if (rows.size() > 1000)
    rows.resize(1000);
  return rows;
}
inline bool validAgentId(const string &id) {
  return !id.empty() && id.size() <= 160 && id.front() != '-' &&
         id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUV"
                              "WXYZ0123456789_-") == string::npos;
}
inline string agentCommand(providers::Id target, const string &id) {
  if (target == providers::RemoteGemini) {
    if (!id.empty() && !validId(id)) throw invalid_argument("Invalid Gemini conversation ID");
    return "sh -c 'export PATH=\"$HOME/.local/bin:$PATH\"; exec agy" +
           (id.empty() ? "" : " --conversation " + id) + "'";
  }
  if (target != providers::RemoteHermes && target != providers::RemoteCopilot)
    throw invalid_argument("Invalid SSH agent");
  if (!id.empty() && !validAgentId(id))
    throw invalid_argument("Invalid session ID");
  string name = target == providers::RemoteHermes ? "hermes" : "copilot";
  return "sh -c 'export PATH=\"$HOME/.local/bin:$PATH\"; exec " + name +
         (id.empty() ? "" : " --resume " + id) + "'";
}
inline string remoteCommand(const string &id, bool login) {
  if (!id.empty() && !validId(id))
    throw invalid_argument("Invalid Codex session ID");
  string args = login        ? " login --device-auth"
                : id.empty() ? ""
                             : " resume " + id;
  return "sh -c 'export PATH=\"$HOME/.local/bin:$PATH\"; exec codex" + args +
         "'";
}
} // namespace direct
