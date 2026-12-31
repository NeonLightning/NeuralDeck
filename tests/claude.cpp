#include "../src/claude_data.hpp"
#include <cassert>
#include <unistd.h>

int main() {
  namespace fs = std::filesystem;
  namespace cd = claudeData;
  char name[] = "/tmp/nd-claude-XXXXXX";
  fs::path root = mkdtemp(name);
  auto dir = root / "projects/example";
  fs::create_directories(dir / "nested");
  std::string id = "12345678-1234-4234-8234-123456789abc";
  auto file = dir / (id + ".jsonl");
  std::ofstream(dir/"junk.jsonl") << R"({"type":"user","message":{"content":"ignore"}})";
  std::ofstream(file) << "broken\n" << cd::Json{{"type","user"},{"cwd",root.string()},
      {"message",{{"content",cd::Json::array({{{"type","text"},{"text","First prompt"}}})}}}} << "\n";
  auto rows = cd::sessions(root);
  assert(rows.size()==1 && rows[0]["sessionTitle"]=="First prompt");
  assert(cd::project(root,id)==root.string());
  assert(cd::project(root,"../../bad").empty());
  std::ofstream(file,std::ios::app) << std::string(160000,'x') << "\n"
    << R"({"type":"custom-title","customTitle":"New title"})" << "\n";
  fs::last_write_time(file,fs::file_time_type::clock::now()+std::chrono::seconds(2));
  assert(cd::sessions(root)[0]["sessionTitle"]=="New title");
  fs::remove_all(root);
  assert(cd::sessions(root).empty());
}
