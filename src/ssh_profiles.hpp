#pragma once
#include "client.hpp"

namespace sshProfiles {
inline bool matches(const J &row, const string &host, const string &port) {
  return !host.empty() && str(row, "host") == host && str(row, "port") == port;
}
inline J list(const J &cfg) {
  auto last = cfg.value("codex_ssh", J::object());
  if (last.contains("profiles"))
    return last.at("profiles");
  return str(last, "host").empty() ? J::array() : J::array({last});
}
inline string secret(const J &cfg, const string &host, const string &port) {
  for (auto &row : list(cfg))
    if (matches(row, host, port) && row.value("password_auth", false))
      return str(row, "password");
  return {};
}
inline void update(J &cfg, const string &host, const string &port,
                   bool password, const string &value, bool forget = false) {
  J rows = J::array();
  J last = {{"host", host}, {"port", port}, {"password_auth", password}};
  if (!forget) {
    rows.push_back(last);
    if (password && !value.empty())
      rows.front()["password"] = value;
  }
  for (auto &row : list(cfg))
    if (!matches(row, host, port))
      rows.push_back(row);
  if (rows.empty()) {
    cfg.erase("codex_ssh");
    return;
  }
  if (forget) {
    last = rows.front();
    last.erase("password");
  }
  last["profiles"] = move(rows);
  cfg["codex_ssh"] = move(last);
}
} // namespace sshProfiles
