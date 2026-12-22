#include "../src/account_profiles.hpp"
#include <cassert>

int main() {
  char tmp[] = "/tmp/nd-profile-test-XXXXXX";
  auto dir = mkdtemp(tmp);
  assert(dir);
  setenv("XDG_DATA_HOME",dir,1);
  using namespace providers;
  for (auto bad : {"", ".", "..", "a/b", "Default", " foo", "line\nfeed"})
    assert(!profiles::valid(bad));
  for (auto id : {Gemini, Copilot}) {
    assert(profiles::environment(id,"").empty());
    profiles::create(id,"Work");
    profiles::create(id,"Personal");
    assert((profiles::list(id) == vector<string>{"","Personal","Work"}));
    assert(profiles::environment(id,"Work") != profiles::environment(id,"Personal"));
    assert(profiles::directory(id,"Work") != profiles::directory(id,"Personal"));
    bool rejected = false;
    try { profiles::create(id,"Work"); } catch (const exception &) { rejected = true; }
    assert(rejected);
    fs::create_directory_symlink(dir,profiles::base(id)/"Link");
    assert(profiles::list(id).size() == 3);
  }
  assert(profiles::directory(Gemini,"Work") != profiles::directory(Copilot,"Work"));
  fs::remove_all(dir);
}
