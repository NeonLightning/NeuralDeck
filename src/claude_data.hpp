#pragma once
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <nlohmann/json.hpp>
#include <vector>

namespace claudeData {
namespace fs = std::filesystem;
using Json = nlohmann::json;

inline bool uuid(const std::string &s) {
  if (s.size() != 36) return false;
  for (size_t i = 0; i < s.size(); ++i) {
    bool dash = i == 8 || i == 13 || i == 18 || i == 23;
    if (dash ? s[i] != '-' : !std::isxdigit(static_cast<unsigned char>(s[i]))) return false;
  }
  return true;
}

struct Entry {
  fs::file_time_type time;
  std::string cwd, prompt, title;
};

inline std::string text(const Json &j, const char *key) {
  auto it = j.find(key);
  return it != j.end() && it->is_string() ? it->get<std::string>() : "";
}

// Inspect only the start and end. Tool results in long chats can be many MB.
inline Entry read(const fs::path &path, fs::file_time_type time) {
  Entry e{time, {}, {}, {}};
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  std::streamoff size = in.tellg();
  constexpr std::streamoff block = 65536;
  auto scan = [&](std::streamoff start, std::streamoff count) {
    std::string data(count, '\0');
    in.seekg(start);
    in.read(data.data(), count);
    data.resize(in.gcount());
    for (size_t i = 0, end; i < data.size(); i = end + 1) {
      end = std::min(data.size(), data.find('\n', i));
      auto j = Json::parse(data.begin()+i, data.begin()+end, nullptr, false);
      if (!j.is_object()) continue;
      auto type = text(j, "type");
      if (type == "custom-title") e.title = text(j, "customTitle");
      if (type == "ai-title" && e.title.empty()) e.title = text(j, "aiTitle");
      if (type != "user" && type != "assistant") continue;
      if (e.cwd.empty()) e.cwd = text(j, "cwd");
      if (type != "user" || !e.prompt.empty() || j["isMeta"] == true) continue;
      auto &msg = j["message"];
      auto prompt = text(msg, "content");
      if (msg.is_object() && msg["content"].is_array())
        for (auto &item : msg["content"])
          if (text(item,"type") == "text") { prompt = text(item, "text"); break; }
      if (!prompt.starts_with("<")) e.prompt = prompt;
    }
  };
  if (size > 2 * block) {
    scan(0, block);
    scan(size-block, block);
  } else if (size > 0) scan(0, size);
  return e;
}

inline std::vector<Json> sessions(const fs::path &root, const std::string &lookup = {},
                                  std::string *directory = nullptr) {
  static std::mutex mutex;
  static std::map<fs::path, Entry> cache;
  std::lock_guard lock(mutex);
  std::vector<std::pair<fs::file_time_type, fs::path>> files;
  std::error_code ec;
  for (fs::directory_iterator d(root / "projects", ec), end; !ec && d != end; d.increment(ec)) {
    std::error_code de;
    if (!fs::is_directory(d->symlink_status(de))) continue;
    for (fs::directory_iterator f(d->path(), de); !de && f != end; f.increment(de)) {
      std::error_code fe;
      auto path = f->path();
      if (path.extension() != ".jsonl" || !fs::is_regular_file(f->symlink_status(fe))) continue;
      auto id = path.stem().string();
      if (!uuid(id) || (!lookup.empty() && id != lookup)) continue;
      auto time = f->last_write_time(fe);
      if (!fe) files.emplace_back(time, path);
    }
  }
  std::sort(files.rbegin(), files.rend());
  std::vector<Json> rows;
  std::map<fs::path, Entry> live;
  for (const auto &[time,path] : files) {
    auto id = path.stem().string();
    auto it = cache.find(path);
    auto e = it != cache.end() && it->second.time == time ? it->second : read(path,time);
    if (directory) {
      auto dir = fs::path(std::u8string(e.cwd.begin(), e.cwd.end()));
      if (e.cwd.find('\0') == std::string::npos && dir.is_absolute() && fs::is_directory(dir,ec)) *directory = e.cwd;
      break;
    }
    live.emplace(path,e);
    if (e.prompt.empty() && e.title.empty() && e.cwd.empty()) continue;
    auto title = e.title.empty() ? e.prompt : e.title;
    title.resize(std::min(title.size(),title.find_first_of("\r\n")));
    if (title.size() > 160) {
      size_t n = 160;
      while (n && (title[n] & 0xc0) == 0x80) --n;
      title.resize(n);
    }
    rows.push_back({{"sessionId",id},{"sessionTitle",title.empty()?id:title},
                    {"provider","claude"},{"pinned",false},{"projectDisplayName",e.cwd}});
    if (rows.size() == 1000) break;
  }
  if (!directory) cache.swap(live);
  return rows;
}

inline std::string project(const fs::path &root, const std::string &id) {
  std::string result;
  if (uuid(id)) sessions(root,id,&result);
  return result;
}

inline Json commands(bool skills) {
  if (skills) return Json::array({{"/skills","Manage skills"},{"/agents","Manage subagents"},
                                  {"/mcp","Manage MCP servers"}});
  return Json::array({{"/help","Show commands"},{"/login","Sign in"},{"/logout","Sign out"},
                      {"/model","Choose a model"},{"/resume","Resume a conversation"},
                      {"/compact","Summarize context"},{"/usage","Show usage"},{"/status","Show status"}});
}
} // namespace claudeData
