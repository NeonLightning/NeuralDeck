#include "../src/active_session.hpp"
#include <cassert>
#include <unistd.h>

int main() {
  namespace fs = std::filesystem;
  using activeSession::hermes;
  using activeSession::copilot;
  char root[] = "/tmp/nd-active-XXXXXX";
  if (!mkdtemp(root)) return 1;
  auto home = fs::path(root);
  auto pid = getpid();
  assert(hermes(home, pid, "a", "a"));
  assert(!hermes(home, pid, "", ""));
  fs::create_directories(home / "runtime");
  auto registry = home / "runtime/active_sessions.json";
  std::ofstream(registry) << R"({"entries":[{"pid":)" << pid
      << R"(,"session_id":"b"},{"pid":0,"session_id":"a"}]})";
  assert(hermes(home, pid, "b", ""));
  assert(!hermes(home, pid, "a", "a"));
  std::ofstream(registry) << "{";
  assert(hermes(home, pid, "a", "a"));
  auto state = home / "session-state/b";
  fs::create_directories(state);
  {
    std::ofstream db(state / "session.db");
    assert(copilot(pid, "b", ""));
    assert(!copilot(pid, "a", "a"));
  }
  assert(copilot(pid, "a", "a"));
  assert(!copilot(pid, "b", ""));
  fs::remove_all(home);
}
