#include "session_refresh.hpp"
#include "ui.hpp"
#include "unread.hpp"
namespace {
vector<J> sessions;
GtkWidget *restoreSSH;
constexpr auto hiddenKey = "hidden_ssh_sessions";
string sshScope() {
  if (providers::current != providers::SSH) return {};
  auto link = direct::connection();
  return link ? J::array({link->destination, link->service}).dump() : string{};
}
void changeVisibility(string id) {
  auto scope = sshScope();
  if (scope.empty()) return;
  auto old = config;
  try {
    if (id.empty()) {
      if (!config.contains(hiddenKey)) return;
      config.at(hiddenKey).erase(scope);
    } else {
      config[hiddenKey][scope][id] = true;
    }
    save();
  } catch (const exception &e) {
    config = move(old);
    status(e.what());
    return;
  }
  showRows();
  status(id.empty() ? "SSH sessions restored" :
         "Removed from this list. Remote history is unchanged.");
}
string base = "/api/providers/sessions/";
string titleOf(const J &row) {
  auto title = str(row, "sessionTitle");
  return title.empty() ? str(row, "sessionId") : title;
}
J &item(GtkListBoxRow *row) {
  return *static_cast<J *>(g_object_get_data(G_OBJECT(row), "item"));
}
unsigned long openRequest = 0;
void openId(string sid) {
  auto request = ++openRequest;
  if (focusCloudSession(sid)) return;
  get(base + escape(sid),
      [sid, request](J d) { if (request == openRequest && !providers::local()) openTerminal(d.at("project").at("path"), sid, "reattach"); });
}
void renameSSH(shared_ptr<direct::Connection> link, string id, string name) {
  if (!link || !direct::validId(id)) return;
  status("Renaming SSH session…");
  thread([link, id, name] {
    bool ok = false;
    try {
      ok = direct::requestSSH(link, direct::codexHistoryCommand(id), 8, name)
               .ends_with("renamed\n");
    } catch (const exception &) {
      // The connection may have been closed while the dialog was open.
    }
    auto done = new Action([link, ok] {
      if (providers::current != providers::SSH || direct::connection() != link)
        return;
      refresh();
      status(ok ? "SSH session renamed" :
             "Could not rename session. Check remote Python 3 and write access.");
    });
    g_idle_add([](gpointer p) -> gboolean {
      unique_ptr<Action> callback(static_cast<Action *>(p));
      (*callback)();
      return G_SOURCE_REMOVE;
    }, done);
  }).detach();
}
void command(J row, string op, shared_ptr<direct::Connection> ssh = {}) {
  auto sid = str(row, "sessionId"), path = base + escape(sid);
  auto reload = [](J) { refresh(); };
  if ((op == "Delete" || op == "Archive") && backgroundConversation(sid)) {
    status("Close the background terminal first.");
    return;
  }
  if (op == "copy")
    return get(path + "/provider-id", [](J d) {
      copyText(d.at("sessionId"));
      status("Codex session ID copied");
    });
  if (op == "pin")
    return api("PUT", path + "/pin",
               {{"isPinned", !row.value("pinned", false)}}, reload);
  if (op == "fork")
    return api("POST", path + "/fork", J::object(), [](J d) {
      refresh();
      openId(d.at("sessionId"));
    });
  auto d = gtk_dialog_new_with_buttons(
      (op + " session").c_str(), GTK_WINDOW(win), GTK_DIALOG_MODAL, "Cancel",
      GTK_RESPONSE_CANCEL, op.c_str(), GTK_RESPONSE_OK, nullptr);
  gtk_container_set_border_width(GTK_CONTAINER(d), 15);
  decorate(d);
  auto area = gtk_dialog_get_content_area(GTK_DIALOG(d));
  auto entry = gtk_entry_new();
  if (op == "Rename") {
    gtk_entry_set_text(GTK_ENTRY(entry), titleOf(row).c_str());
    if (ssh) gtk_entry_set_max_length(GTK_ENTRY(entry), 120);
    gtk_entry_set_width_chars(GTK_ENTRY(entry), 38);
    pack(area, entry);
    gtk_entry_set_activates_default(GTK_ENTRY(entry), true);
    gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_OK);
  } else {
    auto note = label(
        titleOf(row) +
        (op == "Delete" ? "\nPermanently delete this session and its history?"
                        : "\nArchive this session?"));
    gtk_label_set_max_width_chars(GTK_LABEL(note), 48);
    gtk_label_set_line_wrap(GTK_LABEL(note), true);
    pack(area, note);
    gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_CANCEL);
    g_object_ref_sink(entry);
  }
  gtk_widget_show_all(d);
  bool ok = gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_OK;
  auto name = text(entry);
  if (op != "Rename")
    g_object_unref(entry);
  gtk_widget_destroy(d);
  if (!ok)
    return;
  if (op == "Rename") {
    if (name.find_first_not_of(" \n\t") == string::npos || name == titleOf(row)) return;
    if (ssh) return renameSSH(ssh, sid, name);
    api("PUT", path, {{"summary", name}}, reload);
  } else
    api("DELETE", path + (op == "Delete" ? "?force=true" : "?force=false"),
        nullptr, reload);
}
} // namespace
static bool viewingArchive = false;
static GtkWidget *archiveSwitch;
static string displayedSession();
static bool codexList() {
  return providers::current == providers::Native || providers::current == providers::SSH;
}

