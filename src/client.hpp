#pragma once
#include <algorithm>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <glib-unix.h>
#include <gtk/gtk.h>
#include <iostream>
#include <libsoup/soup.h>
#include <memory>
#include <nlohmann/json.hpp>
#include <set>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>
#include <vte/vte.h>
using namespace std;
using J = nlohmann::json;
namespace fs = std::filesystem;
using Action = function<void()>;
using Reply = function<void(J)>;
inline fs::path homeDir, configFile;
inline J config;
inline string str(const J &obj, const char *key, string fallback = "") {
  if (obj.contains(key) && obj[key].is_string())
    return obj[key].get<string>();
  return fallback;
}
inline string escape(const string &s) {
  g_autofree auto p = g_uri_escape_string(s.c_str(), nullptr, false);
  return p;
}
inline void fail(const string &s) { cerr << s << endl; }
string sealedConfig();
void unlockConfig();
void flushPreferences();
void savePreferences();
inline void writeConfig(const string &data) {
  auto path = configFile.string();
  GError *err = nullptr;
  if (!g_file_set_contents_full(path.c_str(), data.c_str(), -1,
                                G_FILE_SET_CONTENTS_CONSISTENT, 0600, &err)) {
    string reason = err->message;
    g_error_free(err);
    throw runtime_error(reason);
  }
  chmod(path.c_str(), 0600);
}
inline void save() {
  flushPreferences();
  writeConfig(sealedConfig());
}
inline SoupSession *http;
inline SoupMessage *request(string method, string url, J body = {},
                            bool auth = true) {
  auto m = soup_message_new(method.c_str(), url.c_str());
  if (!m)
    throw runtime_error("Invalid CloudCLI address");
  soup_message_set_flags(m, SOUP_MESSAGE_NO_REDIRECT);
  if (auth)
    soup_message_headers_replace(
        soup_message_get_request_headers(m), "Authorization",
        ("Bearer " + str(config, "auth_token")).c_str());
  if (!body.is_null()) {
    string s = body.dump();
    auto b = g_bytes_new(s.data(), s.size());
    soup_message_set_request_body_from_bytes(m, "application/json", b);
    g_bytes_unref(b);
  }
  return m;
}
inline J decode(SoupMessage *m, GBytes *b, GError *error) {
  if (error) {
    string s = error->message;
    g_error_free(error);
    throw runtime_error(s);
  }
  gsize n = 0;
  auto p = (const char *)g_bytes_get_data(b, &n);
  auto obj = J::parse(p, p + n, nullptr, false);
  if (!SOUP_STATUS_IS_SUCCESSFUL(soup_message_get_status(m)))
    throw runtime_error(str(obj, "message", soup_message_get_reason_phrase(m)));
  if (obj.is_discarded())
    throw runtime_error("Invalid server response");
  return obj;
}
inline J syncRequest(string method, string url, J body, bool auth) {
  g_autoptr(SoupMessage) m = request(method, url, body, auth);
  GError *err = nullptr;
  g_autoptr(GBytes) b = soup_session_send_and_read(http, m, nullptr, &err);
  return decode(m, b, err);
}
inline unsigned account = 0;
inline GtkWidget *statusLabel = nullptr;
inline void status(string text) {
  if (statusLabel)
    gtk_label_set_text(GTK_LABEL(statusLabel), text.c_str());
}
struct Call {
  unsigned id;
  Reply done;
  bool quiet;
};
inline void api(string method, string path, J body, Reply done, bool quiet = false) {
  try {
    g_autoptr(SoupMessage) m = request(method, str(config, "url") + path, body);
    soup_session_send_and_read_async(
        http, m, 0, nullptr,
        [](GObject *o, GAsyncResult *res, gpointer data) {
          unique_ptr<Call> call(static_cast<Call *>(data));
          auto s = SOUP_SESSION(o);
          auto m = soup_session_get_async_result_message(s, res);
          GError *err = nullptr;
          g_autoptr(GBytes) b = soup_session_send_and_read_finish(s, res, &err);
          if (call->id != account) {
            g_clear_error(&err);
            return;
          }
          try {
            auto reply = decode(m, b, err);
            call->done(reply.at("data"));
          } catch (const exception &e) {
            if (!call->quiet) status(e.what());
          }
        },
        new Call{account, move(done), quiet});
  } catch (const exception &e) {
    if (!quiet) status(e.what());
  }
}
inline void get(string path, Reply done) {
  api("GET", path, nullptr, move(done));
}
inline void action(GtkWidget *w, const char *name, Action fn) {
  g_signal_connect_data(
      w, name, G_CALLBACK(+[](GtkWidget *, gpointer data) {
        auto f = *static_cast<Action *>(data);
        try {
          f();
        } catch (const exception &e) {
          status(e.what());
        }
      }),
      new Action(move(fn)),
      [](gpointer d, GClosure *) { delete static_cast<Action *>(d); },
      G_CONNECT_DEFAULT);
}
inline void pack(GtkWidget *box, GtkWidget *widget, bool expand = false) {
  gtk_box_pack_start(GTK_BOX(box), widget, expand, expand, 0);
}
inline GtkWidget *box(bool vertical = false, int spacing = 6) {
  return gtk_box_new(vertical ? GTK_ORIENTATION_VERTICAL
                              : GTK_ORIENTATION_HORIZONTAL,
                     spacing);
}
inline GtkWidget *label(string text) {
  auto l = gtk_label_new(text.c_str());
  gtk_label_set_xalign(GTK_LABEL(l), 0);
  return l;
}
inline GtkWidget *button(GtkWidget *b, const char *name, Action fn) {
  auto w = gtk_button_new_with_label(name);
  action(w, "clicked", move(fn));
  pack(b, w);
  return w;
}
inline void css(GtkWidget *w, const char *name) {
  gtk_widget_set_name(w, name);
}
inline void styleClass(GtkWidget *w, const char *name) {
  gtk_style_context_add_class(gtk_widget_get_style_context(w), name);
}
inline string text(GtkWidget *e) { return gtk_entry_get_text(GTK_ENTRY(e)); }
inline void copyText(string value) {
  auto cb = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
  gtk_clipboard_set_text(cb, value.c_str(), -1);
  gtk_clipboard_store(cb);
}
inline GtkWidget *win = nullptr;
int shell(int argc, char **argv);
bool login(bool allowLocal = false);
int desktop();
void decorate(GtkWidget *window, GtkWidget *bar = nullptr);
string windowStyle(const string &name);
