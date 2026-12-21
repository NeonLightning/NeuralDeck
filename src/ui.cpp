#include "session_refresh.hpp"
#include "terminal_widget.hpp"
#include "window_size.hpp"
#include "linux_update.hpp"
#include "protocol.hpp"
#include "logins.hpp"
#include "ui.hpp"
#include "commands.hpp"
#include "shortcuts.hpp"
void bindSessions();
static J skills = J::array();
void loadSkills() {
  skills = J::array();
  auto path = project();
  string url = "/api/providers/codex/skills";
  if (!path.empty())
    url += "?workspacePath=" + escape(path);
  get(url, [path](J d) {
    if (project() == path)
      skills = d.at("skills");
  });
}
static GtkWidget *dialog(const char *title, int width, int height) {
  auto d = gtk_dialog_new_with_buttons(title, GTK_WINDOW(win), GTK_DIALOG_MODAL,
                                       "Close", GTK_RESPONSE_CLOSE, nullptr);
  gtk_window_set_default_size(GTK_WINDOW(d), width, height);
  decorate(d);
  gtk_container_set_border_width(GTK_CONTAINER(d), 12);
  gtk_box_set_spacing(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(d))), 10);
  return d;
}
static void showShortcuts() {
  auto d = dialog("Keyboard shortcuts", 540, 530);
  auto grid = gtk_grid_new();
  gtk_grid_set_row_spacing(GTK_GRID(grid), 8);
  gtk_grid_set_column_spacing(GTK_GRID(grid), 24);
  gtk_container_set_border_width(GTK_CONTAINER(grid), 10);
  int i = 0;
  for (auto [key, desc] : cloudcli::shortcuts) {
    if (providers::local() && (string(key) == "?" || string(key) == "/"))
      continue;
    auto keyLabel = label("");
    g_autofree auto markup = g_markup_printf_escaped("<b>%s</b>", key);
    gtk_label_set_markup(GTK_LABEL(keyLabel), markup);
    gtk_grid_attach(GTK_GRID(grid), keyLabel, 0, i, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), label(desc), 1, i++, 1, 1);
  }
  pack(gtk_dialog_get_content_area(GTK_DIALOG(d)), scroll(grid), true);
  gtk_widget_show_all(d);
  gtk_dialog_run(GTK_DIALOG(d));
  gtk_widget_destroy(d);
  if (termWidget)
    gtk_widget_grab_focus(termWidget);
}
void help() {
  if (direct::shell()) { showShortcuts(); return; }
  auto d = dialog(direct::codex() && direct::enabled()?"Codex commands and skills":providers::gemini()?"Gemini commands and skills":providers::copilot()?"Copilot commands and skills":providers::local() ? "Hermes commands and skills" : "Commands & Skills", 720, 540);
  auto tabs = gtk_notebook_new();
  pack(gtk_dialog_get_content_area(GTK_DIALOG(d)), tabs, true);
  for (bool skill : {false, true}) {
    auto b = box(true), query = gtk_search_entry_new(),
         list = gtk_list_box_new();
    gtk_notebook_append_page(GTK_NOTEBOOK(tabs), b,
                             label(skill ? "Skills" : "Commands"));
    pack(b, query);
    pack(b, scroll(list), true);
    auto items = direct::enabled() && direct::codex() ? (skill ? J::array({{"/skills", "List Codex skills"}}) : J::parse(suggestions)) : providers::gemini()?gemini::commands(skill):providers::copilot()?providers::commands(skill):providers::local() ? hermes::commands(skill) : skill ? skills : J::parse(suggestions);
    for (auto &i : items) {
      string cmd = skill && !providers::local() ? "$" + str(i, "name") : i.at(0).get<string>();
      string desc = skill && !providers::local() ? str(i, "description") : i.at(1).get<string>();
      auto row = gtk_list_box_row_new(), line = box(true, 2);
      gtk_container_set_border_width(GTK_CONTAINER(line), 6);
      pack(line, label(cmd));
      auto summary = label(desc);
      gtk_label_set_line_wrap(GTK_LABEL(summary), true);
      styleClass(summary, "dim-label");
      pack(line, summary);
      gtk_container_add(GTK_CONTAINER(row), line);
      gtk_container_add(GTK_CONTAINER(list), row);
      gtk_widget_set_name(row, cmd.c_str());
      g_object_set_data_full(G_OBJECT(row), "search",
                             g_strdup(lower(cmd + " " + desc).c_str()), g_free);
    }
    gtk_list_box_set_filter_func(
        GTK_LIST_BOX(list),
        [](GtkListBoxRow *r, gpointer q) -> gboolean {
          return string((char *)g_object_get_data(G_OBJECT(r), "search"))
                     .find(lower(text(GTK_WIDGET(q)))) != string::npos;
        },
        query, nullptr);
    action(query, "search-changed",
           [list] { gtk_list_box_invalidate_filter(GTK_LIST_BOX(list)); });
    g_signal_connect(
        list, "row-activated",
        G_CALLBACK(+[](GtkListBox *, GtkListBoxRow *r, gpointer dlg) {
          string cmd = gtk_widget_get_name(GTK_WIDGET(r));
          if (!terminal || !cmd.starts_with("/") && !cmd.starts_with("$"))
            return;
          if (!providers::local())
            cmd = cmd.substr(0, cmd.find(' '));
          cmd += " ";
          vte_terminal_feed_child(terminal, cmd.c_str(), -1);
          gtk_dialog_response(GTK_DIALOG(dlg), GTK_RESPONSE_CLOSE);
        }),
        d);
  }
  gtk_widget_show_all(d);
  gtk_dialog_run(GTK_DIALOG(d));
  gtk_widget_destroy(d);
}
namespace { void providerControls(); }
static bool connectSSH(GtkWindow *parent, providers::Id target, string host, string port) {
  if (direct::executable(true).empty()) throw runtime_error("OpenSSH not found.");
  auto &old = direct::links[target];
  bool changed = !old || old->destination != host || old->service != port;
  if (win && changed && !confirmReplacement(parent, target)) return false;
  auto link = changed ? make_shared<direct::Connection>(host, port) : old;
  auto previous = config;
  config["codex_ssh"] = {{"host",host},{"port",port}};
  try { save(); } catch (...) { config = previous; throw; }
  old = move(link);
  if (target == providers::SSH) {
    direct::choice = target;
    direct::host = host;
    direct::port = port;
  }
  if (!win) providers::current = target;
  else if (providers::current != target) {
    if (changed) discardParked(target);
    switchProvider(target);
    if (!changed && termWidget && g_object_get_data(G_OBJECT(termWidget),"exited")) openLocal();
  } else if (changed || !termWidget || g_object_get_data(G_OBJECT(termWidget),"exited")) {
    clearSessions();
    openTerminal("", "", "local");
    refresh();
  } else gtk_widget_grab_focus(termWidget);
  return true;
}

