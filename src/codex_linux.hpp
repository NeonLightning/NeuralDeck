#pragma once
#include "client.hpp"
#include "codex_connections.hpp"
#include "hermes_data.hpp"
#include "gemini.hpp"

namespace direct {
inline string executable(bool remote) {
  if (!remote) {
    auto custom = g_getenv("NEURALDECK_CODEX_EXE");
    if (custom && *custom)
      return g_path_is_absolute(custom) && access(custom, X_OK) == 0 ? custom
                                                                     : "";
  }
  auto name = remote ? "ssh" : "codex";
  g_autofree auto found = g_find_program_in_path(name);
  if (found && g_path_is_absolute(found))
    return found;
  auto path = fs::path(g_get_home_dir()) / ".local/bin" / name;
  return access(path.c_str(), X_OK) == 0 ? path.string() : "";
}

// A private control socket lets history queries reuse interactive SSH auth.
// Never fall back to opening another connection from a background refresh.
struct Connection {
  string destination, service, socket;
  Connection(string h, string p) : destination(move(h)), service(move(p)) {
    if (!validHost(destination) || !validPort(service))
      throw runtime_error("Invalid SSH destination");
    char dir[] = "/tmp/neuraldeck-ssh-XXXXXX";
    if (!mkdtemp(dir))
      throw runtime_error("Cannot create SSH control directory");
    socket = string(dir) + "/control";
  }
  ~Connection() {
    unlink(socket.c_str());
    rmdir(fs::path(socket).parent_path().c_str());
  }
  vector<string> args(bool history) const {
    vector<string> a{"-S", socket};
    if (!service.empty())
      a.insert(a.end(), {"-p", service});
    if (history)
      a.insert(a.end(), {"-T", "-o", "BatchMode=yes", "-o",
                         "ProxyCommand=false", "-o", "ControlMaster=no"});
    else
      a.insert(a.end(),
               {"-tt", "-o", "ControlMaster=yes", "-o", "ControlPersist=no"});
    a.insert(a.end(), {"--", destination});
    return a;
  }
};
inline shared_ptr<Connection> links[providers::Count];
inline auto &connection() { return links[providers::current]; }
inline string destination() {
  return connection() ? connection()->destination : host;
}
inline string agentHistoryCommand(bool github) {
  // Only fixed code and the same read-only SQL used locally are sent.
  string script = R"py(import json, os, pathlib, sqlite3, sys
github = sys.argv[1] == "copilot"
root = pathlib.Path(os.getenv("COPILOT_HOME" if github else "HERMES_HOME") or
                    pathlib.Path.home() / (".copilot" if github else ".hermes"))
if not github and (root / "active_profile").is_file():
    profile = (root / "active_profile").read_text(encoding="utf-8-sig").strip()
    if profile and profile not in ("default", ".", "..") and "/" not in profile:
        root = root / "profiles" / profile
db = root / ("session-store.db" if github else "state.db")
if db.is_file():
    conn = sqlite3.connect(db.resolve().as_uri() + "?mode=ro", uri=True, timeout=1)
    for sid, title, cwd, pinned in conn.execute(sys.argv[2]):
        print(json.dumps([sid, title[:512], bool(pinned)]))
)py";
  g_autofree auto sql =
      g_shell_quote(github ? providers::copilotSql : hermes::sql);
  return "python3 -c '" + script + "' " + (github ? "copilot " : "hermes ") +
         sql;
}
inline string requestSSH(const shared_ptr<Connection> &link, string command,
                         int seconds) {
  if (!link || access(link->socket.c_str(), F_OK) != 0)
    throw runtime_error(
        "SSH is not connected yet. Finish signing in and choose Current.");
  vector<string> a{"/usr/bin/timeout", "-k", "1", to_string(seconds),
                   executable(true)};
  auto options = link->args(true);
  a.insert(a.end(), options.begin(), options.end());
  a.push_back(move(command));
  vector<char *> argv;
  for (auto &s : a)
    argv.push_back(s.data());
  argv.push_back(nullptr);
  g_autofree char *out = nullptr;
  int code = 0;
  if (!g_spawn_sync(nullptr, argv.data(), nullptr, G_SPAWN_STDERR_TO_DEV_NULL,
                    nullptr, nullptr, &out, nullptr, &code, nullptr) ||
      code || !out)
    throw runtime_error("SSH request failed. Check the connection and remote "
                        "Python 3 installation.");
  return out;
}
inline vector<J> history(bool remote, shared_ptr<Connection> link,
                         providers::Id target) {
  if (!remote) {
    auto root = g_getenv("CODEX_HOME");
    auto base =
        root && *root ? fs::path(root) : fs::path(g_get_home_dir()) / ".codex";
    ifstream in(base / "session_index.jsonl");
    return parseIndex(in, false);
  }
  if (!link || access(link->socket.c_str(), F_OK) != 0)
    return {};
  if (target == providers::RemoteGemini) {
    auto rows = gemini::parse(requestSSH(link,
        R"(sh -c 'export PATH="$HOME/.local/bin:$PATH"; exec agy conversations list --sort age --limit 0')", 8));
    for (auto &row : rows) row["provider"] = "gemini-ssh";
    return rows;
  }
  bool agent =
      target == providers::RemoteHermes || target == providers::RemoteCopilot;
  auto command =
      agent
          ? agentHistoryCommand(target == providers::RemoteCopilot)
          : R"(sh -c 'f="${CODEX_HOME:-$HOME/.codex}/session_index.jsonl"; if test -f "$f"; then tail -c 4194304 "$f"; fi')";
  istringstream in(requestSSH(link, command, 5));
  if (!agent)
    return parseIndex(in, true);
  vector<J> rows;
  string line;
  bool github = target == providers::RemoteCopilot;
  while (rows.size() < 1000 && getline(in, line)) {
    auto j = J::parse(line, nullptr, false);
    if (!j.is_array() || j.size() != 3 || !j[0].is_string() ||
        !j[1].is_string() || !j[2].is_boolean() ||
        !validAgentId(j[0].get<string>()))
      continue;
    rows.push_back({{"sessionId", j[0]},
                    {"sessionTitle", j[1]},
                    {"pinned", j[2]},
                    {"provider", github ? "copilot-ssh" : "hermes-ssh"},
                    {"projectDisplayName", link->destination}});
  }
  return rows;
}
inline void appendArgs(vector<string> &args, const string &id) {
  if (ssh()) {
    auto &link = connection();
    if (providers::current == providers::SSH || !link)
      link = make_shared<Connection>(host, port);
    else
      link = make_shared<Connection>(link->destination, link->service);
    auto options = link->args(false);
    args.insert(args.end(), options.begin(), options.end());
    if (remoteAgent())
      args.push_back(agentCommand(providers::current, id));
    else if (!shell())
      args.push_back(remoteCommand(id, signingIn));
  } else if (signingIn)
    args.push_back("login");
  else if (!id.empty())
    args.insert(args.end(), {"resume", id});
  signingIn = false;
}
} // namespace direct
