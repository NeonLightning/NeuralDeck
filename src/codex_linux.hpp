#pragma once
#include "client.hpp"
#include "codex_connections.hpp"

namespace direct {
inline string executable(bool remote) {
  if (!remote) {
    auto custom = g_getenv("NEURALDECK_CODEX_EXE");
    if (custom && *custom)
      return g_path_is_absolute(custom) && access(custom, X_OK) == 0 ? custom : "";
  }
  auto name = remote ? "ssh" : "codex";
  g_autofree auto found = g_find_program_in_path(name);
  if (found && g_path_is_absolute(found)) return found;
  auto path = fs::path(g_get_home_dir()) / ".local/bin" / name;
  return access(path.c_str(), X_OK) == 0 ? path.string() : "";
}

// A private control socket lets history queries reuse interactive SSH auth.
// Never fall back to opening another connection from a background refresh.
struct Connection {
  string destination, service, socket;
  Connection(string h, string p) : destination(move(h)), service(move(p)) {
    if (!validHost(destination) || !validPort(service)) throw runtime_error("Invalid SSH destination");
    char dir[] = "/tmp/neuraldeck-ssh-XXXXXX";
    if (!mkdtemp(dir)) throw runtime_error("Cannot create SSH control directory");
    socket = string(dir) + "/control";
  }
  ~Connection() {
    unlink(socket.c_str());
    rmdir(fs::path(socket).parent_path().c_str());
  }
  vector<string> args(bool history) const {
    vector<string> a{"-S",socket};
    if (!service.empty()) a.insert(a.end(),{"-p",service});
    if (history)
      a.insert(a.end(),{"-T","-o","BatchMode=yes","-o","ProxyCommand=false","-o","ControlMaster=no"});
    else
      a.insert(a.end(),{"-tt","-o","ControlMaster=yes","-o","ControlPersist=no"});
    a.insert(a.end(),{"--",destination});
    return a;
  }
};
inline shared_ptr<Connection> connection;
inline vector<J> history(bool remote, shared_ptr<Connection> link) {
  if (!remote) {
    auto root = g_getenv("CODEX_HOME");
    auto base = root && *root ? fs::path(root) : fs::path(g_get_home_dir()) / ".codex";
    ifstream in(base / "session_index.jsonl");
    return parseIndex(in, false);
  }
  if (!link || access(link->socket.c_str(), F_OK) != 0) return {};
  vector<string> a{"/usr/bin/timeout", "-k", "1", "5", executable(true)};
  auto options = link->args(true);
  a.insert(a.end(), options.begin(), options.end());
  a.push_back(R"(sh -c 'f="${CODEX_HOME:-$HOME/.codex}/session_index.jsonl"; if test -f "$f"; then tail -c 4194304 "$f"; fi')");
  vector<char*> argv;
  for (auto &s : a) argv.push_back(s.data());
  argv.push_back(nullptr);
  g_autofree char *out = nullptr;
  int code = 0;
  if (!g_spawn_sync(nullptr,argv.data(),nullptr,G_SPAWN_STDERR_TO_DEV_NULL,
                    nullptr,nullptr,&out,nullptr,&code,nullptr) || code || !out)
    throw runtime_error("SSH history unavailable");
  istringstream in(out);
  return parseIndex(in, true);
}
inline void appendArgs(vector<string> &args, const string &id) {
  if (ssh()) {
    connection = make_shared<Connection>(host, port);
    auto options = connection->args(false);
    args.insert(args.end(), options.begin(), options.end());
    args.push_back(remoteCommand(id,signingIn));
  } else if (signingIn) args.push_back("login");
  else if (!id.empty()) args.insert(args.end(),{"resume",id});
  signingIn = false;
}
} // namespace direct