static void sessionAction(const J &row, string op, providers::Id target,
                          shared_ptr<direct::Connection> link, bool archived) {
  auto current = [=] {
    return providers::current == target && viewingArchive == archived &&
           (target == providers::Native ||
            (target == providers::SSH && link && direct::connection() == link));
  };
  auto id = str(row, "sessionId");
  if (!current() || !direct::validId(id)) return;
  if ((id == displayedSession() || backgroundConversation(id)) && op != "unarchive") {
    status("Close the running session first.");
    return;
  }
  string action = op == "delete" ? "Delete permanently" :
                  op == "archive" ? "Archive session" : "Restore session";
  string location = link ? link->destination + (link->service.empty() ? "" : ":" + link->service)
                         : "This computer";
  auto dialog = gtk_message_dialog_new(GTK_WINDOW(win), GTK_DIALOG_MODAL,
      op == "delete" ? GTK_MESSAGE_WARNING : GTK_MESSAGE_QUESTION,
      GTK_BUTTONS_NONE, "%s?", action.c_str());
  string details = titleOf(row) + "\n" + location + "\n" + id;
  if (op == "delete")
    details += "\n\nCodex will permanently delete this conversation and its history. "
               "This cannot be undone. Close it in other terminals first.";
  gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dialog), "%s", details.c_str());
  gtk_dialog_add_buttons(GTK_DIALOG(dialog), "Cancel", GTK_RESPONSE_CANCEL,
                         action.c_str(), GTK_RESPONSE_ACCEPT, nullptr);
  gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_CANCEL);
  decorate(dialog);
  auto answer = gtk_dialog_run(GTK_DIALOG(dialog));
  gtk_widget_destroy(dialog);
  if (answer != GTK_RESPONSE_ACCEPT || !current() ||
      (op != "unarchive" && (id == displayedSession() || backgroundConversation(id)))) return;
  auto exe = link ? string{} : direct::executable(false);
  status("Updating Codex session…");
  thread([=] {
    bool ok = false;
    try {
      direct::mutateCodexSession(link, exe, op, id);
      ok = true;
    } catch (const exception &) {}
    auto done = new Action([=] {
      if (!current()) return;
      refresh();
      status(ok ? (op == "delete" ? "Session deleted" :
                   op == "archive" ? "Session archived" : "Session restored")
                : "Could not confirm change. Refresh and check Codex CLI support on the target.");
    });
    g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, [](gpointer data) -> gboolean {
      (*static_cast<Action *>(data))();
      return G_SOURCE_REMOVE;
    }, done, [](gpointer data) { delete static_cast<Action *>(data); });
  }).detach();
}