bool sshDialog(GtkWindow *parent) {
  auto d = dialog("SSH connection", 430, 280);
  gtk_window_set_transient_for(GTK_WINDOW(d), parent);
  auto b = gtk_dialog_get_content_area(GTK_DIALOG(d));
  auto mode = gtk_combo_box_text_new();
  constexpr providers::Id targets[] = {providers::Shell, providers::SSH, providers::RemoteHermes, providers::RemoteCopilot, providers::RemoteGemini};
  for (auto title : {"Login shell", "Codex", "Hermes", "GitHub Copilot", "Gemini (Antigravity)"})
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(mode), title);
  int index = 0;
  for (size_t i = 0; i < size(targets); ++i) if (targets[i] == providers::current) index = i;
  gtk_combo_box_set_active(GTK_COMBO_BOX(mode), index);
  pack(b, label("Open on server"));
  pack(b, mode);
  auto host = gtk_entry_new(), port = gtk_entry_new();
  gtk_entry_set_placeholder_text(GTK_ENTRY(host), "user@host or SSH config alias");
  gtk_entry_set_placeholder_text(GTK_ENTRY(port), "Port (optional)");
  auto saved = config.value("codex_ssh", J::object());
  auto link = direct::connection();
  gtk_entry_set_text(GTK_ENTRY(host), (link ? link->destination : str(saved,"host")).c_str());
  gtk_entry_set_text(GTK_ENTRY(port), (link ? link->service : str(saved,"port")).c_str());
  for (auto entry : {host, port}) {
    gtk_entry_set_activates_default(GTK_ENTRY(entry), true);
    pack(b, entry);
  }
  auto note = label("OpenSSH handles authentication in the terminal.");
  pack(b, note);
  gtk_dialog_add_button(GTK_DIALOG(d),"Connect",GTK_RESPONSE_OK);
  gtk_dialog_set_default_response(GTK_DIALOG(d),GTK_RESPONSE_OK);
  gtk_widget_show_all(d);
  gtk_widget_grab_focus(host);
  bool success = false;
  while (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_OK) {
    try {
      auto target = targets[gtk_combo_box_get_active(GTK_COMBO_BOX(mode))];
      if (connectSSH(GTK_WINDOW(d), target, gtk_entry_get_text(GTK_ENTRY(host)), gtk_entry_get_text(GTK_ENTRY(port)))) {
        success = true;
        break;
      }
    } catch (const exception &e) { gtk_label_set_text(GTK_LABEL(note), e.what()); }
  }
  gtk_widget_destroy(d);
  return success;
}

