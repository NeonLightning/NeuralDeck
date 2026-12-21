#include "../src/task_alert.hpp"
#include <cassert>
using namespace alerts;
int main() {
  Monitor m;
  assert(m.check("› ready", 1) == Event::None);
  assert(m.check("Working (esc to interrupt)", 100) == Event::None);
  assert(m.check("Do you want to proceed?", 200) == Event::Input);
  assert(m.check("Do you want to proceed?", 300) == Event::None);
  assert(m.check("Thinking…", 400) == Event::None);
  assert(m.check("› ready", 500) == Event::None);
  assert(m.check("Working...", 800) == Event::None);
  assert(m.check("unrelated", 9000) == Event::None);
  assert(m.check("❯ Ask anything", 10000) == Event::None);
  assert(m.check("❯ Ask anything", 11600) == Event::Finished);
  assert(m.check("❯ Ask anything", 15000) == Event::None);
  assert(m.check("Waiting for approval", 18000) == Event::Input);
}
