#pragma once
#include "client.hpp"

namespace direct {
// The only on-disk content is this fixed helper in the private control
// directory. The parent check excludes ProxyJump and other nested SSH
// processes.
struct Askpass {
  string helper, pipePath;
  int fd = -1;
  guint timer = 0;
  Askpass() = default;
  Askpass(const Askpass &) = delete;
  ~Askpass() { clear(); }
  void clear() {
    if (timer)
      g_source_remove(timer);
    timer = 0;
    if (fd >= 0)
      close(fd);
    fd = -1;
    if (!pipePath.empty())
      unlink(pipePath.c_str());
    if (!helper.empty())
      unlink(helper.c_str());
    helper.clear();
    pipePath.clear();
  }
  void prepare(vector<string> &args, const string &socket,
               const string &secret) {
    if (secret.size() > 4095 ||
        secret.find_first_of("\n\r\0", 0, 3) != string::npos)
      throw runtime_error("Use the interactive prompt for this SSH password.");
    helper = socket + ".ask";
    pipePath = helper + ".pipe";
    ofstream script(helper);
    script << R"SH(#!/bin/sh
[ "$PPID" = "$NEURALDECK_SSH_PID" ] || exit 1
case "$SSH_ASKPASS_PROMPT:$1" in
  confirm:*|:*"Are you sure you want to continue connecting (yes/no"*)
    printf '%s ' "$1" >/dev/tty || exit 1
    IFS= read -r reply </dev/tty || exit 1
    [ -n "$reply" ] || exit 1
    printf '%s\n' "$reply"
    exit ;;
  none:*) printf '%s\n' "$1" >/dev/tty; exit 1 ;;
esac
case "$1" in
  *"'s password: "*)
    [ -p "$0.pipe" ] || exit 1
    IFS= read -r reply <"$0.pipe" || exit 1
    /usr/bin/rm -f -- "$0.pipe"
    printf '%s\n' "$reply" ;;
  *) exit 1 ;;
esac
)SH";
    script.close();
    if (!script || chmod(helper.c_str(), 0700) ||
        access(helper.c_str(), X_OK) || mkfifo(pipePath.c_str(), 0600) ||
        (fd = open(pipePath.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC)) < 0 ||
        write(fd, (secret + "\n").data(), secret.size() + 1) !=
            ssize_t(secret.size() + 1)) {
      clear();
      throw runtime_error("Cannot prepare saved SSH password. Clear the "
                          "password to use the terminal prompt.");
    }
    timer = g_timeout_add_seconds(
        120,
        [](gpointer p) -> gboolean {
          auto self = static_cast<Askpass *>(p);
          self->timer = 0;
          self->clear();
          return G_SOURCE_REMOVE;
        },
        this);
    // args ends in the SSH executable, following /usr/bin/env and its options.
    args.insert(args.end() - 1,
                {"SSH_ASKPASS=" + helper, "SSH_ASKPASS_REQUIRE=force",
                 "/bin/sh", "-c", R"(export NEURALDECK_SSH_PID=$$; exec "$@")",
                 "sh"});
    args.insert(args.end(), {"-o", "PreferredAuthentications=password", "-o",
                             "NumberOfPasswordPrompts=1"});
  }
};
} // namespace direct
