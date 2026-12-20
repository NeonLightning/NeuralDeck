#include "../src/gemini.hpp"
#include "../src/providers.hpp"
#include <cassert>

int main() {
  using namespace providers;
  current = Copilot;
  assert(next(true, true, false) == Cloud);
  assert(next(true, true, true) == Gemini);
  current = Gemini;
  assert(next(true, true, true) == Cloud);
  assert(std::string(key()) == "gemini");
  assert(::gemini::parse("No saved conversations found.").empty());
  auto rows = ::gemini::parse(
    "Saved conversations: 2 (total 10 B)\n\n"
    "ID                                    SIZE  MODIFIED          STATUS  TITLE\n"
    "11111111-1111-4111-8111-111111111111  5 B   2026-12-20 11:54  idle    (untitled)\n"
    "22222222-2222-4222-8222-222222222222  5 B   2026-12-20 11:55  idle    Sample title with spaces\n"
    "--invalid-argument------------------  5 B   2026-12-20 11:54  idle    rejected\n");
  assert(rows.size() == 2);
  assert(rows[0]["sessionTitle"] == "Sample title with spaces");
  assert(rows[1]["sessionTitle"] == "Conversation 11111111");
}
