#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <objidl.h>

#include <set>
#include "../commands.hpp"
#include "../protocol.hpp"
#include "../unread.hpp"
#include <atomic>
#include <commdlg.h>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <gdiplus.h>
#include <mutex>
#include <shellapi.h>
#include <thread>
#include <wincrypt.h>
#include <winhttp.h>
using namespace std;
namespace fs = std::filesystem;
using J = nlohmann::json;
using Task = function<void()>;
HWND mainWin;
fs::path root;
J config = J::object();
unsigned account = 0;
string field(const J &j, const char *k, string fallback = "") {
  return j.contains(k) && j[k].is_string() ? j[k].get<string>() : fallback;
}
wstring wide(const string &s) {
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), s.size(), nullptr, 0);
  wstring r(n, 0);
  MultiByteToWideChar(CP_UTF8, 0, s.data(), s.size(), r.data(), n);
  return r;
}
string utf(const wstring &s) {
  int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), s.size(), nullptr, 0,
                              nullptr, nullptr);
  string r(n, 0);
  WideCharToMultiByte(CP_UTF8, 0, s.data(), s.size(), r.data(), n, nullptr,
                      nullptr);
  return r;
}
string lower(string s) {
  for (char &c : s)
    c = tolower((unsigned char)c);
  return s;
}
string escape(string s) {
  string r;
  for (unsigned char c : s) {
    if (isalnum(c) || strchr("-_.~", c))
      r += c;
    else {
      char h[4];
      snprintf(h, 4, "%%%02X", c);
      r += h;
    }
  }
  return r;
}
J readJson(fs::path path) {
  ifstream in(path);
  auto j = J::parse(in, nullptr, false);
  return j.is_object() ? j : J::object();
}
void check(bool ok, string why) {
  if (!ok)
    throw runtime_error(why + " (" + to_string(GetLastError()) + ")");
}
string protect(string input, bool encrypt) {
  DATA_BLOB in{(DWORD)input.size(), (BYTE *)input.data()}, out{};
  BOOL ok = encrypt
                ? CryptProtectData(&in, L"NeuralDeck", nullptr, nullptr,
                                   nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)
                : CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr,
                                     CRYPTPROTECT_UI_FORBIDDEN, &out);
  check(ok, "Windows credential protection failed");
  string result((char *)out.pbData, out.cbData);
  SecureZeroMemory(out.pbData, out.cbData);
  LocalFree(out.pbData);
  return result;
}
void save() {
  J pub = config, priv = J::object();
  pub.erase("password");
  for (auto k : {"username", "auth_token", "api_key", "url", "saved_logins", unread::key})
    if (pub.contains(k)) {
      priv[k] = pub[k];
      pub.erase(k);
    }
  if (!priv.empty()) {
    auto cipher = protect(priv.dump(), true);
    pub["credentials_dpapi"] = vector<uint8_t>(cipher.begin(), cipher.end());
  }
  auto tmp = root / L"config.json.tmp";
  {
    ofstream out(tmp, ios::binary);
    out << pub.dump(2);
    out.close();
    check(out.good(), "Cannot save config");
  }
  check(MoveFileExW(tmp.c_str(), (root / L"config.json").c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH),
        "Cannot replace config");
}
void load() {
  config = readJson(root / L"config.json");
  if (config.contains("credentials_dpapi")) {
    auto blob = config.at("credentials_dpapi");
    config.erase("credentials_dpapi");
    for (auto k : {"username", "auth_token", "api_key", "url", "saved_logins", unread::key})
      config.erase(k);
    try {
      auto bytes = blob.get<vector<uint8_t>>();
      auto raw = protect(string(bytes.begin(), bytes.end()), false);
      config.update(J::parse(raw));
    } catch (...) {
      config.erase("auth_token");
    }
  } else if (config.contains("auth_token"))
    save();
}
void status(string);
void post(Task fn) {
  auto f = new Task(move(fn));
  if (!PostMessageW(mainWin, WM_APP + 1, 0, (LPARAM)f))
    delete f;
}
void execute(Task task) {
  try {
    task();
  } catch (const exception &e) {
    status(e.what());
  }
}
struct Handle {
  HINTERNET p = nullptr;
  Handle() = default;
  Handle(const Handle &) = delete;
  ~Handle() {
    if (p)
      WinHttpCloseHandle(p);
  }
  void set(HINTERNET h) {
    check(h, "CloudCLI connection failed");
    p = h;
  }
};
struct Request {
  Handle session, connection, request;
  Request(string url, string token, string method, string payload = "",
          bool socket = false, bool releaseDownload = false,
          string contentType = "application/json") {
    auto address = wide(url);
    URL_COMPONENTS u{};
    u.dwStructSize = sizeof(u);
    u.dwHostNameLength = u.dwUrlPathLength = u.dwExtraInfoLength =
        u.dwUserNameLength = u.dwPasswordLength = DWORD(-1);
    check(WinHttpCrackUrl(address.c_str(), 0, 0, &u), "Invalid URL");
    wstring host(u.lpszHostName, u.dwHostNameLength),
        path(u.lpszUrlPath, u.dwUrlPathLength);
    if (u.dwExtraInfoLength)
      path.append(u.lpszExtraInfo, u.dwExtraInfoLength);
    bool secure = u.nScheme == INTERNET_SCHEME_HTTPS;
    if (u.dwUserNameLength || u.dwPasswordLength ||
        (!secure && host != L"127.0.0.1" && host != L"localhost" &&
         host != L"::1"))
      throw runtime_error(
          "Use HTTPS or a loopback server without embedded credentials");
    session.set(
        WinHttpOpen(L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) NeuralDeck/1.3",
                    WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0));
    WinHttpSetTimeouts(session.p, 10000, 10000, 15000, 20000);
    connection.set(WinHttpConnect(session.p, host.c_str(), u.nPort, 0));
    request.set(WinHttpOpenRequest(connection.p, wide(method).c_str(),
                                   path.c_str(), nullptr, nullptr, nullptr,
                                   secure ? WINHTTP_FLAG_SECURE : 0));
    // Only public release downloads follow GitHub's CDN redirect.
    bool redirects = releaseDownload && token.empty() && secure && host == L"github.com";
    DWORD disable = redirects ? WINHTTP_DISABLE_COOKIES : WINHTTP_DISABLE_REDIRECTS;
    check(WinHttpSetOption(request.p, WINHTTP_OPTION_DISABLE_FEATURE, &disable,
                           sizeof disable),
          "Cannot disable redirects");
    if (socket)
      check(WinHttpSetOption(request.p, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET,
                             nullptr, 0),
            "WebSocket upgrade unavailable");
    wstring headers = L"Content-Type: " + wide(contentType) + L"\r\n";
    if (!token.empty())
      headers += L"Authorization: Bearer " + wide(token) + L"\r\n";
    check(WinHttpSendRequest(request.p, headers.c_str(), -1,
                             payload.empty() ? nullptr : payload.data(),
                             payload.size(), payload.size(), 0) &&
              WinHttpReceiveResponse(request.p, nullptr),
          "CloudCLI request failed");
    DWORD code = 0, len = sizeof code;
    check(WinHttpQueryHeaders(
              request.p, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
              nullptr, &code, &len, nullptr),
          "Missing HTTP status");
    if (socket ? code != 101 : code / 100 != 2)
      throw runtime_error("CloudCLI HTTP " + to_string(code) +
                          (code == 401 ? " — press F6 to sign in" : ""));
  }
  string bytes(size_t limit) {
    string raw;
    char buf[16384];
    DWORD n;
    do {
      check(WinHttpReadData(request.p, buf, sizeof buf, &n),
            "Response interrupted");
      raw.append(buf, n);
      if (raw.size() > limit)
        throw runtime_error("Response too large");
    } while (n);
    return raw;
  }
  J read() {
    auto raw = bytes(64 * 1024 * 1024);
    if (raw.empty())
      return J::object();
    auto j = J::parse(raw, nullptr, false);
    if (j.is_discarded())
      throw runtime_error("Expected JSON from CloudCLI");
    return j;
  }
};
void api(string path, function<void(J)> done, string method = "GET",
         J body = nullptr, function<void(string)> error = {}) {
  auto url = field(config, "url"), token = field(config, "auth_token");
  auto generation = account;
  thread([=] {
    try {
      auto j =
          Request(url + path, token, method, body.is_null() ? "" : body.dump())
              .read();
      post([=] {
        if (generation == account)
          done(j.contains("data") ? j.at("data") : j);
      });
    } catch (const exception &e) {
      post([=, why = string(e.what())] {
        if (generation == account) {
          if (error)
            error(why);
          else
            status(why);
        }
      });
    }
  }).detach();
}
struct Socket {
  string sessionId;
  mutex lock;
  condition_variable cv;
  deque<string> queue;
  bool stopped = false;
  HINTERNET handle = nullptr;
  void send(J data) {
    lock_guard guard(lock);
    if (!stopped) {
      queue.push_back(data.dump(-1, ' ', false, J::error_handler_t::replace));
      cv.notify_one();
    }
  }
  void stop() {
    lock_guard guard(lock);
    stopped = true;
    cv.notify_all();
    if (handle) {
      WinHttpCloseHandle(handle);
      handle = nullptr;
    }
  }
  ~Socket() { stop(); }
};
shared_ptr<Socket> active;
void cloudOutput(string,string);
void cloudStatus(string);
void viewSession(const string &id);
void startSocket(J init) {
  if (active)
    active->stop();
  auto s = active = make_shared<Socket>();
  auto url = field(config, "url"), token = field(config, "auth_token");
  s->send(init);
  auto cols = init["cols"].get<int>(), rows = init["rows"].get<int>();
  for (int w : {cols - 1, cols})
    s->send({{"type", "resize"}, {"cols", w}, {"rows", rows}});
  viewSession({});
  auto id = init.value("hasSession", false) ? field(init, "sessionId") : string{};
  s->sessionId = id;
  thread([s, url, token, id] {
    try {
      Request req(url + "/shell", token, "GET", "", true);
      auto ws = WinHttpWebSocketCompleteUpgrade(req.request.p, 0);
      check(ws, "Cannot open shell");
      {
        lock_guard guard(s->lock);
        if (s->stopped) {
          WinHttpCloseHandle(ws);
          return;
        }
        s->handle = ws;
      }
      post([s] {
        if (s == active)
          cloudStatus("READY");
      });
      thread([s, ws] {
        for (;;) {
          unique_lock guard(s->lock);
          s->cv.wait(guard, [&] { return s->stopped || !s->queue.empty(); });
          if (s->stopped)
            return;
          auto data = move(s->queue.front());
          s->queue.pop_front();
          guard.unlock();
          if (WinHttpWebSocketSend(ws,
                                   WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE,
                                   data.data(), data.size())) {
            s->stop();
            return;
          }
        }
      }).detach();
      char buf[32768];
      string raw;
      for (;;) {
        DWORD n = 0;
        WINHTTP_WEB_SOCKET_BUFFER_TYPE type;
        auto rc = WinHttpWebSocketReceive(ws, buf, sizeof buf, &n, &type);
        if (rc || type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE)
          throw runtime_error(
              "Shell disconnected — select a session to reconnect");
        raw.append(buf, n);
        if (raw.size() > 32 * 1024 * 1024)
          throw runtime_error("Shell message too large");
        if (type == WINHTTP_WEB_SOCKET_UTF8_FRAGMENT_BUFFER_TYPE ||
            type == WINHTTP_WEB_SOCKET_BINARY_FRAGMENT_BUFFER_TYPE)
          continue;
        auto msg = J::parse(raw, nullptr, false);
        raw.clear();
        if (field(msg, "type") == "output")
          post([s, id, data = field(msg, "data")] {
            if (active == s) {
              cloudOutput(id,data);
            }
          });
        if (field(msg, "type") == "error")
          throw runtime_error(field(msg, "message", "Shell error"));
      }
    } catch (const exception &e) {
      s->stop();
      post([s, why = string(e.what())] {
        if (active == s) {
          viewSession({});
          cloudStatus(why);
        }
      });
    }
  }).detach();
}
