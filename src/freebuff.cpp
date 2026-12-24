#include "freebuff.hpp"

namespace freebuff {

string executable() {
  if (auto path = g_getenv("NEURALDECK_FREEBUFF_EXE");
      path && g_path_is_absolute(path))
    return access(path, X_OK) == 0 ? path : "";
  g_autofree auto found = g_find_program_in_path("freebuff");
  if (found && g_path_is_absolute(found)) return found;
  auto local = fs::path(g_get_home_dir()) / ".local/bin/freebuff";
  return access(local.c_str(), X_OK) == 0 ? local.string() : "";
}

vector<J> sessions() {
  return freebuffData::sessions(freebuffData::configRoot());
}

string projectRoot(const string &id) {
  return freebuffData::projectRoot(freebuffData::configRoot(), id);
}

} // namespace freebuff
