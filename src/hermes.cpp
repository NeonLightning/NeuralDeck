#include "hermes.hpp"
#include "ui.hpp"
#include <sqlite3.h>

namespace gemini {
string executable() {
  if (auto path = g_getenv("NEURALDECK_AGY_EXE"); path && g_path_is_absolute(path))
    return access(path, X_OK) == 0 ? path : "";
  g_autofree auto found = g_find_program_in_path("agy");
  if (found && g_path_is_absolute(found)) return found;
  auto local = fs::path(g_get_home_dir()) / ".local/bin/agy";
  return access(local.c_str(), X_OK) == 0 ? local.string() : "";
}
vector<J> sessions(const string &profile) {
  auto exe = executable();
  vector<string> command{"/usr/bin/timeout", "-k", "1", "4", "/usr/bin/env"};
  auto env = profiles::environment(providers::Gemini, profile);
  command.insert(command.end(), env.begin(), env.end());
  command.insert(command.end(), {exe, "conversations", "list", "--sort", "age", "--limit", "0"});
  vector<char*> args;
  for (auto &arg : command) args.push_back(arg.data());
  args.push_back(nullptr);
  g_autofree gchar *out = nullptr;
  int code = 0;
  if (!g_spawn_sync(nullptr, args.data(), nullptr,
                    G_SPAWN_STDERR_TO_DEV_NULL, nullptr, nullptr, &out, nullptr, &code, nullptr)
      || code || !out) throw runtime_error("Cannot list Gemini conversations.");
  return parse(out);
}
} // namespace gemini

namespace hermes {
string executable(bool github) {
  const char *name = github ? "copilot" : "hermes";
  g_autofree auto found = g_find_program_in_path(name);
  if (found && g_path_is_absolute(found))
    return found;
  auto local = fs::path(g_get_home_dir()) / ".local/bin" / name;
  return access(local.c_str(), X_OK) == 0 ? local.string() : "";
}

namespace {
fs::path homePath() {
  auto home = g_getenv("HERMES_HOME");
  auto root =
      home && *home ? fs::path(home) : fs::path(g_get_home_dir()) / ".hermes";
  return root;
}
fs::path basePath() {
  auto home = homePath();
  return home.parent_path().filename() == "profiles"
             ? home.parent_path().parent_path()
             : home;
}
} // namespace
vector<string> profiles() {
  vector<string> names{"default"};
  error_code ec;
  for (fs::directory_iterator it(basePath() / "profiles", ec), end;
       !ec && it != end; it.increment(ec)) {
    auto name = it->path().filename().string();
    if (name.empty() || name.size() > 64 || name == "default" ||
        !g_ascii_isalnum(name.front()) ||
        name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") !=
            string::npos)
      continue;
    if (it->is_directory(ec) && !it->is_symlink(ec))
      names.push_back(name);
  }
  sort(names.begin() + 1, names.end());
  return names;
}
string activeProfile() {
  if (!profile.empty())
    return profile;
  auto root = homePath();
  if (root.parent_path().filename() == "profiles")
    return root.filename().string();
  string name;
  ifstream(root / "active_profile") >> name;
  if (name.starts_with("\xef\xbb\xbf"))
    name.erase(0, 3);
  auto list = profiles();
  return find(list.begin(), list.end(), name) != list.end() ? name : "default";
}
fs::path profileHome(const string &name) {
  return name.empty() || name == "default" ? basePath() : basePath() / "profiles" / name;
}
vector<J> sessions(bool github, const string &name) {
  vector<J> rows;
  auto file = profileHome(name) / "state.db";
  if (github) {
    auto dir = g_getenv("COPILOT_HOME");
    file = (!name.empty() ? profiles::directory(providers::Copilot,name) : dir && *dir ? fs::path(dir)
                        : fs::path(g_get_home_dir()) / ".copilot") /
           "session-store.db";
  }
  if (access(file.c_str(), F_OK) != 0)
    return rows;
  sqlite3 *handle = nullptr;
  int rc =
      sqlite3_open_v2(file.c_str(), &handle, SQLITE_OPEN_READONLY, nullptr);
  unique_ptr<sqlite3, decltype(&sqlite3_close)> db(handle, sqlite3_close);
  if (rc != SQLITE_OK)
    throw runtime_error("Cannot read local sessions.");
  sqlite3_stmt *stmt = nullptr;
  if (sqlite3_prepare_v2(handle, github ? providers::copilotSql : sql, -1,
                         &stmt, nullptr) != SQLITE_OK)
    throw runtime_error("Unsupported local history format.");
  unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> query(stmt,
                                                              sqlite3_finalize);
  auto column = [stmt](int i) {
    auto text = reinterpret_cast<const char *>(sqlite3_column_text(stmt, i));
    return string(text ? text : "");
  };
  while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
    auto id = column(0);
    if (id.empty() || id.starts_with("-"))
      continue;
    auto dir = fs::path(column(2)).filename().string();
    rows.push_back(
        {{"sessionId", id},
         {"sessionTitle", column(1)},
         {"provider", github ? "copilot" : "hermes"},
         {"pinned", sqlite3_column_int(stmt, 3) != 0},
         {"projectDisplayName", dir.empty() ? (github ? "Copilot" : "Hermes") : dir}});
  }
  if (rc != SQLITE_DONE)
    throw runtime_error("Local history unavailable. Try Refresh.");
  return rows;
}