static void chooseLogin() {
  if (direct::shell() || direct::remoteAgent()) { sshDialog(GTK_WINDOW(win)); return; }
  if (direct::codex()) {
    auto previousAccount = account;
    auto previousHost = direct::host, previousPort = direct::port, previousDir = direct::directory;
    if (!login()) return;
    auto target = direct::choice;
    bool changed = previousAccount != account || direct::signingIn ||
        (target == providers::SSH && (previousHost != direct::host || previousPort != direct::port)) ||
        (target == providers::Native && previousDir != direct::directory);
    if (target != providers::current) {
      if (changed) discardParked(target);
      switchProvider(target);
    } else {
      clearSessions();
      gtk_entry_set_text(GTK_ENTRY(searchBox), "");
      if (target == providers::Cloud) {
        openTerminal(project(), "", "bash");
        loadSkills();
      } else if (changed || !termWidget || g_object_get_data(G_OBJECT(termWidget), "exited")) {
        openTerminal("", "", "local");
      } else gtk_widget_grab_focus(termWidget);
      refresh();
    }
    return;
  }
  if (providers::gemini()) {
    auto d = dialog("Google Gemini", 430, 180);
    auto box = gtk_dialog_get_content_area(GTK_DIALOG(d));
    pack(box, label("Antigravity CLI manages your Google account."));
    pack(box, label("Use /logout to sign out. After login choose New Gemini."));
    gtk_dialog_add_button(GTK_DIALOG(d), "Sign in with Google in browser", GTK_RESPONSE_OK);
    gtk_widget_show_all(d);
    auto result = gtk_dialog_run(GTK_DIALOG(d));
    gtk_widget_destroy(d);
    if (result == GTK_RESPONSE_OK) openLocal("", "", true);
    return;
  }
  if(providers::copilot()){
    auto d=dialog("GitHub Copilot",440,180);
    auto b=gtk_dialog_get_content_area(GTK_DIALOG(d));
    pack(b,label("Copilot CLI manages GitHub sign-in and accounts."));
    pack(b,label("Use /user to switch accounts or /logout to sign out."));
    gtk_dialog_add_button(GTK_DIALOG(d),"Insert /user",GTK_RESPONSE_OK);
    button(b, "Sign in with GitHub in browser", [d]{ gtk_dialog_response(GTK_DIALOG(d), GTK_RESPONSE_APPLY); });
    button(b, "Use device code", [d]{ gtk_dialog_response(GTK_DIALOG(d), GTK_RESPONSE_YES); });
    pack(b,label("After sign-in, choose New Copilot."));
    gtk_widget_show_all(d);
    int response=gtk_dialog_run(GTK_DIALOG(d));
    gtk_widget_destroy(d);
    if(response==GTK_RESPONSE_APPLY || response==GTK_RESPONSE_YES){
      providers::deviceCode=response==GTK_RESPONSE_YES;
      openLocal("","",true);
    }
    if(response==GTK_RESPONSE_OK && terminal)vte_terminal_feed_child(terminal,"/user",-1);
    return;
  }
  if (providers::local()) {
    auto d = dialog("Hermes sign in", 430, 180);
    auto content = gtk_dialog_get_content_area(GTK_DIALOG(d));
    auto list = gtk_combo_box_text_new();
    pack(content, label("Saved Hermes profiles"));
    pack(content, list);
    auto current = hermes::activeProfile();
    for (const auto &name : hermes::profiles())
      gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(list), name.c_str(), name.c_str());
    gtk_combo_box_set_active_id(GTK_COMBO_BOX(list), current.c_str());
    pack(content, label("Sign in opens the Hermes provider and model chooser."));
    gtk_dialog_add_buttons(GTK_DIALOG(d), "Sign in", GTK_RESPONSE_APPLY,
                           "Use profile", GTK_RESPONSE_OK, nullptr);
    gtk_widget_show_all(d);
    int response = gtk_dialog_run(GTK_DIALOG(d));
    auto id = gtk_combo_box_get_active_id(GTK_COMBO_BOX(list));
    string profile = id ? id : "";
    gtk_widget_destroy(d);
    if (!profile.empty() && (response == GTK_RESPONSE_APPLY || response == GTK_RESPONSE_OK))
      openLocal("", profile, response == GTK_RESPONSE_APPLY);
    return;
  }
}
static void accountAction() {
  if (str(config, "auth_token").empty()) {
    if (providers::local())
      switchProvider(providers::Cloud);
    return;
  }
  auto confirm = gtk_message_dialog_new(GTK_WINDOW(win), GTK_DIALOG_MODAL,
      GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE,
      "Disconnect this client and clear the saved login?");
  gtk_window_set_title(GTK_WINDOW(confirm), "Sign out");
  decorate(confirm);
  gtk_dialog_add_buttons(GTK_DIALOG(confirm), "Cancel", GTK_RESPONSE_CANCEL,
                         "Sign out", GTK_RESPONSE_ACCEPT, nullptr);
  gtk_dialog_set_default_response(GTK_DIALOG(confirm), GTK_RESPONSE_CANCEL);
  auto response = gtk_dialog_run(GTK_DIALOG(confirm));
  gtk_widget_destroy(confirm);
  if (response != GTK_RESPONSE_ACCEPT)
    return;
  auto old = config;
  config = logins::signOut(old);
  try {
    save();
  } catch (const exception &e) {
    config = old;
    status(string("Sign out failed: ") + e.what());
    return;
  }
  unread::active.clear();
  ++account;
  if (providers::local()) {
    resetFiles();
    dropCloudTerminal();
    skills = J::array();
    status("CloudCLI signed out");
    return;
  }
  if (auto target = parkedProvider(); target != providers::Cloud) {
    if (target == providers::Native || target == providers::SSH) direct::choice = target;
    switchProvider(target);
    dropCloudTerminal();
    skills = J::array();
    status("CloudCLI signed out");
    return;
  }
  // A fresh login process drops the old terminal, session list and callbacks.
  unsetenv("NEURALDECK_REATTACH");
  unsetenv("NEURALDECK_REATTACH_PROJECT");
  destroyTerminalWidget(termWidget);
  execl("/proc/self/exe", "neuraldeck", "--login", nullptr);
  gtk_main_quit();
}

