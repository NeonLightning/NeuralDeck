#pragma once
#include "client.hpp"
#include "claude_data.hpp"

namespace claude {
inline string executable() {
  auto overridePath = g_getenv("NEURALDECK_CLAUDE_EXE");
  if (overridePath && g_path_is_absolute(overridePath))
    return access(overridePath, X_OK) == 0 ? overridePath : "";
  g_autofree auto found = g_find_program_in_path("claude");
  if (found && g_path_is_absolute(found)) return found;
  auto path = fs::path(g_get_home_dir()) / ".local/bin/claude";
  return access(path.c_str(), X_OK) == 0 ? path.string() : "";
}
inline fs::path root() {
  auto dir = g_getenv("CLAUDE_CONFIG_DIR");
  if (dir && g_path_is_absolute(dir)) return dir;
  return fs::path(g_get_home_dir()) / ".claude";
}
inline string directory;
}