void spawn(VteTerminal *term, const string &id) {
  bool github = providers::copilot();
  bool google = providers::gemini();
  bool freebuffAgent = providers::freebuff();
  auto exe = providers::claude() ? claude::executable() : direct::enabled() ? direct::executable(direct::ssh()) : google ? gemini::executable() : freebuffAgent ? freebuff::executable() : executable(github);
  if (exe.empty()) {
    status(string(providers::name()) + " not found in PATH or ~/.local/bin");
    return;
  }
  // VTE merges its environment with the parent's. Drop package-specific
  // paths before Hermes starts its own Python runtime and subprocesses.
  vector<string> args{"/usr/bin/env"};
  for (auto key : {"NEURALDECK_REATTACH", "NEURALDECK_REATTACH_PROJECT",
                   "NEURALDECK_APPDIR", "APPIMAGE", "APPDIR", "ARGV0", "OWD",
                   "LD_LIBRARY_PATH", "GIO_EXTRA_MODULES", "GIO_MODULE_DIR",
                   "GSETTINGS_SCHEMA_DIR", "GDK_PIXBUF_MODULE_FILE",
                   "FONTCONFIG_PATH", "FONTCONFIG_FILE"}) {
    args.emplace_back("-u");
    args.emplace_back(key);
  }
  if (profiles::supports(providers::current)) {
    auto env = profiles::environment(providers::current,profiles::selected[providers::current]);
    args.insert(args.end(),env.begin(),env.end());
  }
  string data = g_getenv("XDG_DATA_DIRS") ? g_getenv("XDG_DATA_DIRS") : "";
  if (auto app = g_getenv("APPDIR");
      app && data.starts_with(string(app) + "/usr/share:"))
    args.push_back("XDG_DATA_DIRS=" + data.substr(data.find(':') + 1));
  string path = string(g_get_home_dir()) + "/.local/bin:" +
                (g_getenv("PATH") ? g_getenv("PATH") : "/usr/bin:/bin");
  // Both portable runtimes keep clipboard helpers beside their libraries.
  if (g_getenv("APPDIR") || g_getenv("NEURALDECK_APPDIR")) {
    std::error_code ec;
    auto dir = fs::read_symlink("/proc/self/exe", ec).parent_path();
    if (g_getenv("APPDIR"))
      dir = dir.parent_path() / "lib";
    auto helpers = dir / "clipboard-bin";
    if (!ec && access(helpers.c_str(), X_OK) == 0)
      path = helpers.string() + ":" + path;
  }
  args.push_back("PATH=" + path);
  args.push_back(exe);
  if (providers::current == providers::Hermes && !profile.empty()) {
    args.emplace_back("--profile");
    args.push_back(profile);
  }
  if (direct::enabled()) {
    try { direct::appendArgs(args, id); }
    catch (const exception &e) {
      direct::signingIn = false;
      status(e.what());
      return;
    }
  }
  else if (providers::claude()) {
    if (setup) {
      args.insert(args.end(), {"auth", "login"});
      setup = false;
    } else if (id.empty()) {
      g_autofree auto uuid = g_uuid_string_random();
      args.insert(args.end(), {"--session-id", uuid});
      g_object_set_data_full(G_OBJECT(term), "active-session-id", g_strdup(uuid), g_free);
    } else args.insert(args.end(), {"--resume", id});
  }
  else if (setup) {
    args.emplace_back((freebuffAgent || google || github) ? "login" : "model");
    if (github) args.emplace_back(providers::deviceCode ? "--device-code" : "--web-flow");
    if (google && providers::deviceCode) args.emplace_back("--no-browser");
    providers::deviceCode = false;
    setup = false;
  } else if (!id.empty()) {
    args.emplace_back(google ? "--conversation" : freebuffAgent ? "--continue" : "--resume");
    args.push_back(id);
  }
  vector<char *> argv;
  for (auto &arg : args)
    argv.push_back(arg.data());
  argv.push_back(nullptr);
  status(direct::ssh() ? string(providers::name()) + " · SSH · " + direct::destination() : string(providers::name()) + " · local");
  string localDir = providers::claude() ? (id.empty() ? claude::directory : claudeData::project(claude::root(), id))
                    : freebuffAgent && !direct::ssh() && !id.empty()
                           ? freebuff::projectRoot(id) : string{};
  auto dir = google && !direct::ssh() ? g_getenv("NEURALDECK_GEMINI_DIR")
             : localDir.empty() ? nullptr : localDir.c_str();
  if (providers::current == providers::Native && !direct::directory.empty()) dir = direct::directory.c_str();
  if (!dir || !g_path_is_absolute(dir)) dir = g_get_home_dir();
  vte_terminal_spawn_async(
      term, VTE_PTY_DEFAULT, dir, argv.data(), nullptr,
      G_SPAWN_DEFAULT, nullptr, nullptr, nullptr, -1, nullptr,
      [](VteTerminal *t, GPid pid, GError *e, gpointer) {
        if (t && !e) {
          g_object_set_data(G_OBJECT(t),"local-pid",GINT_TO_POINTER(pid));
          if (terminal == t && !direct::ssh()) resetFiles();
        }
        if (t && e) {
          g_object_set_data(G_OBJECT(t), "exited", GINT_TO_POINTER(1));
          if (terminal == t)
            status(e->message);
        }
      },
      nullptr);
}

} // namespace hermes