namespace {
updates::State updateState;
GtkWidget *settingsButton, *updateLabel, *checkButton, *releaseLink, *installButton;

void renderUpdates() {
  gtk_button_set_label(GTK_BUTTON(settingsButton),
                       updateState.result.newer ? "Settings ↑" : "Settings");
  if (!updateLabel)
    return;
  gtk_label_set_text(GTK_LABEL(updateLabel), updateState.label().c_str());
  gtk_widget_set_sensitive(checkButton, !updateState.busy());
  gtk_widget_set_visible(installButton, updateState.result.newer);
  gtk_widget_set_sensitive(installButton, !updateState.busy());
  gtk_widget_set_visible(releaseLink, updateState.result.newer);
}

void installUpdate() {
  if (updateState.busy() || !updateState.result.newer)
    return;
  updateState.installing = true;
  renderUpdates();
  g_autoptr(GTask) task = g_task_new(nullptr, nullptr,
      [](GObject *, GAsyncResult *res, gpointer) {
        g_autoptr(GError) error = nullptr;
        unique_ptr<updates::Stage> stage(static_cast<updates::Stage *>(
            g_task_propagate_pointer(G_TASK(res), &error)));
        try {
          if (stage) stage->install();
          updateState.finish(error ? error->message : "");
        } catch (...) {
          updateState.finish("Cannot replace app. Check permissions.");
        }
        renderUpdates();
      }, nullptr);
  g_task_set_task_data(task, new updates::Result(updateState.result),
      [](gpointer p) { delete static_cast<updates::Result *>(p); });
  g_task_run_in_thread(task, [](GTask *task, gpointer, gpointer data, GCancellable *) {
    try {
      auto stage = updates::prepare(*static_cast<updates::Result *>(data));
      g_task_return_pointer(task, stage.release(),
          [](gpointer p) { delete static_cast<updates::Stage *>(p); });
    } catch (const fs::filesystem_error &) {
      g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "Check permissions and disk space.");
    } catch (const exception &e) {
      g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "%s", e.what());
    }
  });
}

void checkUpdates() {
  if (updateState.busy())
    return;
  // A dedicated session never carries CloudCLI authentication or cookies.
  g_autoptr(SoupSession) session = soup_session_new();
  soup_session_set_user_agent(
      session, (string("NeuralDeck/") + updates::version).c_str());
  soup_session_set_timeout(session, 12);
  g_autoptr(SoupMessage) msg = request("GET", updates::api, nullptr, false);
  updateState.checking = true;
  renderUpdates();
  soup_session_send_and_read_async(
      session, msg, G_PRIORITY_DEFAULT, nullptr,
      [](GObject *source, GAsyncResult *res, gpointer) {
        auto session = SOUP_SESSION(source);
        auto msg = soup_session_get_async_result_message(session, res);
        GError *error = nullptr;
        g_autoptr(GBytes) body =
            soup_session_send_and_read_finish(session, res, &error);
        try {
          updateState.result = updates::evaluate(decode(msg, body, error));
        } catch (const exception &) {
          updateState.result = {};
        }
        updateState.checking = false;
        renderUpdates();
      },
      nullptr);
}

void addDirectory(GtkWidget *content) {
  auto row = box(false, 10);
  pack(content, row);
  pack(row, label("Starting directory"));
  auto entry = gtk_entry_new();
  gtk_entry_set_text(GTK_ENTRY(entry), project().c_str());
  gtk_entry_set_placeholder_text(GTK_ENTRY(entry), "Server default");
  gtk_widget_set_tooltip_text(entry, "Absolute server path for new Codex and Bash sessions. Leave blank for the server default.");
  pack(row, entry, true);
  auto apply = gtk_button_new_with_label("Save");
  pack(row, apply);
  auto validate = [=] {
    auto path = text(entry);
    bool valid = cloudcli::validDirectory(path);
    gtk_entry_set_icon_from_icon_name(GTK_ENTRY(entry), GTK_ENTRY_ICON_SECONDARY,
                                      valid ? nullptr : "dialog-warning-symbolic");
    gtk_entry_set_icon_tooltip_text(GTK_ENTRY(entry), GTK_ENTRY_ICON_SECONDARY,
                                    "Use an absolute server path beginning with /");
    gtk_widget_set_sensitive(apply, valid && path != project());
  };
  action(entry, "changed", validate);
  auto commit = [=] {
    if (!gtk_widget_get_sensitive(apply))
      return;
    auto previous = project();
    config["project"] = text(entry);
    try {
      save();
    } catch (...) {
      config["project"] = previous;
      throw;
    }
    validate();
    loadSkills();
  };
  action(apply, "clicked", commit);
  action(entry, "activate", commit);
  validate();
}

void addUpdates(GtkWidget *content) {
  auto row = box(false, 12);
  pack(content, row);
  checkButton = button(row, "Check for updates", checkUpdates);
  auto toggle = gtk_check_button_new_with_label("Check for updates on startup");
  gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(toggle),
                               updates::enabled(config));
  action(toggle, "toggled", [toggle] {
    config[updates::preference] =
        bool(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(toggle)));
    savePreferences();
  });
  pack(row, toggle);
  auto notifications = gtk_check_button_new_with_label("Notify when background tasks finish or need input");
  gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(notifications), config.value(alerts::preference,true));
  action(notifications,"toggled",[notifications]{
    config[alerts::preference] = bool(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(notifications)));
    savePreferences();
  });
  pack(content,notifications);
  auto info = box(false, 8);
  pack(content, info);
  updateLabel = label("");
  pack(info, updateLabel, true);
  releaseLink = gtk_link_button_new_with_label(updates::page, "View release");
  gtk_widget_set_no_show_all(releaseLink, true);
  pack(info, releaseLink);
  installButton = button(info, "Update", installUpdate);
  gtk_widget_set_no_show_all(installButton, true);
  gtk_widget_set_tooltip_text(installButton, "Install the update for the next launch");
  action(content, "destroy",
         [] { updateLabel = checkButton = releaseLink = installButton = nullptr; });
  renderUpdates();
}
} // namespace

