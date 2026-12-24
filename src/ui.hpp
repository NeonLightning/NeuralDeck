#pragma once
#include "hermes.hpp"
#include "client.hpp"
inline GtkWidget *listing, *searchBox, *toolbar, *combo, *sidebar, *motif,
    *frameBox, *termScroll, *termWidget, *brand;
inline VteTerminal *terminal;
inline string themeName;
inline J theme;
inline map<string, J> presets;
inline string project() { return str(config, "project"); }
inline string lower(string s) {
  g_autofree auto p = g_utf8_casefold(s.c_str(), -1);
  return p;
}
inline GtkWidget *scroll(GtkWidget *child) {
  auto sw = gtk_scrolled_window_new(nullptr, nullptr);
  gtk_scrolled_window_set_overlay_scrolling(GTK_SCROLLED_WINDOW(sw), false);
  gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), GTK_POLICY_NEVER,
                                 GTK_POLICY_AUTOMATIC);
  gtk_container_add(GTK_CONTAINER(sw), child);
  auto bar = gtk_scrolled_window_get_vscrollbar(GTK_SCROLLED_WINDOW(sw));
  g_signal_connect_swapped(
      gtk_range_get_adjustment(GTK_RANGE(bar)), "value-changed",
      G_CALLBACK(+[](GtkWidget *b) {
        auto timer = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(b), "hide"));
        if (timer)
          g_source_remove(timer);
        styleClass(b, "moving");
        auto t = g_timeout_add_full(
            0, 800,
            +[](gpointer p) -> gboolean {
              auto w = GTK_WIDGET(p);
              gtk_style_context_remove_class(gtk_widget_get_style_context(w),
                                             "moving");
              g_object_set_data(G_OBJECT(w), "hide", nullptr);
              auto top = gtk_widget_get_toplevel(w);
              if (top)
                gtk_widget_queue_draw(top);
              return false;
            },
            g_object_ref(b), g_object_unref);
        g_object_set_data(G_OBJECT(b), "hide", GUINT_TO_POINTER(t));
      }),
      bar);
  return sw;
}
inline void menuEntry(GtkWidget *m, string title, Action cb) {
  auto e = gtk_menu_item_new_with_label(title.c_str());
  action(e, "activate", move(cb));
  gtk_menu_shell_append(GTK_MENU_SHELL(m), e);
}
inline void divider(GtkWidget *m) {
  gtk_menu_shell_append(GTK_MENU_SHELL(m), gtk_separator_menu_item_new());
}
inline void popup(GtkWidget *m, GdkEvent *ev, GtkWidget *anchor) {
  gtk_menu_attach_to_widget(GTK_MENU(m), anchor, nullptr);
  action(m, "selection-done", [m] { gtk_widget_destroy(m); });
  gtk_widget_show_all(m);
  if (ev)
    gtk_menu_popup_at_pointer(GTK_MENU(m), ev);
  else
    gtk_menu_popup_at_widget(GTK_MENU(m), anchor, GDK_GRAVITY_SOUTH_WEST,
                             GDK_GRAVITY_NORTH_WEST, nullptr);
}
void refresh();
void redrawCloudSession();
void pollSessions();
void clearSessions();
void viewSession(const string &id);
void showRows();
void highlightSession();
inline GtkWidget *sshPasswordOption(GtkWidget *box, bool enabled) {
  auto toggle = gtk_check_button_new_with_label("Use SSH password instead of keys");
  gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(toggle), enabled);
  gtk_widget_set_tooltip_text(toggle, "Clear the password field to prompt on each connection.");
  pack(box, toggle);
  return toggle;
}
bool sshDialog(GtkWindow *parent);
void switchProvider();
bool hasLiveTerminal(providers::Id target);
bool hasConnectionTerminal(providers::Id target);
providers::Id previousTerminal();
inline bool disconnectedTerminal() {
  return termWidget && g_object_get_data(G_OBJECT(termWidget), "offline");
}
void updateDisconnectButton();
bool hasConversations(providers::Id target);
bool backgroundConversation(const string &id);
void closeConversation(const string &id);
void discardParked(providers::Id target);
void toggleTerminal(providers::Id target);
void switchProvider(providers::Id target);
bool focusCloudSession(const string &id);
void openLocal(string sid = "", string profile = "", bool setup = false);
providers::Id parkedProvider();
bool confirmReplacement(GtkWindow *parent, providers::Id target);
void dropCloudTerminal();
void initPaging();
bool paging();
void scrollStep(int step);
void openTerminal(string path, string sid = "", string mode = "codex");
void applyTheme();
void bindTerminal();
void help();
void loadThemes();
void loadSkills();
void sessionMenu(GtkListBoxRow *row, GdkEvent *event);

inline GtkWidget *activityLabel = nullptr;
void resetFiles();
bool filesKey(GdkEventKey *e);
void filePanel(GtkWidget *deck, GtkWidget *viewport, GtkWidget *footer);

using CloudKey = pair<string, string>;
inline CloudKey cloudKey(const J &row) { return {str(row,"url"), str(row,"username")}; }
vector<CloudKey> openAccounts();
bool closeBackground(const CloudKey &key);
void changeCloudView(const CloudKey &old, bool keep);
void scheduleTabs();
