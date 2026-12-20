#include "../src/gemini_session.hpp"
#include <cassert>
#include <fstream>
#include <unistd.h>

int main() {
  namespace fs = std::filesystem;
  using gemini::alreadyOpen;
  assert(alreadyOpen(0, "a", "a"));
  assert(!alreadyOpen(0, "", ""));
  char root[] = "/tmp/nd-presence-XXXXXX";
  if (!mkdtemp(root)) return 1;
  auto path = fs::path(root) / "antigravity-cli/presence";
  fs::create_directories(path);
  {
    std::ofstream lock(path / "b.lock");
    assert(alreadyOpen(getpid(), "b", ""));
    assert(!alreadyOpen(getpid(), "a", "a"));
  }
  assert(!alreadyOpen(getpid(), "b", ""));
  fs::remove_all(root);
}
