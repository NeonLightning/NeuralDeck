#include "../src/freebuff_data.hpp"
#include <cassert>
#include <cstdlib>
#include <fstream>
#include <unistd.h>

int main() {
  namespace fs = std::filesystem;
  namespace fb = freebuffData;
  char tmp[] = "/tmp/nd-freebuff-test-XXXXXX";
  auto dir = mkdtemp(tmp);
  assert(dir);
  auto root = fs::path(dir), project = root / "demo";
  auto chat = root / "projects/demo/chats/2026-12-23T22-00-00.000Z";
  fs::create_directories(chat);
  fs::create_directories(project);
  {
    std::ofstream(chat / "chat-title.txt") << "Fix build\n";
    std::ofstream(chat / "chat-meta.json")
        << R"({"messageCount":2,"firstPrompt":"hi","messagesSize":1,"messagesMtimeMs":1})";
    std::ofstream(chat / "chat-messages.json")
        << R"([{"role":"user","content":"hi"}])";
    nlohmann::json state{{"sessionState",
                          {{"fileContext",
                            {{"projectRoot", project.string()},
                             {"cwd", project.string()}}}}}};
    std::ofstream(chat / "run-state.json") << state.dump();
  }
  auto empty = root / "projects/demo/chats/empty";
  fs::create_directories(empty);
  std::ofstream(empty / "chat-meta.json") << R"({"messageCount":0})";
  auto bad = root / "projects/demo/chats/-bad";
  fs::create_directories(bad);
  std::ofstream(bad / "chat-messages.json") << "[]";

  auto rows = fb::sessions(root);
  assert(rows.size() == 1);
  assert(rows[0]["sessionId"] == "2026-12-23T22-00-00.000Z");
  assert(rows[0]["sessionTitle"] == "Fix build");
  assert(rows[0]["provider"] == "freebuff");
  assert(rows[0]["projectDisplayName"] == "demo");
  assert(fb::projectRoot(root, "2026-12-23T22-00-00.000Z") == project.string());
  assert(fb::projectRoot(root, "missing").empty());
  assert(!fb::validId(""));
  assert(!fb::validId(".."));
  assert(!fb::validId("../x"));
  assert(!fb::validId("-bad"));
  assert(fb::validId("2026-12-23T22-00-00.000Z"));
  fs::remove_all(root);
}
