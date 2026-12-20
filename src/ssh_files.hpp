#pragma once
#include "codex_linux.hpp"
#include "files.hpp"

namespace files {
// The request is data, never a shell fragment. Only the authenticated
// terminal's control socket may handle it. No fallback to local operations.
inline constexpr char remoteFiles[] = R"py(
import json, os, shutil, stat, sys, subprocess
op, path, item, name = json.loads(bytes.fromhex(sys.argv[1]))
def check(s):
    if not s or s in (".", "..") or "/" in s or "\0" in s:
        raise ValueError("Invalid file name")
try:
    if path:
        if not os.path.isabs(path):
            raise ValueError("Expected an absolute remote directory")
        os.chdir(path)
    if op in ("preview", "delete", "rename"):
        check(item)
    if op in ("file", "folder", "rename"):
        check(name)
    if op == "file":
        with open(name, "xb"):
            pass
    elif op == "folder":
        os.mkdir(name)
    elif op == "rename":
        if os.path.lexists(name):
            raise ValueError("Destination already exists")
        subprocess.run(["mv", "-nT", "--", item, name], check=True)
        if os.path.lexists(item):
            raise ValueError("Rename failed or destination exists")
    elif op == "delete":
        if stat.S_ISDIR(os.lstat(item).st_mode):
            shutil.rmtree(item)
        else:
            os.unlink(item)
    elif op == "preview":
        if not stat.S_ISREG(os.lstat(item).st_mode):
            raise ValueError("Preview requires a regular file")
        with os.fdopen(os.open(item, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK), "rb") as f:
            data = f.read(262145)
        if len(data) > 262144 or b"\0" in data:
            raise ValueError("Preview available for text files up to 256 KiB")
        print(json.dumps({"text":data.decode("utf8", "replace")}))
        sys.exit(0)
    entries = []
    with os.scandir(".") as scan:
        for entry in scan:
            try:
                info = entry.stat(follow_symlinks=False)
                entry.name.encode("utf8")
            except (OSError, UnicodeError):
                continue
            entries.append([entry.name, stat.S_ISDIR(info.st_mode), info.st_size])
            if len(entries) >= 10000:
                break
    print(json.dumps({"path":os.getcwd(), "entries":entries}))
except Exception as error:
    print(json.dumps({"error":str(error)}))
)py";

inline Result runSSH(const shared_ptr<direct::Connection> &link, Location loc,
                     Op op, const Entry &entry, const string &name) {
  if (!link || loc.local || loc.id != link->socket)
    throw runtime_error("SSH connection changed. Choose Current to reconnect.");
  if ((op == Op::File || op == Op::Folder || op == Op::Rename) && !valid(name))
    throw runtime_error("Enter a single file or folder name.");
  if ((op == Op::Delete || op == Op::Rename || op == Op::Preview) &&
      !valid(entry.name))
    throw runtime_error("Select an item first.");
  if (op != Op::List && !loc.writable())
    throw runtime_error("Open a remote folder first.");
  constexpr const char *ops[] = {"list",   "preview", "file",
                                 "folder", "rename",  "delete"};
  auto data =
      Json::array({ops[static_cast<int>(op)], loc.path, entry.name, name})
          .dump();
  string command = string("python3 -c '") + remoteFiles + "' ";
  constexpr char hex[] = "0123456789abcdef";
  for (unsigned char c : data) {
    command += hex[c >> 4];
    command += hex[c & 15];
  }
  auto raw = direct::requestSSH(link, command, 30);
  auto j = Json::parse(raw);
  if (j.contains("error"))
    throw runtime_error(j.at("error").get<string>());
  Result result;
  if (op == Op::Preview) {
    result.message = previewText(j.at("text").get<string>());
    return result;
  }
  loc.path = j.at("path").get<string>();
  if (!loc.path.starts_with('/'))
    throw runtime_error("Invalid SSH folder");
  result.location = move(loc);
  for (auto &row : j.at("entries")) {
    auto file = row.at(0).get<string>();
    if (valid(file))
      result.entries.push_back(
          {file, row.at(1).get<bool>(), row.at(2).get<uintmax_t>()});
  }
  sort(result.entries.begin(), result.entries.end(), [](auto &a, auto &b) {
    return a.directory != b.directory ? a.directory : a.name < b.name;
  });
  if (j.at("entries").size() >= 10000)
    result.message = "Showing the first 10,000 entries.";
  return result;
}
} // namespace files