static void settings(bool picker, bool focusAccount = false) {
  auto d = dialog(picker ? "Choose theme" : "Settings", 890, 560);
  auto b = gtk_dialog_get_content_area(GTK_DIALOG(d));
  auto current = label(""), font = gtk_font_button_new(),
       reset = gtk_check_button_new_with_label("Use theme font");
  auto update = [=] {
    gtk_label_set_text(GTK_LABEL(current),
                       ("Theme   /   " + themeName).c_str());
    gtk_font_chooser_set_font(
        GTK_FONT_CHOOSER(font),
        str(config, "font", str(theme, "font", "Monospace 11")).c_str());
    gtk_widget_set_sensitive(font, config.contains("font"));
  };
  gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(reset),
                               !config.contains("font"));
  gtk_font_button_set_use_font(GTK_FONT_BUTTON(font), true);
  auto top = box();
  pack(b, top);
  pack(top, current, true);
  GtkWidget *accountButton = nullptr;
  if (!picker) {
    accountButton=button(top, direct::shell() || direct::remoteAgent()?"SSH connection":direct::codex()?"Codex connection":providers::gemini()?"Google account":providers::copilot()?"GitHub account":providers::local()?"Hermes profile":"Saved logins",
           [d] { gtk_dialog_response(GTK_DIALOG(d), GTK_RESPONSE_YES); });
    if(!providers::local())
      button(top,str(config,"auth_token").empty()?"Sign in":"Sign out",
             [d] { gtk_dialog_response(GTK_DIALOG(d),GTK_RESPONSE_APPLY); });
  }
  GtkWidget *active = nullptr;
  auto choices = box(true, 4);
  auto gallery = box(false, 14), scrollPane = scroll(choices);
  gtk_widget_set_size_request(scrollPane, 232, -1);
  pack(b, gallery, true);
  pack(gallery, scrollPane);
  auto preview = box(true, 10), caption = label(""), image = gtk_drawing_area_new();
  gtk_label_set_xalign(GTK_LABEL(caption), 0.5);
  gtk_label_set_ellipsize(GTK_LABEL(caption), PANGO_ELLIPSIZE_END);
  pack(gallery, preview, true);
  pack(preview, caption);
  pack(preview, image, true);
  // Draw at the allocation size without forcing a minimum window size.
  g_signal_connect(image, "draw", G_CALLBACK(+[](GtkWidget *w, cairo_t *cr,
                                                  gpointer) -> gboolean {
    auto pix = static_cast<GdkPixbuf *>(g_object_get_data(G_OBJECT(w), "preview"));
    if (!pix)
      return false;
    double width = gtk_widget_get_allocated_width(w);
    double height = gtk_widget_get_allocated_height(w);
    double pw = gdk_pixbuf_get_width(pix);
    double ph = gdk_pixbuf_get_height(pix);
    double scale = min(width / pw, height / ph);
    cairo_translate(cr, (width - pw * scale) / 2, (height - ph * scale) / 2);
    cairo_scale(cr, scale, scale);
    gdk_cairo_set_source_pixbuf(cr, pix, 0, 0);
    cairo_paint(cr);
    return false;
  }), nullptr);
  string shown;
  auto display = [&](const string &name) {
    if (shown == name)
      return;
    shown = name;
    gtk_label_set_text(GTK_LABEL(caption),
        (name + "    /    " + str(presets.at(name), "font")).c_str());
    auto file = homeDir / "themes" / (name + ".png");
    auto pix = gdk_pixbuf_new_from_file(file.c_str(), nullptr);
    g_object_set_data_full(G_OBJECT(image), "preview", pix, g_object_unref);
    gtk_widget_queue_draw(image);
  };
  display(themeName);
  int index = 0;
  for (auto &[name, t] : presets) {
    auto w = gtk_button_new(), line = box();
    styleClass(w, "theme-choice");
    gtk_container_add(GTK_CONTAINER(w), line);
    pack(choices, w);
    if (name == themeName)
      active = w;
    auto sample = label("");
    auto markup = "<span foreground='" + str(t, "accent") + "'>██</span>";
    gtk_label_set_markup(GTK_LABEL(sample), markup.c_str());
    gtk_widget_add_events(w, GDK_ENTER_NOTIFY_MASK);
    for (auto event : {"enter-notify-event", "focus-in-event"}) {
      auto updatePreview = new Action([&, name] { display(name); });
      g_signal_connect_data(
          w, event,
          G_CALLBACK(+[](GtkWidget *, GdkEvent *, gpointer p) -> gboolean {
            (*static_cast<Action *>(p))();
            return false;
          }),
          updatePreview,
          [](gpointer p, GClosure *) { delete static_cast<Action *>(p); },
          G_CONNECT_DEFAULT);
    }
    pack(line, sample);
    pack(line, label(name));
    action(w, "clicked", [=] {
      gtk_combo_box_set_active(GTK_COMBO_BOX(combo), index);
      update();
      if (picker)
        gtk_dialog_response(GTK_DIALOG(d), GTK_RESPONSE_CLOSE);
    });
    index++;
  }
  auto row = box();
  pack(row, reset);
  pack(row, font);
  pack(b, row);
  if (!picker) {
    if (!providers::local()) addDirectory(b);
    addUpdates(b);
  }
  action(reset, "toggled", [=] {
    if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(reset)))
      config.erase("font");
    else
      config["font"] = str(theme, "font", "Monospace 11");
    update();
    applyTheme();
    savePreferences();
  });
  action(font, "font-set", [=] {
    g_autofree auto f = gtk_font_chooser_get_font(GTK_FONT_CHOOSER(font));
    if (f) {
      config["font"] = f;
      applyTheme();
      savePreferences();
    }
  });
  update();
  gtk_widget_show_all(d);
  if (picker)
    gtk_widget_hide(row);
  if (focusAccount && accountButton)
    gtk_widget_grab_focus(accountButton);
  else if (active)
    gtk_widget_grab_focus(active);
  auto response = gtk_dialog_run(GTK_DIALOG(d));
  gtk_widget_destroy(d);
  if (response == GTK_RESPONSE_YES)
    chooseLogin();
  else if (response == GTK_RESPONSE_APPLY)
    accountAction();
  else if (termWidget)
    gtk_widget_grab_focus(termWidget);
}
static GtkWidget *collapsed;
static void showSessions(bool visible) {
  if (direct::shell()) return;
  gtk_widget_set_visible(sidebar, visible);
  gtk_widget_set_visible(collapsed, !visible);
  if (termWidget)
    gtk_widget_grab_focus(termWidget);
  if (config.value("show_sessions", true) != visible) {
    config["show_sessions"] = visible;
    if (visible) pollSessions();
    try {
      savePreferences();
    } catch (const exception &e) {
      status(e.what());
    }
  }
}
static void draft() {
  if (!terminal)
    return;
  auto d = gtk_dialog_new_with_buttons(
      "Local draft", GTK_WINDOW(win), GTK_DIALOG_MODAL, "Cancel",
      GTK_RESPONSE_CANCEL, "Paste into terminal", GTK_RESPONSE_OK, nullptr);
  gtk_container_set_border_width(GTK_CONTAINER(d), 14);
  decorate(d);
  auto b = gtk_dialog_get_content_area(GTK_DIALOG(d));
  gtk_box_set_spacing(GTK_BOX(b), 10);
  pack(b, label("Type locally. Press Enter to paste, then Enter in the shell "
                "to submit."));
  auto entry = gtk_entry_new();
  gtk_entry_set_width_chars(GTK_ENTRY(entry), 68);
  gtk_entry_set_activates_default(GTK_ENTRY(entry), true);
  g_object_set(entry, "truncate-multiline", TRUE, nullptr);
  pack(b, entry);
  gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_OK);
  gtk_widget_show_all(d);
  gtk_widget_grab_focus(entry);
  if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_OK) {
    auto value = text(entry);
    if (value.find_first_of("\r\n") == string::npos)
      vte_terminal_paste_text(terminal, value.c_str());
  }
  gtk_widget_destroy(d);
  gtk_widget_grab_focus(termWidget);
}
static gboolean shortcut(GtkWidget *, GdkEventKey *e, gpointer) {
  if (filesKey(e)) return true;
  switch (e->keyval) {
  case GDK_KEY_F1:
    help();
    break;
  case GDK_KEY_F2:
    if (direct::shell()) return false;
    showSessions(true);
    gtk_widget_grab_focus(searchBox);
    break;
  case GDK_KEY_F3:
    if (termWidget)
      gtk_widget_grab_focus(termWidget);
    break;
  case GDK_KEY_F4:
    settings(true);
    break;
  case GDK_KEY_F5:
    refresh();
    break;
  case GDK_KEY_F8:
    switchProvider();
    break;
  case GDK_KEY_F7:
    draft();
    break;
  case GDK_KEY_F6:
    settings(false, true);
    break;
  default:
    return false;
  }
  return true;
}
namespace {
GtkWidget *newButton, *bashButton, *sshButton, *commandsButton, *codexTab, *hermesTab,*copilotTab,*geminiTab;
void providerControls() {
  gtk_button_set_label(GTK_BUTTON(newButton), (string("New ")+providers::name()).c_str());
  css(codexTab,direct::codex()?"new":"codex-tab");
  gtk_button_set_label(GTK_BUTTON(codexTab), direct::choice == providers::SSH ? "Codex · SSH" :
                       direct::choice == providers::Native ? "Codex · Local" : "Codex");
  css(hermesTab,providers::current==providers::Hermes?"new":"hermes-tab");
  css(geminiTab, providers::current == providers::Gemini ? "new" : "gemini-tab");
  gtk_widget_set_visible(geminiTab, !gemini::executable().empty());
  css(copilotTab,providers::current==providers::Copilot?"new":"copilot-tab");
  bool shell = direct::shell();
  css(sshButton, shell || direct::remoteAgent() ? "new" : "ssh-tab");
  gtk_widget_set_visible(sshButton, !direct::executable(true).empty());
  gtk_button_set_label(GTK_BUTTON(bashButton), direct::ssh() ? "Shell" : "Bash");
  gtk_widget_set_visible(bashButton,!providers::local() || (direct::ssh() && !shell));
  gtk_widget_set_visible(commandsButton, !shell);
  bool visible = config.value("show_sessions", true);
  gtk_widget_set_visible(sidebar, !shell && visible);
  gtk_widget_set_visible(collapsed, !shell && !visible);
  gtk_widget_set_visible(hermesTab, !hermes::executable().empty());
  gtk_widget_set_visible(copilotTab,!hermes::executable(true).empty());
  gtk_entry_set_placeholder_text(GTK_ENTRY(searchBox),
    (string("Search ")+providers::name()+" sessions").c_str());
}
}
void switchProvider(){
 vector<providers::Id> tabs{direct::choice};
 if (!hermes::executable().empty()) tabs.push_back(providers::Hermes);
 if (!gemini::executable().empty()) tabs.push_back(providers::Gemini);
 if (!hermes::executable(true).empty()) tabs.push_back(providers::Copilot);
 for (auto remote : {providers::Shell, providers::RemoteHermes, providers::RemoteCopilot, providers::RemoteGemini})
   if (direct::links[remote]) tabs.push_back(remote);
 auto it = find(tabs.begin(), tabs.end(), providers::current);
 auto target = it == tabs.end() || ++it == tabs.end() ? tabs.front() : *it;
 if (target != providers::current) switchProvider(target);
}
void switchProvider(providers::Id target){
 if(target==providers::current){chooseLogin();return;}
 if(target==providers::Cloud && str(config,"auth_token").empty()){
   if(!login()) return;
   target=direct::choice;
   if (target == providers::Cloud || direct::signingIn) discardParked(target);
 }
 clearSessions();
 toggleTerminal(target);
 providerControls();
 gtk_entry_set_text(GTK_ENTRY(searchBox),"");
 refresh();
 if(!providers::local())loadSkills();
}