void clearSessions() {
  viewingArchive = false;
  ++openRequest;
  sessionRefresh::pending.reset();
  sessions.clear();
  showRows();
}
static void reloadSessions(bool automatic) {
  if (direct::shell() || disconnectedTerminal() ||
      (direct::ssh() && termWidget && !hasLiveTerminal(providers::current) && !hasConversations(providers::current))) return;
  auto load = sessionRefresh::begin([automatic](vector<J> next) {
    if (!providers::local() && unread::initialize(config))
      savePreferences();
    if (automatic && next == sessions) return;
    sessions = move(next);
    showRows();
    if (!automatic && !direct::ssh())
      status(to_string(sessions.size()) + (providers::local()
          ? " local " + string(providers::name()) + " sessions" : " sessions loaded"));
  });
  if (providers::local()) {
    try {
      bool google = providers::gemini();
      bool native = direct::enabled();
      bool freebuffAgent = providers::freebuff();
      auto read = [google, native, freebuffAgent, archives = viewingArchive && codexList(), remote = direct::ssh(), link = direct::connection(), target = providers::current,
                   github = providers::copilot(), profile = native ? string{} : profiles::supports(providers::current) ? profiles::selected[providers::current] : hermes::activeProfile()] {
        if (native) return direct::history(remote, link, target, archives);
        if (google) return gemini::sessions(profile);
        if (target == providers::Claude) return claudeData::sessions(claude::root());
        if (freebuffAgent) return freebuff::sessions();
        return hermes::sessions(github, profile);
      };
      if (!automatic && !google && !native && !providers::claude()) return load->publish(read());
      load->local(read, [](Action fn) {
        g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, [](gpointer data) -> gboolean {
          (*static_cast<Action *>(data))();
          return G_SOURCE_REMOVE;
        }, new Action(move(fn)), [](gpointer data) { delete static_cast<Action *>(data); });
      });
    } catch (const exception &e) {
      if (!automatic) {
        sessions.clear();
        showRows();
        status(e.what());
      }
    }
    return;
  }
  if (!sessions.empty() && str(sessions.front(), "provider") != "codex") {
    sessions.clear();
    showRows();
  }
  if (!automatic) status("Loading sessions…");
  load->cloud([automatic](string path, Reply reply) {
    api("GET", base + path, nullptr, move(reply), automatic);
  });
}
void refresh() { reloadSessions(false); }
void pollSessions() {
  if (!sessionRefresh::pending.expired() || !gtk_widget_get_mapped(listing) ||
      (gdk_window_get_state(gtk_widget_get_window(win)) & GDK_WINDOW_STATE_ICONIFIED) ||
      gtk_grab_get_current() || (!providers::local() && str(config, "auth_token").empty()))
    return;
  reloadSessions(true);
}
void sessionMenu(GtkListBoxRow *row, GdkEvent *event) {
  if (!row)
    return;
  auto r = item(row);
  auto m = gtk_menu_new();
  if (providers::local()) {
    auto id = str(r, "sessionId");
    if (backgroundConversation(id))
      menuEntry(m, "Close terminal", [id] { closeConversation(id); });
    if (codexList() && str(r,"provider") == providers::key() && direct::validId(id)) {
      auto add = [m, r, target = providers::current, link = direct::connection(),
                  archived = viewingArchive](string label, string op) {
        menuEntry(m, label, [=] { sessionAction(r, op, target, link, archived); });
      };
      if (viewingArchive) add("Restore session", "unarchive");
      else add("Archive session", "archive");
      add("Delete permanently…", "delete");
    }
    if (!viewingArchive)
      menuEntry(m, string("Resume in ")+providers::name(), [id] { openLocal(id); });
    if (!viewingArchive && providers::current == providers::SSH && direct::connection() &&
        str(r, "provider") == providers::key()) {
      menuEntry(m, "Remove from list", [id, link = direct::connection()] {
        if (providers::current == providers::SSH && direct::connection() == link &&
            direct::validId(id))
          changeVisibility(id);
      });
      menuEntry(m, "Rename session", [r, link = direct::connection()] {
        if (providers::current == providers::SSH && direct::connection() == link)
          command(r, "Rename", link);
      });
    }
    menuEntry(m, string("Copy ")+providers::name()+" session ID", [id] { copyText(id); });
    popup(m, event, GTK_WIDGET(row));
    return;
  }
  auto head = gtk_menu_item_new();
  auto b = box(true, 2);
  auto t = label(titleOf(r));
  gtk_label_set_max_width_chars(GTK_LABEL(t), 34);
  gtk_label_set_ellipsize(GTK_LABEL(t), PANGO_ELLIPSIZE_END);
  pack(b, t);
  auto sub = label("Codex session");
  styleClass(sub, "dim-label");
  pack(b, sub);
  gtk_container_add(GTK_CONTAINER(head), b);
  gtk_widget_set_sensitive(head, false);
  gtk_menu_shell_append(GTK_MENU_SHELL(m), head);
  divider(m);
  auto add = [&](string title, string op) {
    menuEntry(m, title, [r, op] { command(r, op); });
  };
  add(r.value("pinned", false) ? "Unpin" : "Pin to top", "pin");
  add("Rename session", "Rename");
  add("Copy Codex session ID", "copy");
  add("Fork session\nContinue from a copy, leaving this one untouched.",
      "fork");
  divider(m);
  auto id = str(r, "sessionId");
  if (backgroundConversation(id))
    menuEntry(m, "Close terminal", [id] { closeConversation(id); });
  add("Archive session", "Archive");
  add("Delete session", "Delete");
  popup(m, event, GTK_WIDGET(row));
}
void viewSession(const string &id) {
  if (!unread::viewing(config, id))
    return;
  savePreferences();
  if (id.empty())
    return;
  for (int i = 0;
       auto row = gtk_list_box_get_row_at_index(GTK_LIST_BOX(listing), i++);) {
    if (str(item(row), "sessionId") != id)
      continue;
    auto marker =
        static_cast<GtkWidget *>(g_object_get_data(G_OBJECT(row), "unread"));
    if (marker) {
      auto normal = homeDir / "themes" / (themeName + "1.png");
      if (GTK_IS_IMAGE(marker) && fs::exists(normal))
        gtk_image_set_from_file(GTK_IMAGE(marker), normal.c_str());
      else {
        gtk_widget_set_no_show_all(marker, true);
        gtk_widget_hide(marker);
      }
      gtk_widget_set_tooltip_text(marker, nullptr);
      g_object_set_data(G_OBJECT(row), "unread", nullptr);
    }
    break;
  }
}
static string displayedSession() {
  if (!termWidget || g_object_get_data(G_OBJECT(termWidget), "exited"))
    return {};
  auto id = static_cast<const char *>(
      g_object_get_data(G_OBJECT(termWidget), "active-session-id"));
  return id ? id : "";
}

