#pragma once
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

// Read Freebuff's local chat history without changing it.
namespace freebuffData {
namespace fs = std::filesystem;
using Json = nlohmann::json;

inline fs::path configRoot() {
  if (auto custom = std::getenv("NEURALDECK_FREEBUFF_CONFIG"); custom && *custom)
    return fs::path(custom);
  auto home = std::getenv("HOME");
  return fs::path(home && *home ? home : ".") / ".config" / "manicode";
}

inline bool validId(const std::string &id) {
  if (id.empty() || id.size() > 160 || id == "." || id == "..") return false;
  if (id.front() == '-' || id.find('/') != std::string::npos ||
      id.find('\\') != std::string::npos)
    return false;
  return true;
}

inline std::string readTitle(const fs::path &path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return {};
  std::string data(4096, '\0');
  in.read(data.data(), 4096);
  data.resize(size_t(in.gcount()));
  while (!data.empty() &&
         (data.back() == '\n' || data.back() == '\r' || data.back() == ' ' ||
          data.back() == '\t'))
    data.pop_back();
  return data;
}

// Each project folder is keyed by the base name of its working directory.
// Each chat folder name is its conversation ID for `freebuff --continue`.
inline std::vector<Json> sessions(const fs::path &root) {
  struct Row {
    Json json;
    long long updated;
  };
  std::vector<Row> found;
  std::error_code ec;
  auto projects = root / "projects";
  for (fs::directory_iterator pit(projects, ec), pend; !ec && pit != pend;
       pit.increment(ec)) {
    std::error_code pe;
    if (!pit->is_directory(pe) || pit->is_symlink(pe)) continue;
    auto projectName = pit->path().filename().string();
    if (projectName.empty()) continue;
    std::error_code ce;
    for (fs::directory_iterator cit(pit->path() / "chats", ce), cend;
         !ce && cit != cend; cit.increment(ce)) {
      std::error_code ie;
      if (!cit->is_directory(ie) || cit->is_symlink(ie)) continue;
      auto id = cit->path().filename().string();
      if (!validId(id)) continue;
      auto meta = Json::parse(std::ifstream(cit->path() / "chat-meta.json"),
                              nullptr, false);
      if (!meta.is_object()) meta = Json::object();
      auto messages = cit->path() / "chat-messages.json";
      bool nonEmpty = meta.contains("messageCount") &&
                      meta["messageCount"].is_number() &&
                      meta["messageCount"].get<long long>() > 0;
      if (!nonEmpty) {
        std::error_code se;
        auto size = fs::file_size(messages, se);
        nonEmpty = !se && size > 2;
      }
      if (!nonEmpty) continue;
      auto title = readTitle(cit->path() / "chat-title.txt");
      if (title.empty() && meta.contains("firstPrompt") &&
          meta["firstPrompt"].is_string())
        title = meta["firstPrompt"].get<std::string>();
      if (title.empty()) title = id;
      if (title.size() > 512) title.resize(512);
      std::error_code te;
      auto mtime = fs::last_write_time(messages, te);
      long long updated = te ? 0 : std::chrono::duration_cast<std::chrono::seconds>(
                                      mtime.time_since_epoch()).count();
      found.push_back({Json{{"sessionId", id},
                            {"sessionTitle", title},
                            {"provider", "freebuff"},
                            {"pinned", false},
                            {"projectDisplayName", projectName}},
                       updated});
    }
  }
  std::sort(found.begin(), found.end(), [](const Row &a, const Row &b) {
    if (a.updated != b.updated) return a.updated > b.updated;
    return a.json.at("sessionId").get<std::string>() >
           b.json.at("sessionId").get<std::string>();
  });
  if (found.size() > 1000) found.resize(1000);
  std::vector<Json> rows;
  rows.reserve(found.size());
  for (auto &row : found) rows.push_back(std::move(row.json));
  return rows;
}

// Read the working directory saved with a chat so resume uses the same project.
inline std::string projectRoot(const fs::path &root, const std::string &id) {
  if (!validId(id)) return {};
  std::error_code ec;
  auto projects = root / "projects";
  for (fs::directory_iterator pit(projects, ec), pend; !ec && pit != pend;
       pit.increment(ec)) {
    std::error_code pe;
    if (!pit->is_directory(pe) || pit->is_symlink(pe)) continue;
    auto stateFile = pit->path() / "chats" / id / "run-state.json";
    std::error_code fe;
    if (!fs::is_regular_file(stateFile, fe)) continue;
    auto state = Json::parse(std::ifstream(stateFile), nullptr, false);
    if (!state.is_object()) continue;
    std::string path;
    auto &session = state["sessionState"];
    if (session.is_object() && session.contains("fileContext") &&
        session["fileContext"].is_object()) {
      auto &context = session["fileContext"];
      if (context.contains("projectRoot") && context["projectRoot"].is_string())
        path = context["projectRoot"].get<std::string>();
      if (path.empty() && context.contains("cwd") && context["cwd"].is_string())
        path = context["cwd"].get<std::string>();
    }
    if (path.empty() || !fs::path(path).is_absolute()) return {};
    std::error_code de;
    return fs::is_directory(path, de) ? path : std::string{};
  }
  return {};
}

inline Json commands(bool skills) {
  if (skills)
    return Json::array({{"/skills", "List Freebuff skills"},
                        {"/agents", "Choose an agent"},
                        {"/mcp", "Manage MCP servers"},
                        {"/init", "Create AGENTS.md"}});
  return Json::array({{"/help", "Show Freebuff commands"},
                      {"/login", "Sign in to Freebuff"},
                      {"/new", "Start a new chat"},
                      {"/history", "Browse past chats"},
                      {"/continue", "Resume a saved chat"},
                      {"/model", "Choose a model"},
                      {"/export", "Export the conversation"},
                      {"/copy", "Copy the conversation"},
                      {"/compact", "Summarize context"},
                      {"/init", "Create AGENTS.md"}});
}

} // namespace freebuffData