int desktop() {
  win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
  gtk_window_set_title(GTK_WINDOW(win), "NeuralDeck");
  WindowSize size{1350, 820};
  auto display = gtk_widget_get_display(win);
  auto monitor = gdk_display_get_primary_monitor(display);
  if (!monitor)
    monitor = gdk_display_get_monitor(display, 0);
  GdkRectangle work{};
  if (monitor)
    gdk_monitor_get_workarea(monitor, &work);
  size.restore(config, work.width, work.height);
  gtk_window_set_default_size(GTK_WINDOW(win), size.width, size.height);
  if (size.maximized)
    gtk_window_maximize(GTK_WINDOW(win));
  g_signal_connect(win, "size-allocate",
      G_CALLBACK(+[](GtkWidget *w, GtkAllocation *, gpointer data) {
        if (!gtk_widget_get_mapped(w))
          return;
        auto &size = *static_cast<WindowSize *>(data);
        auto state = gdk_window_get_state(gtk_widget_get_window(w));
        if (state & (GDK_WINDOW_STATE_ICONIFIED | GDK_WINDOW_STATE_FULLSCREEN))
          return;
        size.maximized = state & GDK_WINDOW_STATE_MAXIMIZED;
        if (!size.maximized && !(state & GDK_WINDOW_STATE_TILED))
          gtk_window_get_size(GTK_WINDOW(w), &size.width, &size.height);
      }), &size);
  action(win, "destroy", [] { gtk_main_quit(); });
  g_signal_connect(win, "key-press-event", G_CALLBACK(shortcut), nullptr);
  auto root = box(true, 0);
  gtk_container_add(GTK_CONTAINER(win), root);
  toolbar = box();
  css(toolbar, "bar");
  auto keys = button(toolbar, "?", showShortcuts);
  css(keys, "shortcut-help");
  gtk_widget_set_valign(keys, GTK_ALIGN_CENTER);
  gtk_widget_set_tooltip_text(keys, "Keyboard shortcuts");
  atk_object_set_name(gtk_widget_get_accessible(keys), "Keyboard shortcuts");
  brand = label("NEURALDECK");
  styleClass(brand, "app-title");
  pack(toolbar, brand);
  motif = gtk_drawing_area_new();
  pack(toolbar, motif, true);
  auto tabs = box(false, 0);
  styleClass(tabs, "linked");
  pack(toolbar, tabs);
  codexTab = button(tabs,"Codex",[]{switchProvider(direct::choice);});
  hermesTab = button(tabs,"Hermes",[]{switchProvider(providers::Hermes);});
  geminiTab = button(tabs,"Gemini",[]{switchProvider(providers::Gemini);});
  gtk_widget_set_tooltip_text(geminiTab,"Google Antigravity CLI · click again to sign in");
  copilotTab = button(tabs,"Copilot",[]{switchProvider(providers::Copilot);});
  gtk_widget_set_tooltip_text(codexTab, "Click the active tab to choose Local, SSH or CloudCLI");
  gtk_widget_set_tooltip_text(hermesTab,"Local Hermes · click again to sign in or switch profiles");
  gtk_widget_set_tooltip_text(copilotTab,"Local GitHub Copilot · click again to sign in");
  newButton = button(toolbar, "New Codex", [] {
    if (providers::local())
      openLocal();
    else
      openTerminal(project());
  });

  sshButton = button(toolbar, "SSH", [] { sshDialog(GTK_WINDOW(win)); });
  gtk_widget_set_tooltip_text(sshButton, "Open a remote shell, Codex, Hermes, Copilot or Gemini");
  bashButton = button(toolbar, "Bash", [] {
    if (!direct::ssh()) { openTerminal(project(), "", "bash"); return; }
    auto link = direct::connection();
    if (!link) { sshDialog(GTK_WINDOW(win)); return; }
    try { connectSSH(GTK_WINDOW(win), providers::Shell, link->destination, link->service); }
    catch (const exception &e) { status(e.what()); }
  });

  commandsButton = button(toolbar, "Commands & Skills", help);
  settingsButton = button(toolbar, "Settings", [] { settings(false); });
  gtk_widget_set_size_request(motif, 68, -1);
  decorate(win, toolbar);
  combo = gtk_combo_box_text_new();
  g_object_ref_sink(combo);
  auto panes = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
  gtk_paned_set_wide_handle(GTK_PANED(panes), true);
  auto body = box(false, 0);
  pack(root, body, true);
  collapsed = button(body, "▶", [] { showSessions(true); });
  css(collapsed, "reveal-sessions");
  gtk_widget_set_valign(collapsed, GTK_ALIGN_CENTER);
  gtk_widget_set_tooltip_text(collapsed, "Show sessions (F2)");
  atk_object_set_name(gtk_widget_get_accessible(collapsed), "Show sessions");
  pack(body, panes, true);
  sidebar = box(true, 8);
  css(sidebar, "sidebar");
  gtk_container_set_border_width(GTK_CONTAINER(sidebar), 10);
  gtk_paned_pack1(GTK_PANED(panes), sidebar, false, false);
  gtk_paned_set_position(GTK_PANED(panes), 320);
  auto heading = box();
  pack(sidebar, heading);
  pack(heading, label("Sessions"), true);
  button(heading, "Refresh", refresh);
  gtk_widget_set_tooltip_text(
      button(heading, "Hide", [] { showSessions(false); }), "Hide sessions");
  searchBox = gtk_search_entry_new();
  pack(sidebar, searchBox);
  listing = gtk_list_box_new();
  bindSessions();
  auto sw = scroll(listing);
  css(sw, "sessions-scroll");
  pack(sidebar, sw, true);
  auto deck = box(true, 0);
  css(deck, "deck");
  gtk_paned_pack2(GTK_PANED(panes), deck, true, false);
  frameBox = box(true, 0);
  css(frameBox, "terminal-frame");
  auto viewport = box(false, 0);
  pack(viewport, frameBox, true);
  auto rail = box(true, 0);
  css(rail, "terminal-rail");
  pack(viewport, rail);
  auto arrow = [rail](int step) {
    auto w = button(rail, step < 0 ? "▲" : "▼", [step] {
      scrollStep(step);
    });
    gtk_widget_set_focus_on_click(w, FALSE);
    gtk_widget_set_can_focus(w, FALSE);
    auto title = step < 0 ? "Scroll up" : "Scroll down";
    atk_object_set_name(gtk_widget_get_accessible(w), title);
    gtk_widget_set_tooltip_text(w, title);
  };
  arrow(-1);
  termScroll = gtk_scrollbar_new(GTK_ORIENTATION_VERTICAL, nullptr);
  css(termScroll, "terminal-scroll");
  initPaging();
  atk_object_set_name(gtk_widget_get_accessible(termScroll), "Terminal history");
  gtk_widget_set_has_tooltip(termScroll, TRUE);
  g_signal_connect(termScroll, "query-tooltip",
      G_CALLBACK(+[](GtkWidget *w, gint, gint, gboolean, GtkTooltip *tip, gpointer) {
        auto a = gtk_range_get_adjustment(GTK_RANGE(w));
        bool empty = gtk_adjustment_get_upper(a) - gtk_adjustment_get_lower(a)
                     <= gtk_adjustment_get_page_size(a);
        gtk_tooltip_set_text(tip, paging() ? "Drag to page through the conversation" : empty ? "No terminal scrollback available"
                                        : "Drag to scroll terminal history");
        return TRUE;
      }), nullptr);
  pack(rail, termScroll, true);
  arrow(1);
  statusLabel = label("");
  auto footer = box(false, 10);
  css(footer, "status");
  filePanel(deck,viewport,footer);
  activityLabel = label("");
  gtk_label_set_width_chars(GTK_LABEL(activityLabel), 13);
  pack(footer, activityLabel);
  pack(footer, statusLabel, true);
  gtk_label_set_ellipsize(GTK_LABEL(statusLabel), PANGO_ELLIPSIZE_END);
  pack(deck, footer);
  loadThemes();
  gtk_widget_show_all(win);
  showSessions(config.value("show_sessions", true));
  providerControls();
  refresh();
  if (!providers::local())
    loadSkills();
  g_idle_add(
      [](gpointer) -> gboolean {
        if (providers::local()) {
          openLocal();
          return false;
        }
        auto sid = getenv("NEURALDECK_REATTACH");
        auto path = getenv("NEURALDECK_REATTACH_PROJECT");
        openTerminal(sid && path ? path : project(), sid ? sid : "",
                     sid ? "reattach" : "bash");
        return false;
      },
      nullptr);
  if (updates::enabled(config))
    checkUpdates();
  auto sessionTimer = g_timeout_add_seconds(sessionRefresh::interval, [](gpointer) -> gboolean {
    pollSessions();
    return G_SOURCE_CONTINUE;
  }, nullptr);
  gtk_main();
  g_source_remove(sessionTimer);
  sessionRefresh::pending.reset();
  viewSession({});
  size.store(config);
  savePreferences();
  flushPreferences();
  return 0;
}