void highlightSession() {
  if (!listing) return;
  auto list = GTK_LIST_BOX(listing);
  auto id = displayedSession();
  GtkListBoxRow *match = nullptr;
  if (!id.empty()) {
    for (int i = 0; auto row = gtk_list_box_get_row_at_index(list, i++);) {
      if (str(item(row), "sessionId") == id) {
        match = row;
        break;
      }
    }
  }
  gtk_list_box_select_row(list, match);
}

void showRows() {
  if (!listing) return;
  if (!codexList()) viewingArchive = false;
  gtk_widget_set_visible(archiveSwitch, codexList());
  gtk_button_set_label(GTK_BUTTON(archiveSwitch),
                       viewingArchive ? "Archived · Back to sessions" : "View archived sessions");
  auto list = GTK_LIST_BOX(listing);
  auto selected = gtk_list_box_get_selected_row(list);
  bool focused = selected && gtk_widget_has_focus(GTK_WIDGET(selected));
  // Keyboard navigation can temporarily move away from the running thread.
  auto selectedId = focused ? str(item(selected), "sessionId") : displayedSession();
  auto adjustment = gtk_list_box_get_adjustment(list);
  double scroll = adjustment ? gtk_adjustment_get_value(adjustment) : 0;
  GtkListBoxRow *restore = nullptr;
  auto kids = gtk_container_get_children(GTK_CONTAINER(listing));
  for (auto it = kids; it; it = it->next)
    gtk_widget_destroy(GTK_WIDGET(it->data));
  g_list_free(kids);
  int idx = 0;
  auto scope = sshScope();
  const J *hidden = nullptr;
  if (!viewingArchive && !scope.empty() && config.contains(hiddenKey) && config.at(hiddenKey).contains(scope))
    hidden = &config.at(hiddenKey).at(scope);
  gtk_widget_set_visible(restoreSSH, hidden && !hidden->empty());
  for (auto &r : sessions) {
    if (hidden && hidden->contains(str(r, "sessionId"))) continue;
    auto row = gtk_list_box_row_new();
    if (!selectedId.empty() && selectedId == str(r, "sessionId"))
      restore = GTK_LIST_BOX_ROW(row);
    g_object_set_data_full(G_OBJECT(row), "item", new J(r),
                           [](gpointer p) { delete static_cast<J *>(p); });
    auto line = box(false, 4);
    gtk_container_set_border_width(GTK_CONTAINER(line), 7);
    bool marked = !providers::local() &&
        unread::marked(config, str(r, "sessionId"), str(r, "lastActivity"));
    auto image =
        homeDir / "themes" / (themeName + (marked ? "0.png" : "1.png"));
    if (marked || fs::exists(image)) {
      auto icon = fs::exists(image) ? gtk_image_new_from_file(image.c_str())
                                    : label("●");
      if (marked) {
        gtk_widget_set_tooltip_text(icon, "Unread activity");
        g_object_set_data(G_OBJECT(row), "unread", icon);
      }
      pack(line, icon);
    }
    if (themeName == "Blade" || themeName == "Acid Burn") {
      auto num = label((idx < 9 ? "0" : string()) + to_string(idx + 1));
      styleClass(num, "dim-label");
      if (themeName == "Acid Burn") {
        styleClass(num, "index");
        gtk_widget_set_valign(num, GTK_ALIGN_START);
      }
      pack(line, num);
    }
    ++idx;
    if (r.value("pinned", false))
      pack(line, gtk_image_new_from_icon_name("starred-symbolic",
                                              GTK_ICON_SIZE_MENU));
    auto b = box(true, 2);
    auto title = label(titleOf(r)), sub = label(str(r, "projectDisplayName"));
    styleClass(sub, "dim-label");
    for (auto l : {title, sub}) {
      gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_END);
      pack(b, l);
    }
    pack(line, b, true);
    gtk_container_add(GTK_CONTAINER(row), line);
    gtk_container_add(GTK_CONTAINER(listing), row);
  }
  gtk_widget_show_all(listing);
  if (restore) {
    gtk_list_box_select_row(list, restore);
    if (focused) gtk_widget_grab_focus(GTK_WIDGET(restore));
  }
  if (adjustment) gtk_adjustment_set_value(adjustment, scroll);
}
void bindSessions() {
  action(listing, "destroy", [] { listing = nullptr; });
  archiveSwitch = button(sidebar, "View archived sessions", [] {
    if (!codexList()) return;
    viewingArchive = !viewingArchive;
    sessionRefresh::pending.reset();
    sessions.clear();
    gtk_entry_set_text(GTK_ENTRY(searchBox), "");
    showRows();
    refresh();
  });
  gtk_widget_set_no_show_all(archiveSwitch, true);
  gtk_widget_set_visible(archiveSwitch, codexList());
  restoreSSH = button(sidebar, "Restore removed SSH sessions", [] {
    changeVisibility({});
  });
  gtk_widget_set_no_show_all(restoreSSH, true);
  gtk_widget_hide(restoreSSH);
  gtk_list_box_set_filter_func(
      GTK_LIST_BOX(listing),
      [](GtkListBoxRow *r, gpointer) -> gboolean {
        auto &j = item(r);
        return lower(titleOf(j) + " " + str(j, "projectDisplayName"))
                   .find(lower(text(searchBox))) != string::npos;
      },
      nullptr, nullptr);
  action(searchBox, "search-changed", [] {
    gtk_list_box_invalidate_filter(GTK_LIST_BOX(listing));
    highlightSession();
  });
  g_signal_connect(listing, "row-activated",
                   G_CALLBACK(+[](GtkListBox *, GtkListBoxRow *r, gpointer) {
                     if (viewingArchive) { sessionMenu(r, nullptr); return; }
                     auto id = str(item(r), "sessionId");
                     if (str(item(r), "provider") != providers::key())
                       return;
                     if (providers::local())
                       openLocal(id);
                     else
                       openId(id);
                   }),
                   nullptr);
  g_signal_connect(
      listing, "button-press-event",
      G_CALLBACK(+[](GtkListBox *b, GdkEventButton *e, gpointer) -> gboolean {
        if (e->button != 3)
          return false;
        sessionMenu(gtk_list_box_get_row_at_y(b, int(e->y)), (GdkEvent *)e);
        return true;
      }),
      nullptr);
  g_signal_connect(listing, "popup-menu",
                   G_CALLBACK(+[](GtkListBox *b, gpointer) -> gboolean {
                     sessionMenu(gtk_list_box_get_selected_row(b), nullptr);
                     return true;
                   }),
                   nullptr);
}
