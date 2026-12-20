#pragma once
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <sstream>
#include <vector>

namespace gemini {
using Json = nlohmann::json;
inline Json commands(bool skill) {
  if (skill)
    return Json::array({{"/skills", "Manage Antigravity skills"}});
  return Json::array({{"/help", "Show commands"}, {"/model", "Select a model"},
                      {"/resume", "Resume a conversation"}, {"/new", "Start a conversation"},
                      {"/rename", "Rename this conversation"}, {"/usage", "Check quota"},
                      {"/logout", "Sign out of Google"}});
}

// agy 1.6 prints a fixed-width table. Read the header so size and status
// columns can grow. Never interpret titles as command arguments.
inline std::vector<Json> parse(const std::string &output) {
  std::vector<Json> rows;
  std::istringstream input(output);
  std::string line;
  size_t title = std::string::npos, modified = title;
  while (std::getline(input, line)) {
    if (line.starts_with("ID ")) {
      title = line.find("TITLE");
      modified = line.find("MODIFIED");
      continue;
    }
    if (modified >= line.size() || title == std::string::npos ||
        line.size() < 37 || line[36] != ' ') continue;
    auto id = line.substr(0, 36);
    bool valid = true;
    for (size_t i = 0; i < id.size(); ++i) {
      bool dash = i == 8 || i == 13 || i == 18 || i == 23;
      if (dash ? id[i] != '-' : !std::isxdigit((unsigned char)id[i])) valid = false;
    }
    if (!valid) continue;
    auto name = title < line.size() ? line.substr(title) : "";
    auto date = line.substr(modified, 16);
    if (name.empty() || name == "(untitled)") name = "Conversation " + id.substr(0, 8);
    rows.push_back({{"sessionId", id}, {"sessionTitle", name}, {"provider", "gemini"},
                    {"projectDisplayName", date}, {"pinned", false}});
  }
  std::reverse(rows.begin(), rows.end());
  return rows;
}
} // namespace gemini
