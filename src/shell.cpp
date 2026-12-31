#include "client.hpp"
#include "logins.hpp"
#include "files.hpp"
#include "protocol.hpp"
#include <sys/signalfd.h>
namespace {
SoupWebsocketConnection *socketConn = nullptr;
GMainLoop *loop;
string pending;
bool plain = false;
string buffered;
guint resumeTimer = 0;
void resumeOutput() {
  if (resumeTimer) g_source_remove(resumeTimer);
  resumeTimer = 0;
  if (!buffered.empty()) {
    cout << buffered << flush;
    buffered.clear();
  }
}
void redrawAfterReplay();
gboolean selectionControl(int fd, GIOCondition condition, gpointer) {
  char commands[64];
  auto n = read(fd, commands, sizeof commands);
  if (n <= 0 || (condition & (G_IO_HUP | G_IO_ERR))) {
    resumeOutput();
    close(fd);
    return G_SOURCE_REMOVE;
  }
  // A redraw request is independent of selection state. A stream read
  // can contain multiple commands, so preserve their order.
  for (int i = 0; i < n; ++i) {
    if (commands[i] == 'R') {
      resumeOutput();
      if (socketConn) redrawAfterReplay();
    } else if (commands[i] == '0') resumeOutput();
    else if (!resumeTimer)
      resumeTimer = g_timeout_add_seconds(30, [](gpointer) -> gboolean {
        resumeTimer = 0;
        resumeOutput();
        return G_SOURCE_REMOVE;
      }, nullptr);
  }
  return G_SOURCE_CONTINUE;
}
void sendFrame(const J &msg) {
  if (socketConn && soup_websocket_connection_get_state(socketConn) ==
                        SOUP_WEBSOCKET_STATE_OPEN) {
    auto line = msg.dump(-1, ' ', false, J::error_handler_t::replace);
    soup_websocket_connection_send_text(socketConn, line.c_str());
  }
}
J sizeFrame() {
  winsize s{};
  ioctl(0, TIOCGWINSZ, &s);
  return {{"type", "resize"},
          {"cols", max(2, int(s.ws_col))},
          {"rows", max(2, int(s.ws_row))}};
}
// CloudCLI replays terminal deltas on reconnect. Its extra banner moves
// the cursor, and back-to-back resizes can collapse into one SIGWINCH.
bool firstOutput = true;
guint redrawTimer = 0;
void redrawAfterReplay() {
  if (redrawTimer) return;
  redrawTimer = g_timeout_add(250, [](gpointer) -> gboolean {
    // Keep both dimensions within the viewport while Codex repaints
    // its bottom rows. Restore the current size even if the user resized.
    auto smaller = sizeFrame();
    for (auto key : {"cols", "rows"})
      smaller[key] = max(2, smaller[key].get<int>() - 1);
    sendFrame(smaller);
    redrawTimer = g_timeout_add(450, [](gpointer) -> gboolean {
      redrawTimer = 0;
      sendFrame(sizeFrame());
      return G_SOURCE_REMOVE;
    }, nullptr);
    return G_SOURCE_REMOVE;
  }, nullptr);
}

void title(string value) {
  cout << "\033]0;NeuralDeck · " << value << "\007" << flush;
}
void message(SoupWebsocketConnection *, int type, GBytes *b, gpointer) {
  if (type != SOUP_WEBSOCKET_DATA_TEXT)
    return;
  gsize n;
  auto p = (const char *)g_bytes_get_data(b, &n);
  auto o = J::parse(p, p + n, nullptr, false);
  string kind = str(o, "type"), data = str(o, "data");
  // CloudCLI emits auth_url for ordinary links too. Only terminal output
  // and connection events should drive the activity indicator.
  if (kind == "output") {
    if (exchange(firstOutput, false) && !plain &&
        data == "\033[36m[Reconnected to existing session]\033[0m\r\n") {
      redrawAfterReplay();
      return;
    }
    if(auto cwd=files::welcome(data); !cwd.empty()) {
      g_autofree auto uri=g_filename_to_uri(cwd.c_str(),nullptr,nullptr);
      if(uri)cout<<"\033]7;"<<uri<<"\007";
    }
    if (resumeTimer && buffered.size() + data.size() > 4 * 1024 * 1024)
      resumeOutput();
    if (resumeTimer) buffered += data;
    else cout << data << flush;
  } else if (kind == "error") {
    cerr << str(o, "message", "CloudCLI error") << endl;
    g_main_loop_quit(loop);
  }
}
gboolean input(gint fd, GIOCondition, gpointer) {
  char buf[16384];
  auto n = read(fd, buf, sizeof buf);
  if (n <= 0) {
    g_main_loop_quit(loop);
    return G_SOURCE_CONTINUE;
  }
  pending.append(buf, n);
  size_t end = pending.size();
  for (size_t i = end; i > 0;) {
    auto ch = (unsigned char)pending[--i];
    if ((ch & 192) == 128)
      continue;
    size_t count = ch < 192 ? 1 : ch < 224 ? 2 : ch < 240 ? 3 : 4;
    if (end - i < count)
      end = i;
    break;
  }
  if (end) {
    sendFrame({{"type", "input"}, {"data", pending.substr(0, end)}});
    pending.erase(0, end);
  }
  return G_SOURCE_CONTINUE;
}
} // namespace
int shell(int argc, char **argv) {
  string project = argv[2], sid = argv[3], url = str(config, "url");
  const auto user = str(config, "username");
  const auto address = url;
  plain = string(argv[4]) == "bash";
  if (!plain && g_strcmp0(g_getenv("NEURALDECK_SELECTION_FD"), "3") == 0)
    g_unix_fd_add(3, G_IO_IN, selectionControl, nullptr);
  bool restart = !plain && string(argv[4]) != "reattach";
  url.replace(0, 4, "ws");
  termios original{}, raw{};
  tcgetattr(0, &original);
  raw = original;
  cfmakeraw(&raw);
  loop = g_main_loop_new(nullptr, false);
  for (;;) {
    title("CONNECTING");
    g_autoptr(SoupMessage) m = request("GET", url + "/shell");
    soup_session_websocket_connect_async(
        http, m, nullptr, nullptr, 0, nullptr,
        [](GObject *o, GAsyncResult *r, gpointer) {
          GError *err = nullptr;
          socketConn =
              soup_session_websocket_connect_finish(SOUP_SESSION(o), r, &err);
          if (err) {
            cerr << err->message << endl;
            g_error_free(err);
          }
          g_main_loop_quit(loop);
        },
        nullptr);
    g_main_loop_run(loop);
    if (socketConn) {
      g_signal_connect(socketConn, "message", G_CALLBACK(message), nullptr);
      g_signal_connect(socketConn, "closed",
                       G_CALLBACK(+[](SoupWebsocketConnection *, gpointer) {
                         g_main_loop_quit(loop);
                       }),
                       nullptr);
      soup_websocket_connection_set_keepalive_interval(socketConn, 20);
      soup_websocket_connection_set_max_incoming_payload_size(socketConn,
                                                              32 * 1024 * 1024);
      tcsetattr(0, TCSANOW, &raw);
      firstOutput = true;
      pending.clear();
      auto in = g_unix_fd_add(0, G_IO_IN, input, nullptr);
      auto initial = sizeFrame();
      auto init = cloudcli::initialize(project, sid, plain, restart,
                                       initial["cols"], initial["rows"],
                                       str(config, "theme") == "light");
      sendFrame(init);
      restart = false;
      auto smaller = initial;
      smaller["cols"] = max(2, initial["cols"].get<int>() - 1);
      sendFrame(smaller);
      sendFrame(initial);
      sigset_t signals;
      sigemptyset(&signals);
      sigaddset(&signals, SIGWINCH);
      pthread_sigmask(SIG_BLOCK, &signals, nullptr);
      int fd = signalfd(-1, &signals, SFD_CLOEXEC | SFD_NONBLOCK);
      auto timer = g_unix_fd_add(
          fd, G_IO_IN,
          [](gint fd, GIOCondition, gpointer p) -> gboolean {
            signalfd_siginfo info;
            while (read(fd, &info, sizeof info) == sizeof info) {
            }
            auto &old = *static_cast<J *>(p);
            auto now = sizeFrame();
            if (now != old) {
              sendFrame(now);
              old = now;
            }
            return G_SOURCE_CONTINUE;
          },
          &initial);
      title(plain ? "SHELL" : "READY");
      g_main_loop_run(loop);
      if (redrawTimer) g_source_remove(exchange(redrawTimer, 0));
      resumeOutput();
      g_source_remove(timer);
      close(fd);
      g_source_remove(in);
      g_object_unref(socketConn);
      socketConn = nullptr;
    }
    title("DISCONNECTED");
    cout << "\r\nDisconnected. Press r to reconnect or F2 to choose a "
            "session.\r\n"
         << flush;
    tcsetattr(0, TCSANOW, &raw);
    char ch;
    do {
      if (read(0, &ch, 1) != 1) {
        tcsetattr(0, TCSANOW, &original);
        return 0;
      }
    } while (ch != 'r' && ch != 'R');
    // This bridge has its own process. Re-read the encrypted login on
    // reconnect, even if another account is now in the foreground.
    auto fresh = J::parse(ifstream(configFile), nullptr, false);
    if (fresh.is_object() && fresh.contains("credentials_v1")) {
      config = move(fresh);
      unlockConfig();
      auto loginsList = logins::list(config);
      auto row = find_if(loginsList.begin(), loginsList.end(), [&](const J &entry) {
        return logins::matches(entry, address, user);
      });
      if (row == loginsList.end() || str(*row, "auth_token").empty()) {
        cerr << "CloudCLI login unavailable. Reopen this terminal." << endl;
        tcsetattr(0, TCSANOW, &original);
        return 1;
      }
      config["auth_token"] = (*row)["auth_token"];
    }
    tcsetattr(0, TCSANOW, &original);
  }
}
