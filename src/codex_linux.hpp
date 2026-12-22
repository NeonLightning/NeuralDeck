#pragma once
#include "client.hpp"
#include "ssh_profiles.hpp"
#include "ssh_askpass.hpp"
#include "codex_connections.hpp"
#include "codex_history.hpp"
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
inline bool passwordAuth = false;
struct Connection {
  Askpass askpass;
  string destination, service, socket;
  bool password;
  Connection(string h, string p, bool passwordMode = false)
      : destination(move(h)), service(move(p)), password(passwordMode) {
    if (!validHost(destination) || !validPort(service))
      throw runtime_error("Invalid SSH destination");
    char dir[] = "/tmp/neuraldeck-ssh-XXXXXX";
    if (!mkdtemp(dir))
      throw runtime_error("Cannot create SSH control directory");
    socket = string(dir) + "/control";
  }
  ~Connection() {
    askpass.clear();
    unlink(socket.c_str());
    rmdir(fs::path(socket).parent_path().c_str());
  }
  vector<string> args(bool history, bool savedPassword = false, bool reuse = false) const {
    vector<string> a{"-S", socket};
    if (!service.empty())
      a.insert(a.end(), {"-p", service});
    if (history || reuse)
      a.insert(a.end(), {history ? "-T" : "-tt", "-o", "BatchMode=yes", "-o",
                         "ProxyCommand=false", "-o", "ControlMaster=no"});
    else
      a.insert(a.end(),
               {"-tt", "-o", "ControlMaster=yes", "-o", "ControlPersist=no"});
    if (password) {
      // Override per-host key settings, including when reusing the control socket.
      a.insert(a.end(), {"-o", "PubkeyAuthentication=no", "-o", "IdentityAgent=none"});
      if (!history && !reuse) {
        a.insert(a.end(), {"-o", "BatchMode=no", "-o", "PasswordAuthentication=yes"});
        if (savedPassword)
          a.insert(a.end(), {"-o", "PreferredAuthentications=password", "-o",
                             "KbdInteractiveAuthentication=no", "-o", "NumberOfPasswordPrompts=1"});
        else
          a.insert(a.end(), {"-o", "PreferredAuthentications=password,keyboard-interactive",
                             "-o", "KbdInteractiveAuthentication=yes"});
      }
    }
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
                         int seconds, const string &input = {}) {
  if (!link || access(link->socket.c_str(), F_OK) != 0)
    throw runtime_error(
        "SSH is not connected yet. Finish signing in and choose Current.");
  vector<string> a{"/usr/bin/timeout", "-k", "1", to_string(seconds),
                   executable(true)};
  auto options = link->args(true);
  a.insert(a.end(), options.begin(), options.end());
  a.push_back(move(command));
  vector<const char *> argv;
  for (auto &s : a)
    argv.push_back(s.c_str());
  argv.push_back(nullptr);
  auto flags = GSubprocessFlags(G_SUBPROCESS_FLAGS_STDIN_PIPE |
      G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
  g_autoptr(GSubprocess) process = g_subprocess_newv(argv.data(), flags, nullptr);
  g_autofree char *out = nullptr;
  if (!process || !g_subprocess_communicate_utf8(process, input.c_str(), nullptr,
                                                  &out, nullptr, nullptr) ||
      !g_subprocess_get_successful(process) || !out)
    throw runtime_error("SSH request failed. Check the connection and remote "
                        "Python 3 installation.");
  return out;
}
inline string codexHistoryCommand(const string &id = {}) {
  g_autofree auto script = g_shell_quote(codexHistoryScript);
  string run = string("python3 -I -c ") + script;
  if (!id.empty()) {
    if (!validId(id)) throw invalid_argument("Invalid Codex session ID");
    return run + " rename " + id;
  }
  // Keep supporting plain Unix hosts without Python.
  string cmd = "if command -v python3 >/dev/null; then " + run +
      R"(; else f="${CODEX_HOME:-$HOME/.codex}/session_index.jsonl"; if test -f "$f"; then tail -c 4194304 "$f"; fi; fi)";
  g_autofree auto quoted = g_shell_quote(cmd.c_str());
  return string("sh -c ") + quoted;
}

inline vector<J> sshCodexRows(istream &in) {
  auto rows = parseIndex(in, true);
  map<string, int> counts;
  for (const auto &row : rows) ++counts[str(row, "sessionTitle")];
  for (auto &row : rows) {
    string detail = "Codex · SSH";
    auto stamp = str(row, "lastActivity");
    g_autoptr(GDateTime) time = g_date_time_new_from_iso8601(stamp.c_str(), nullptr);
    if (time) {
      g_autoptr(GDateTime) local = g_date_time_to_local(time);
      g_autofree auto text = g_date_time_format(local, "%Y-%m-%d %H:%M");
      detail += string(" · ") + text;
    }
    if (counts[str(row, "sessionTitle")] > 1)
      detail = str(row, "sessionId").substr(28) + " · " + detail;
    row["projectDisplayName"] = detail;
  }
  return rows;
}
inline void mutateCodexSession(const shared_ptr<Connection> &link, const string &exe,
                               string op, const string &id) {
  if (!validId(id) || (op != "archive" && op != "unarchive" && op != "delete"))
    throw invalid_argument("Invalid session action");
  string args = op + (op == "delete" ? " --force " : " ") + id;
  if (link) {
    requestSSH(link, "sh -c 'export PATH=\"$HOME/.local/bin:$PATH\"; exec codex " + args + "'", 25);
    return;
  }
  if (exe.empty()) throw runtime_error("Codex not found");
  auto flags = GSubprocessFlags(G_SUBPROCESS_FLAGS_STDOUT_SILENCE | G_SUBPROCESS_FLAGS_STDERR_SILENCE);
  g_autoptr(GSubprocess) proc = g_subprocess_new(flags, nullptr, "/usr/bin/timeout", "25",
      exe.c_str(), op.c_str(), op == "delete" ? "--force" : id.c_str(),
      op == "delete" ? id.c_str() : nullptr, nullptr);
  if (!proc || !g_subprocess_wait_check(proc, nullptr, nullptr))
    throw runtime_error("Codex command failed");
}

inline vector<J> history(bool remote, shared_ptr<Connection> link,
                         providers::Id target, bool archives = false) {
  if (!remote) {
    auto root = g_getenv("CODEX_HOME");
    auto base =
        root && *root ? fs::path(root) : fs::path(g_get_home_dir()) / ".codex";
    ifstream in(base / "session_index.jsonl");
    set<string> archived;
    error_code ec;
    for (auto &file : fs::directory_iterator(base / "archived_sessions", ec)) {
      auto stem = file.path().stem().string();
      if (stem.starts_with("rollout-") && file.path().extension() == ".jsonl" &&
          stem.size() >= 36 && validId(stem.substr(stem.size()-36)))
        archived.insert(stem.substr(stem.size()-36));
    }
    auto rows = parseIndex(in, false);
    erase_if(rows, [&](const J &row) {
      return archived.contains(str(row, "sessionId")) != archives;
    });
    if (archives) {
      for (auto &row : rows) archived.erase(str(row, "sessionId"));
      for (auto &id : archived)
        rows.push_back({{"sessionId",id},{"sessionTitle",id},{"provider","codex-local"},
                        {"projectDisplayName","Archived"}});
    }
    return rows;
  }
  if (!link || access(link->socket.c_str(), F_OK) != 0)
    return {};
  if (target == providers::RemoteGemini) {
    auto rows = gemini::parse(requestSSH(link,
        R"(sh -c 'export PATH="$HOME/.local/bin:$PATH"; exec agy conversations list --sort age --limit 0')", 8));
    for (auto &row : rows) row["provider"] = "gemini-ssh";
    return rows;
  }
  if (archives && target == providers::SSH) {
    g_autofree auto script = g_shell_quote(codexHistoryScript);
    istringstream input(requestSSH(link, string("python3 -I -c ") + script + " archives", 8));
    return sshCodexRows(input);
  }
  bool agent =
      target == providers::RemoteHermes || target == providers::RemoteCopilot;
  auto command = agent ? agentHistoryCommand(target == providers::RemoteCopilot)
                       : codexHistoryCommand();
  istringstream in(requestSSH(link, command, 5));
  if (!agent)
    return sshCodexRows(in);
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
    // Sidebar resumes share the original PTY's authenticated connection.
    bool reuse = !id.empty() && link && access(link->socket.c_str(), F_OK) == 0;
    string secret;
    if (!reuse) {
      if (providers::current == providers::SSH || !link)
        link = make_shared<Connection>(host, port, passwordAuth);
      else
        link = make_shared<Connection>(link->destination, link->service, link->password);
      if (link->password) secret = sshProfiles::secret(config, link->destination, link->service);
      if (!secret.empty()) link->askpass.prepare(args, link->socket, secret);
    }
    auto options = link->args(false, !secret.empty(), reuse);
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
