#pragma once
#include <filesystem>
#include <string>

namespace gemini {
// Antigravity leaves empty presence files behind. Only a file still open
// by this terminal's child identifies its current conversation.
inline bool alreadyOpen(int pid, const std::string &requested,
                        const std::string &launched) {
  namespace fs = std::filesystem;
  if (requested.empty()) return false;
  if (pid > 0) {
    std::error_code ec;
    auto dir = fs::path("/proc") / std::to_string(pid) / "fd";
    bool hasPresence = false;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
      std::error_code linkError;
      auto path = fs::read_symlink(it->path(), linkError);
      if (linkError || path.extension() != ".lock" ||
          path.parent_path().filename() != "presence" ||
          path.parent_path().parent_path().filename() != "antigravity-cli")
        continue;
      hasPresence = true;
      if (path.stem() == requested) return true;
    }
    if (hasPresence) return false;
  }
  // Also cover repeated clicks while VTE is still starting the CLI.
  return requested == launched;
}
} // namespace gemini
