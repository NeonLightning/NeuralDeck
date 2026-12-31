#pragma once
#include "../hermes_data.hpp"
#include "../freebuff_data.hpp"
#include "../providers.hpp"
#include "../claude_data.hpp"
#include "transport.hpp"

namespace hermes {

inline string profile;
inline fs::path env(const wchar_t *key) {
  auto s = _wgetenv(key);
  return s ? fs::path(s) : fs::path{};
}
inline fs::path home() {
  auto p = env(L"HERMES_HOME");
  if (p.is_absolute())
    return p;
  auto modern = env(L"LOCALAPPDATA") / L"hermes";
  auto legacy = env(L"USERPROFILE") / L".hermes";
  error_code ec;
  if (modern.is_absolute() &&
      (fs::exists(modern / L"state.db", ec) ||
       fs::exists(modern / L"bin/hermes.exe", ec) || !fs::exists(legacy, ec)))
    return modern;
  return legacy;
}
inline fs::path basePath() {
  auto p = home();
  return p.parent_path().filename() == L"profiles"
             ? p.parent_path().parent_path()
             : p;
}
inline fs::path copilotExe() {
  vector<fs::path> options{
      env(L"NEURALDECK_COPILOT_EXE"), env(L"CLOUDCODEX_COPILOT_EXE"),
      env(L"LOCALAPPDATA") / L"Microsoft/WinGet/Links/copilot.exe",
      env(L"LOCALAPPDATA") / L"GitHub CLI/copilot/copilot.exe",
      env(L"APPDATA") / L"npm/node_modules/@github/copilot/node_modules/"
                        L"@github/copilot-win32-x64/copilot.exe"};
  wistringstream path(env(L"PATH").wstring());
  wstring item;
  while (getline(path, item, L';')) {
    if (item.size() > 1 && item.front() == L'"' && item.back() == L'"')
      item = item.substr(1, item.size() - 2);
    if (fs::path(item).is_absolute())
      options.push_back(fs::path(item) / L"copilot.exe");
  }
  for (auto &p : options) {
    error_code ec;
    if (p.is_absolute() && fs::is_regular_file(p, ec))
      return p;
  }
  return {};
}
inline fs::path executable() {
  vector<fs::path> options{env(L"NEURALDECK_HERMES_EXE"), env(L"CLOUDCODEX_HERMES_EXE")};
  options.push_back(basePath() / L"bin/hermes.exe");
  auto agent = basePath() / L"hermes-agent";
  for (auto v : {L".venv", L"venv", L".hermes"})
    options.push_back(agent / v / L"Scripts/hermes.exe");
  options.push_back(env(L"USERPROFILE") / L".local/bin/hermes.exe");
  wistringstream path(env(L"PATH").wstring());
  wstring item;
  while (getline(path, item, L';')) {
    if (item.size() > 1 && item.front() == L'"' && item.back() == L'"')
      item = item.substr(1, item.size() - 2);
    if (fs::path(item).is_absolute())
      options.push_back(fs::path(item) / L"hermes.exe");
  }
  for (auto &p : options) {
    error_code ec;
    if (p.is_absolute() && fs::is_regular_file(p, ec))
      return p;
  }
  return {};
}
inline fs::path claudeRoot() {
  auto custom = env(L"CLAUDE_CONFIG_DIR");
  return custom.is_absolute() ? custom : env(L"USERPROFILE") / L".claude";
}
inline fs::path claudeExe() {
  vector<fs::path> options{env(L"NEURALDECK_CLAUDE_EXE"),
    env(L"USERPROFILE") / L".local/bin/claude.exe",
    env(L"LOCALAPPDATA") / L"Microsoft/WinGet/Links/claude.exe",
    env(L"APPDATA") / L"npm/node_modules/@anthropic-ai/claude-code/bin/claude.exe"};
  wistringstream path(env(L"PATH").wstring());
  wstring item;
  while (getline(path, item, L';'))
    if (fs::path(item).is_absolute()) options.push_back(fs::path(item) / L"claude.exe");
  for (const auto &p : options) {
    error_code ec;
    if (p.is_absolute() && fs::is_regular_file(p, ec)) return p;
  }
  return {};
}
inline fs::path freebuffExe() {
  vector<fs::path> options{env(L"NEURALDECK_FREEBUFF_EXE")};
  options.push_back(env(L"USERPROFILE") / L".local/bin/freebuff.exe");
  options.push_back(env(L"LOCALAPPDATA") / L"Microsoft/WinGet/Links/freebuff.exe");
  options.push_back(env(L"APPDATA") / L"npm/freebuff.exe");
  wistringstream path(env(L"PATH").wstring());
  wstring item;
  while (getline(path, item, L';')) {
    if (item.size() > 1 && item.front() == L'"' && item.back() == L'"')
      item = item.substr(1, item.size() - 2);
    if (fs::path(item).is_absolute())
      options.push_back(fs::path(item) / L"freebuff.exe");
  }
  for (auto &p : options) {
    error_code ec;
    if (p.is_absolute() && fs::is_regular_file(p, ec))
      return p;
  }
  return {};
}
inline fs::path freebuffRoot() {
  auto custom = env(L"NEURALDECK_FREEBUFF_CONFIG");
  if (custom.is_absolute())
    return custom;
  return env(L"USERPROFILE") / L".config/manicode";
}
inline vector<J> freebuffSessions() {
  return freebuffData::sessions(freebuffRoot());
}
inline string freebuffProject(const string &id) {
  return freebuffData::projectRoot(freebuffRoot(), id);
}
inline vector<string> profiles() {
  vector<string> out{"default"};
  error_code ec;
  for (fs::directory_iterator it(basePath() / L"profiles", ec), end;
       !ec && it != end; it.increment(ec)) {
    auto name = utf(it->path().filename().wstring());
    if (name.size() > 64 || name.empty() || name == "default" ||
        name[0] == '-' || name[0] == '_' ||
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") !=
            string::npos)
      continue;
    if (it->is_directory(ec) && !it->is_symlink(ec))
      out.push_back(name);
  }
  sort(out.begin() + 1, out.end());
  return out;
}
inline string initialProfile() {
  string name;
  if (home().parent_path().filename() == L"profiles")
    name = utf(home().filename().wstring());
  else
    ifstream(basePath() / L"active_profile") >> name;
  if (name.starts_with("\xef\xbb\xbf"))
    name.erase(0, 3);
  auto list = profiles();
  return find(list.begin(), list.end(), name) != list.end() ? name : "default";
}
template <typename T> T symbol(HMODULE dll, const char *name) {
  auto address = dll ? GetProcAddress(dll, name) : nullptr;
  check(address, string("Windows component unavailable: ") + name);
  return reinterpret_cast<T>(address);
}
inline vector<J> sessions(bool github, const string &profile) {
  vector<J> rows;
  auto folder = basePath();
  if (profile != "default")
    folder = folder / L"profiles" / wide(profile);
  auto file = folder / L"state.db";
  if (github) {
    auto dir = env(L"COPILOT_HOME");
    file = (dir.is_absolute() ? dir : env(L"USERPROFILE") / L".copilot") /
           L"session-store.db";
  }
  if (!fs::exists(file))
    return rows;
  static HMODULE dll =
      LoadLibraryExW(L"winsqlite3.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  auto open = symbol<int (*)(const char *, void **, int, const char *)>(
      dll, "sqlite3_open_v2");
  auto close = symbol<int (*)(void *)>(dll, "sqlite3_close");
  using Callback = int (*)(void *, int, char **, char **);
  auto exec = symbol<int (*)(void *, const char *, Callback, void *, char **)>(
      dll, "sqlite3_exec");
  void *handle = nullptr;
  int rc = open(utf(file.wstring()).c_str(), &handle, 1, nullptr);
  unique_ptr<void, decltype(close)> db(handle, close);
  check(!rc, "Cannot read local history.");
  rc = exec(
      handle, github ? providers::copilotSql : sql,
      [](void *context, int n, char **v, char **) -> int {
        try {
          if (n == 4 && v[0] && *v[0] && *v[0] != '-') {
            auto name = fs::path(wide(v[2] ? v[2] : "")).filename().wstring();
            static_cast<vector<J> *>(context)->push_back(
                {{"sessionId", v[0]},
                 {"sessionTitle", v[1] ? v[1] : v[0]},
                 {"pinned", v[3] && *v[3] == '1'},
                 {"projectDisplayName",
                  utf(name)}});
          }
          return 0;
        } catch (...) {
          return 1;
        }
      },
      &rows, nullptr);
  check(!rc, "Local history unavailable.");
  for (auto &row : rows)
    if (row.at("projectDisplayName") == "")
      row["projectDisplayName"] = github ? "Copilot" : "Hermes";
  return rows;
}
} // namespace hermes
