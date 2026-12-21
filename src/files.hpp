#pragma once
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <thread>
#ifdef _WIN32
#include <shellapi.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <gio/gio.h>
#include <unistd.h>
#endif
#include <nlohmann/json.hpp>

namespace files {
using namespace std;
namespace fs = std::filesystem;
using Json = nlohmann::json;
enum class Op { List, Preview, File, Folder, Rename, Delete };
struct Entry {
  string name;
  bool directory = false;
  uintmax_t size = 0;
};
struct Location {
  bool local = false;
  string path, root, id;
  bool writable() const { return !path.empty() && (local || !id.empty()); }
};
struct Result {
  Location location;
  vector<Entry> entries;
  string message;
};
inline fs::path native(const string &s) {
  return fs::path(u8string(s.begin(), s.end()));
}
inline string pathText(const fs::path &p) {
  auto s = p.u8string();
  return string(s.begin(), s.end());
}
inline string join(const Location &loc, const string &name) {
  if (loc.local)
    return pathText(native(loc.path) / native(name));
  return loc.path + (loc.path.ends_with('/') ? "" : "/") + name;
}
inline string parent(const Location &loc) {
  if (loc.local)
    return pathText(native(loc.path).parent_path());
  if (loc.path == loc.root)
    return loc.path;
  auto at = loc.path.rfind('/');
  return at == string::npos ? loc.path : loc.path.substr(0, max(size_t(1), at));
}
// Restore by name across refreshes and by row after a deletion.
struct Selection {
  string name;
  int index;
  int row(const vector<Entry> &entries) const {
    for (size_t i = 0; i < entries.size(); ++i)
      if (entries[i].name == name)
        return int(i);
    return min(max(0, index), int(entries.size()) - 1);
  }
};
inline Selection restoreSelection(const Location &previous,
                                  const Location &next, const string &selected,
                                  int index, Op op, const string &name) {
  if (op == Op::Rename || op == Op::File || op == Op::Folder)
    return {name, index};
  if (previous.path == next.path)
    return {selected, index};
  if (!previous.path.empty() && parent(previous) == next.path)
    return {pathText(native(previous.path).filename()), 0};
  return {"", 0};
}
inline bool valid(const string &name) {
  if (name.empty() || name == "." || name == ".." ||
      name.find_first_of("/\\") != string::npos ||
      any_of(name.begin(), name.end(),
             [](unsigned char c) { return c < 32 || c == 127; }))
    return false;
#ifdef _WIN32
  return name.find_first_of(":*?<>\"|") == string::npos &&
         !name.ends_with('.') && !name.ends_with(' ');
#else
  return g_utf8_validate(name.data(), name.size(), nullptr);
#endif
}
inline string welcome(const string &data) {
  if (!data.starts_with("\033[36mStarting ") &&
      !data.starts_with("\033[36mResuming "))
    return {};
  auto start = data.find(" in: /"), end = data.find("\033[0m");
  if (start == string::npos || end == string::npos || end <= start + 5)
    return {};
  return data.substr(start + 5, end - start - 5);
}
inline string countLabel(size_t n) {
  return to_string(n) + (n == 1 ? " item" : " items");
}
inline string prompt(const Location &loc, const Entry &entry) {
#ifdef _WIN32
  const char *localPrompt =
      "Delete this item? Windows may bypass the Recycle Bin.";
#else
  const char *localPrompt = "Move to Trash?";
#endif
  return string(loc.local ? localPrompt : "Permanently delete from CloudCLI?") +
         "\n\n" + join(loc, entry.name) +
         (entry.directory ? "\n\nThis includes the folder and all its contents."
                          : "");
}
inline constexpr uintmax_t limit = 256 * 1024;
inline string previewText(string s) {
  if (s.size() > limit || s.find('\0') != s.npos)
    return "Preview available for text files up to 256 KiB.";
  return Json::parse(
             Json(s).dump(-1, ' ', false, Json::error_handler_t::replace))
      .get<string>();
}
inline void localChange(Op op, const Location &loc, const Entry &entry,
                        const string &name) {
  auto from = native(join(loc, entry.name)), to = native(join(loc, name));
  if (op == Op::Folder) {
    if (!fs::create_directory(to))
      throw runtime_error("Folder already exists.");
  } else if (op == Op::File) {
#ifdef _WIN32
    auto h = CreateFileW(to.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
      throw runtime_error("Could not create file. Check name and permissions.");
    CloseHandle(h);
#else
    int fd = open(to.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0666);
    if (fd < 0)
      throw system_error(errno, generic_category(), "Create file");
    close(fd);
#endif
  } else if (op == Op::Rename) {
#ifdef _WIN32
    if (!MoveFileW(from.c_str(), to.c_str()))
      throw runtime_error("Rename failed. Check name and permissions.");
#else
    if (renameat2(AT_FDCWD, from.c_str(), AT_FDCWD, to.c_str(),
                  RENAME_NOREPLACE))
      throw system_error(errno, generic_category(), "Rename");
#endif
  } else if (op == Op::Delete) {
#ifdef _WIN32
    auto path = from.wstring() + L'\0';
    SHFILEOPSTRUCTW request{};
    request.wFunc = FO_DELETE;
    request.pFrom = path.c_str();
    request.fFlags = FOF_ALLOWUNDO | FOF_NOERRORUI | FOF_SILENT;
    if (SHFileOperationW(&request) || request.fAnyOperationsAborted)
      throw runtime_error("Delete cancelled or unavailable.");
#else
    g_autoptr(GFile) file = g_file_new_for_path(from.c_str());
    g_autoptr(GError) error = nullptr;
    if (!g_file_trash(file, nullptr, &error))
      throw runtime_error(error->message);
#endif
  }
}
template <class Request>
Result run(Location loc, Op op, Entry entry, string name, Request request) {
  if ((op == Op::Rename || op == Op::File || op == Op::Folder) && !valid(name))
    throw runtime_error("Enter a single file or folder name.");
  if ((op == Op::Preview || op == Op::Delete || op == Op::Rename) &&
      !valid(entry.name))
    throw runtime_error("Select an item first.");
  if (op != Op::List && !loc.writable())
    throw runtime_error("Open a CloudCLI project first.");
  if (op == Op::Preview && entry.size > limit)
    return {loc, {}, "Preview limit is 256 KiB."};
  Result result;
  if (loc.local) {
    if (!native(loc.path).is_absolute())
      throw runtime_error("No local working directory available.");
    if (op == Op::Preview) {
      auto p = native(join(loc, entry.name));
      if (!fs::is_regular_file(fs::symlink_status(p)))
        throw runtime_error("Preview requires a regular file.");
      ifstream input(p, ios::binary);
      if (!input)
        throw runtime_error("Cannot read this file.");
      string data(limit + 1, '\0');
      input.read(data.data(), data.size());
      data.resize(input.gcount());
      return {loc, {}, previewText(move(data))};
    }
    if (op != Op::List)
      localChange(op, loc, entry, name);
    for (auto &file : fs::directory_iterator(native(loc.path))) {
      error_code ec;
      auto filename = pathText(file.path().filename());
      if (!valid(filename))
        continue;
      bool dir = file.is_directory(ec);
      auto size = dir ? 0 : file.file_size(ec);
      result.entries.push_back({filename, dir, ec ? 0 : size});
    }
  } else {
    // CloudCLI exposes files within a registered project. Prefer the deepest
    // matching project and keep operations relative to that root.
    if (loc.id.empty()) {
      auto projects =
          request("GET", "/api/projects?skipSync=1&sessionsLimit=0", nullptr);
      for (const auto &p : projects) {
        auto root = p.value("path", "");
        if (root.empty() || root.size() <= loc.root.size())
          continue;
        if (loc.path == root ||
            loc.path.starts_with(root == "/" ? root : root + "/")) {
          loc.root = root;
          loc.id = p.value("projectId", "");
        }
      }
    }
    Json tree;
    const Json *nodes = &tree;
    if (loc.id.empty()) {
      auto dirs = request(
          "GET", "/api/file-tree/browse-filesystem?path=" + escape(loc.path),
          nullptr);
      loc.path = dirs.at("path");
      tree = move(dirs.at("suggestions"));
      result.message = "Folders only outside CloudCLI projects.";
    } else {
      string base = "/api/file-tree/projects/" + escape(loc.id);
      auto rel = loc.path.substr(loc.root.size());
      if (rel.starts_with('/'))
        rel.erase(0, 1);
      auto item = rel.empty() ? entry.name : rel + "/" + entry.name;
      if (op == Op::Preview) {
        auto data =
            request("GET", base + "/file?filePath=" + escape(item), nullptr);
        return {loc, {}, previewText(data.at("content"))};
      }
      if (op == Op::File || op == Op::Folder)
        request("POST", base + "/files/create",
                Json{{"name", name},
                     {"path", rel},
                     {"type", op == Op::File ? "file" : "directory"}});
      if (op == Op::Rename)
        request("PUT", base + "/files/rename",
                Json{{"oldPath", item}, {"newName", name}});
      if (op == Op::Delete)
        request("DELETE", base + "/files", Json{{"path", item}});
      tree = request("GET", base + "/files", nullptr);

      for (size_t pos = 0; pos < rel.size();) {
        auto end = rel.find('/', pos);
        auto part = rel.substr(pos, end - pos);
        auto it = find_if(nodes->begin(), nodes->end(), [&](const auto &n) {
          return n.value("name", "") == part;
        });
        if (it == nodes->end() || !it->contains("children"))
          throw runtime_error("Folder unavailable in CloudCLI's project tree.");
        nodes = &it->at("children");
        if (end == rel.npos)
          break;
        pos = end + 1;
      }
    }
    for (const auto &f : *nodes) {
      auto filename = f.at("name").get<string>();
      if (valid(filename))
        result.entries.push_back({filename, f.value("type", "") == "directory",
                                  f.value("size", uintmax_t(0))});
    }
  }
  sort(result.entries.begin(), result.entries.end(),
       [](const Entry &a, const Entry &b) {
         return a.directory != b.directory ? a.directory : a.name < b.name;
       });
  result.location = move(loc);
  return result;
}
} // namespace files
