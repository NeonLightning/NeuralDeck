#pragma once
#include "logins.hpp"
#include <algorithm>
#include <ctime>
#include <map>
#include <vector>
#ifdef _WIN32
#include <wincrypt.h>
#else
#include <glib.h>
#endif
#include <set>
#include <string>

namespace authRefresh {
using Json = nlohmann::json;
using Key = std::pair<std::string,std::string>;
struct Login {
  Key key;
  std::string token;
};
inline constexpr auto endpoint = "/api/auth/refresh";
inline constexpr int interval = 12 * 3600;

// Expiry is a scheduling hint only. CloudCLI authenticates every request.
inline std::time_t expiry(const std::string &token) {
  auto begin = token.find('.');
  if (begin == token.npos) return 0;
  auto end = token.find('.', ++begin);
  if (end == token.npos || end == begin || end - begin > 65536) return 0;
  auto part = token.substr(begin, end-begin);
  std::replace(part.begin(), part.end(), '-', '+');
  std::replace(part.begin(), part.end(), '_', '/');
  while (part.size() % 4) part += '=';
#ifdef _WIN32
  DWORD length = DWORD(part.size());
  std::vector<unsigned char> bytes(length);
  if (!CryptStringToBinaryA(part.c_str(), length, CRYPT_STRING_BASE64,
                            bytes.data(), &length, nullptr, nullptr)) return 0;
  auto data = bytes.data();
#else
  gsize length = 0;
  g_autofree auto data = g_base64_decode(part.c_str(), &length);
#endif
  if (!length) return 0;
  auto claims = Json::parse(data, data+length, nullptr, false);
  return claims.is_object() && claims.contains("exp") && claims.at("exp").is_number_integer()
       ? claims.at("exp").get<std::time_t>() : 0;
}

inline std::time_t delay(std::time_t now, std::time_t expiry) {
  if (expiry <= 0) return interval;
  if (expiry <= now) return 0;
  return std::min<std::time_t>(interval, (expiry - now) / 2);
}

inline Json *find(Json &config, const Login &login) {
  auto matches = [&](const Json &row) {
    return logins::matches(row, login.key.first, login.key.second) &&
           row.value("auth_token","") == login.token;
  };
  if (matches(config)) return &config;
  if (config.contains("saved_logins"))
    for (auto &row : config["saved_logins"])
      if (matches(row)) return &row;
  return nullptr;
}

class Schedule {
  struct State {
    std::string token;
    std::time_t due;
    bool pending;
  };
  std::map<Key, State> entries;
public:
  template<class Start>
  void poll(Json &config, const std::set<Key> &open, std::time_t now,
            Start start) {
    std::erase_if(entries, [&](const auto &item) { return !open.contains(item.first); });
    for (const auto &key : open) {
      if (key.first.empty()) continue;
      auto check = [&](const Json &row) {
        if (!logins::matches(row, key.first, key.second)) return false;
        auto token = row.value("auth_token", "");
        if (token.empty()) return false;
        auto &state = entries[key];
        if (state.token != token) {
          auto wait = delay(now, expiry(token));
          state = {token, now + wait, false};
        }
        if (!state.pending && now >= state.due) {
          state.pending = true;
          start(Login{key,token});
        }
        return true;
      };
      if (!check(config) && config.contains("saved_logins"))
        for (const auto &row : config["saved_logins"]) if (check(row)) break;
    }
  }

  template<class Save>
  void finish(Json &config, const Login &login, const std::string &token,
              std::time_t now, Save save) {
    auto it = entries.find(login.key);
    if (it == entries.end() || it->second.token != login.token) return;
    auto &state = it->second;
    state.pending = false;
    state.due = now + 60;
    auto row = find(config, login);
    if (!row || token.empty() || token.find_first_of("\r\n") != std::string::npos) return;
    auto next = now + std::max<std::time_t>(5, delay(now, expiry(token)));
    if (token != login.token) {
      (*row)["auth_token"] = token;
      try { save(); }
      catch (...) { (*row)["auth_token"] = login.token; throw; }
    }
    state = {token,next,false};
  }
};
}
