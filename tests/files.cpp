// Compile on Linux with g++ -std=c++20 tests/files.cpp $(pkg-config --cflags
// --libs gio-2.0)
#include <cassert>
#include <gio/gio.h>
#include <string>
std::string escape(const std::string &s) {
  g_autofree auto p = g_uri_escape_string(s.c_str(), nullptr, false);
  return p;
}
#include "../src/files.hpp"

int main() {
  using namespace files;
  assert(welcome("\033[36mStarting terminal in: /demo/my folder\033[0m\r\n") ==
         "/demo/my folder");
  assert(!valid(".") && !valid("..") && !valid("a/b") && !valid("\n"));
  assert(valid("a b.txt"));
  Location previous{false, "/demo/src", "/"}, root{false, "/demo", "/"};
  vector<Entry> rows{{"a"}, {"src"}, {"z"}};
  assert(restoreSelection(previous, root, "z", 2, Op::List, "").row(rows) == 1);
  assert(restoreSelection(root, root, "z", 1, Op::List, "").row(rows) == 2);
  assert(restoreSelection(root, root, "b", 0, Op::Rename, "src").row(rows) ==
         1);
  assert(restoreSelection(root, root, "b", 3, Op::Delete, "").row(rows) == 2);
  assert(restoreSelection(root, root, "b", 3, Op::Delete, "").row({}) == -1);
  int deletes = 0;
  auto request = [&](string method, string path, Json body) -> Json {
    if (path.starts_with("/api/projects?"))
      return Json::parse(
          R"([{"projectId":"outer","path":"/demo"},{"projectId":"inner","path":"/demo/app"}])");
    assert(path.starts_with("/api/file-tree/projects/inner/"));
    if (method == "DELETE") {
      assert(body.at("path") == "src/a b.txt");
      ++deletes;
      return Json::object();
    }
    if (path.ends_with("/file?filePath=src%2Fa%20b.txt"))
      return Json{{"content", "sample"}};
    assert(path.ends_with("/files"));
    return Json::parse(
        R"([{"type":"directory","name":"src","children":[{"type":"file","name":"a b.txt","size":6}]}])");
  };
  auto project = run({false, "/demo/app/src"}, Op::List, {}, "", request);
  assert(project.entries.size() == 1 &&
         parent(project.location) == "/demo/app");
  auto item = project.entries.at(0);
  assert(run(project.location, Op::Preview, item, "", request).message ==
         "sample");
  run(project.location, Op::Delete, item, "", request);
  assert(deletes == 1);
  g_autofree auto dir = g_dir_make_tmp("neuraldeck-files-XXXXXX", nullptr);
  assert(dir);
  g_setenv("XDG_DATA_HOME", dir, true);
  g_setenv("HOME", dir, true);
  auto folder = fs::path(dir) / "work";
  fs::create_directory(folder);
  Location local{true, folder.string()};
  run(local, Op::Folder, {}, "fixture", request);
  run(local, Op::File, {}, "a.txt", request);
  ofstream(folder / "a.txt") << "hello";
  assert(run(local, Op::Preview, {"a.txt"}, "", request).message == "hello");
  run(local, Op::Rename, {"a.txt"}, "b.txt", request);
  assert(fs::exists(folder / "b.txt"));
  run(local, Op::Delete, {"b.txt"}, "", request);
  ofstream(folder / "fixture" / "nested") << "nested";
  run(local, Op::Delete, {"fixture", true}, "", request);
  assert(fs::is_empty(folder));
  assert(fs::exists(fs::path(dir) / "Trash/files/fixture/nested"));
  assert(fs::exists(fs::path(dir) / "Trash/files/b.txt"));
  fs::remove_all(dir);
}
