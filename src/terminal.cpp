#include "gemini_session.hpp"
#include "active_session.hpp"
#include "linux_paste.hpp"
#include "terminal_widget.hpp"
#include "transcript_scroll.hpp"
#include "ui.hpp"
#include <sys/socket.h>
namespace {
string urlAt(GdkEventButton *ev) {
  auto e = (GdkEvent *)ev;
  g_autofree auto link = vte_terminal_hyperlink_check_event(terminal, e);
  g_autofree auto match = vte_terminal_match_check_event(terminal, e, nullptr);
  string url = link ? link : match ? match : "";
  if (!link) {
    while (!url.empty() && string(".,!?:;").find(url.back()) != string::npos)
      url.pop_back();
    while (url.ends_with(')') && count(url.begin(), url.end(), ')') >
                                     count(url.begin(), url.end(), '('))
      url.pop_back();
  }
  auto l = lower(url);
  return l.starts_with("https://") || l.starts_with("http://") ? url : "";
}
void browse(string url) {
  GError *err = nullptr;
  gtk_show_uri_on_window(GTK_WINDOW(win), url.c_str(), GDK_CURRENT_TIME, &err);
  if (err) {
    status(err->message);
    g_error_free(err);
  }
}
string liveSelection(VteTerminal *term) {
  if (!vte_terminal_get_has_selection(term))
    return {};
  g_autofree auto value = vte_terminal_get_text_selected(term, VTE_FORMAT_TEXT);
  return value ? value : "";
}
void copySelection(const string &value) {
  if (value.empty()) {
    status("Select text first · hold Shift while dragging if the app captures the mouse");
    return;
  }
  copyText(value);
  status("Copied to clipboard");
}
// Codex draws its own highlight for mouse reports. Defer a plain left press
// until we know whether to forward a click or start a native VTE selection.
struct CodexPointer {
  // Keep Codex repaints from erasing VTE's selection. Only the local
  // bridge buffers output; the remote session continues running.
  int control = -1;
  // SSH has no output bridge. Retain the drag result across TUI redraws
  // until the next click, keystroke, scroll or focus change.
  string selected;
  void hold(bool enable) {
    if (control >= 0)
      send(control, enable ? "1" : "0", 1, MSG_NOSIGNAL | MSG_DONTWAIT);
  }
  GdkEvent *down = nullptr;
  bool replaying = false, selecting = false;
  ~CodexPointer() { clear(); if (control >= 0) close(control); }
  void clear() {
    if (down) gdk_event_free(down);
    down = nullptr;
    selecting = false;
  }
  void replay(GtkWidget *w, bool drag) {
    auto event = down;
    down = nullptr;
    selecting = drag;
    vte_terminal_unselect_all(VTE_TERMINAL(w));
    if (drag) {
      event->button.state |= GDK_SHIFT_MASK;
    }
    replaying = true;
    gtk_widget_event(w, event);
    replaying = false;
    gdk_event_free(event);
  }
};
gboolean codexPointer(GtkWidget *w, GdkEvent *event, gpointer data) {
  auto &p = *static_cast<CodexPointer *>(data);
  if (p.replaying) return FALSE;
  if (event->type == GDK_BUTTON_PRESS && event->button.button == 1) {
    p.clear();
    p.selected.clear();
    p.hold(true);
    if (!(event->button.state & gtk_accelerator_get_default_mod_mask())) {
      p.down = gdk_event_copy(event);
      return TRUE;
    }
  } else if (event->type == GDK_MOTION_NOTIFY && (event->motion.state & GDK_BUTTON1_MASK)) {
    if (p.down) {
      if (!gtk_drag_check_threshold(w, p.down->button.x, p.down->button.y,
                                    event->motion.x, event->motion.y)) return TRUE;
      p.replay(w, true);
    }
    if (p.selecting) event->motion.state |= GDK_SHIFT_MASK;
  } else if (event->type == GDK_BUTTON_RELEASE && event->button.button == 1) {
    if (p.down) p.replay(w, false);
    if (p.selecting) event->button.state |= GDK_SHIFT_MASK;
    p.clear();
  } else if (event->type == GDK_2BUTTON_PRESS || event->type == GDK_3BUTTON_PRESS) {
    if (p.down) p.replay(w, true);
    if (p.selecting) event->button.state |= GDK_SHIFT_MASK;
  } else if (event->type == GDK_GRAB_BROKEN) {
    p.clear();
    p.hold(false);
  } else if (event->type == GDK_SCROLL ||
             (event->type == GDK_FOCUS_CHANGE && !event->focus_change.in)) {
    p.selected.clear();
    p.hold(false);
  }
  return FALSE;
}
void bindPointer(GtkWidget *widget, int control) {
  auto pointer = new CodexPointer;
  pointer->control = control;
  g_object_set_data_full(G_OBJECT(widget), "codex-pointer", pointer,
      [](gpointer data) { delete static_cast<CodexPointer *>(data); });
  g_signal_connect(widget, "event", G_CALLBACK(codexPointer), pointer);
  g_signal_connect(widget, "event-after",
      G_CALLBACK(+[](GtkWidget *w, GdkEvent *event, gpointer data) {
        auto &p = *static_cast<CodexPointer *>(data);
        if (p.control < 0) {
          if (event->type == GDK_BUTTON_RELEASE && event->button.button == 1)
            p.selected = liveSelection(VTE_TERMINAL(w));
          else if (event->type == GDK_KEY_PRESS && !event->key.is_modifier)
            p.selected.clear();
        }
        if ((event->type == GDK_KEY_PRESS && !event->key.is_modifier) ||
            (event->type == GDK_BUTTON_RELEASE && event->button.button == 1 &&
             !vte_terminal_get_has_selection(VTE_TERMINAL(w))))
          static_cast<CodexPointer *>(data)->hold(false);
      }), pointer);
}
string selection(VteTerminal *term) {
  auto text = liveSelection(term);
  auto p = static_cast<CodexPointer *>(g_object_get_data(G_OBJECT(term), "codex-pointer"));
  if (text.empty() && p) text.swap(p->selected);
  return text;
}
string pressed;
int x, y;
gboolean press(GtkWidget *w, GdkEventButton *e, gpointer) {
  pressed.clear();
  if (e->button == 1) {
    pressed = urlAt(e);
    x = e->x;
    y = e->y;
    return false;
  }
  if (e->button != 3)
    return false;
  auto uri = urlAt(e);
  auto m = gtk_menu_new();
  if (!uri.empty()) {
    menuEntry(m, "Open Link", [uri] { browse(uri); });
    menuEntry(m, "Copy Link", [uri] { copyText(uri); });
  }
  // Preserve the selected text before the popup takes focus or the TUI redraws.
  menuEntry(m, "Copy", [value = selection(VTE_TERMINAL(w))] {
    copySelection(value);
    if (terminal)
      if (auto p = static_cast<CodexPointer *>(g_object_get_data(G_OBJECT(terminal), "codex-pointer")))
        p->hold(false);
  });
  menuEntry(m, "Paste", [] { clipboard::paste(); });
  popup(m, (GdkEvent *)e, w);
  return true;
}
gboolean release(GtkWidget *w, GdkEventButton *e, gpointer) {
  if (e->button == 1 && !pressed.empty() &&
      !gtk_drag_check_threshold(w, x, y, e->x, e->y) && urlAt(e) == pressed)
    browse(pressed);
  pressed.clear();
  return false;
}
gboolean keys(GtkWidget *w, GdkEventKey *e, gpointer) {
  auto key = gdk_keyval_to_lower(e->keyval);
  auto mod = e->state & gtk_accelerator_get_default_mod_mask();
  if ((key == GDK_KEY_v && (mod == GDK_CONTROL_MASK ||
                            mod == (GDK_CONTROL_MASK | GDK_SHIFT_MASK))) ||
      (key == GDK_KEY_Insert && mod == GDK_SHIFT_MASK)) {
    clipboard::paste();
    return true;
  }
  bool plainCopy = key == GDK_KEY_c && mod == GDK_CONTROL_MASK;
  if (plainCopy || (key == GDK_KEY_c && mod == (GDK_CONTROL_MASK | GDK_SHIFT_MASK)) ||
      (key == GDK_KEY_Insert && mod == GDK_CONTROL_MASK)) {
    auto value = selection(VTE_TERMINAL(w));
    if (plainCopy && value.empty())
      return false; // Ctrl+C without a selection interrupts the foreground command.
    copySelection(value);
    return true;
  }
  return false;
}
guint pendingActivity = 0;
bool connected = false;
void setActivity(string value) {
  if (value != gtk_label_get_text(GTK_LABEL(activityLabel)))
    gtk_label_set_text(GTK_LABEL(activityLabel), value.c_str());
}
gboolean activity(gpointer) {
  pendingActivity = 0;
  if (!terminal || !connected)
    return G_SOURCE_REMOVE;
  glong row = 0, col = 0;
  vte_terminal_get_cursor_position(terminal, &col, &row);
  g_autofree auto content = vte_terminal_get_text_range_format(
      terminal, VTE_FORMAT_TEXT, max(0L, row - 11), 0, row,
      vte_terminal_get_column_count(terminal), nullptr);
  if (!content)
    return G_SOURCE_REMOVE;
  string s = lower(content);
  size_t end = s.size();
  for (int n = 0; n < 12 && end; n++) {
    auto start = s.rfind('\n', end - 1);
    auto line = s.substr(start + 1, end - start - 1);
    end = start == string::npos ? 0 : start;
    if (line.find("thinking") != string::npos ||
        line.find("reasoning") != string::npos ||
        line.find("pondering") != string::npos) {
      setActivity("THINKING");
      break;
    }
    if (line.starts_with("• ") || line.starts_with("● ")) {
      setActivity(line.find("ran ") != string::npos ||
                          line.find("running ") != string::npos ||
                          line.find("command ") != string::npos
                      ? "COMMAND"
                      : "TALKING");
      break;
    }
    if (line.starts_with("› ")) {
      setActivity("READY");
      break;
    }
  }
  return G_SOURCE_REMOVE;
}
} // namespace
namespace {
GtkWidget *parked[providers::Count]{};
vector<providers::Id> recentTabs;
string cloudSession;
bool cloudConnected = false;
string cloudState;
bool exited(GtkWidget *w) {
  return g_object_get_data(G_OBJECT(w), "exited") != nullptr;
}
void resetActivity() {
  if (pendingActivity) {
    g_source_remove(pendingActivity);
    pendingActivity = 0;
  }
  viewSession({});
  connected = false;
}
} // namespace

namespace {
GtkAdjustment *pages;
transcript::Position positions[providers::Count];
auto &position() { return positions[providers::current]; }
bool dragging = false;
guint sampleTimer = 0;

void syncPosition() {
  if (!paging() || dragging)
    return;
  auto &pos = position();
  gtk_adjustment_configure(pages, pos.value(), 0, pos.span + 1, 1, 1, 1);
}

// VTE's formatted range API exposes color without reading the clipboard.
// Only sample the rightmost column of the active Copilot viewport.
int railColor(const char *html) {
  string_view cell(html ? html : "");
  if (cell.find("┃") == cell.npos && cell.find("│") == cell.npos)
    return -1;
  auto readColor = [&](string_view prefix, unsigned fallback) {
    auto start = cell.find(prefix);
    return start == cell.npos ? fallback :
        unsigned(strtoul(html + start + prefix.size(), nullptr, 16));
  };
  return transcript::contrast(readColor("color=\"#", 0xffffff),
                              readColor("background-color:#", 0));
}

void scheduleSample() {
  if (sampleTimer || !paging())
    return;
  sampleTimer = g_timeout_add(65, [](gpointer) -> gboolean {
    sampleTimer = 0;
    if (!terminal || !paging())
      return G_SOURCE_REMOVE;
    int rows = vte_terminal_get_row_count(terminal);
    auto &pos = position();
    if (providers::copilot()) {
      int cols = vte_terminal_get_column_count(terminal);
      vector<int> colors;
      // VTE uses absolute buffer rows even on the alternate screen.
      // The cursor may be anywhere in the viewport after a repaint.
      glong cursorRow = 0;
      vte_terminal_get_cursor_position(terminal, nullptr, &cursorRow);
      for (glong y = max(0L, cursorRow - rows + 1); y < cursorRow + rows && cols > 0; ++y) {
        g_autofree auto html = vte_terminal_get_text_range_format(
            terminal, VTE_FORMAT_HTML, y, cols - 1, y, cols, nullptr);
        colors.push_back(railColor(html));
      }
      pos.rail(colors);
    } else if (providers::freebuff()) {
      int lastColumn = vte_terminal_get_column_count(terminal) - 1;
      auto adjustment = gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(terminal));
      glong top = std::lround(gtk_adjustment_get_value(adjustment));
      bool found = false;
      for (int col = lastColumn; !found && col >= max(0, lastColumn - 3); --col) {
        vector<char32_t> cells;
        for (glong row = top; row < top + rows; ++row) {
          g_autofree auto html = vte_terminal_get_text_range_format(
              terminal, VTE_FORMAT_HTML, row, col, row, col + 1, nullptr);
          string_view cell(html ? html : "");
          char32_t block = cell.find("█") != cell.npos ? U'█' :
                           cell.find("▀") != cell.npos ? U'▀' :
                           cell.find("▄") != cell.npos ? U'▄' : U' ';
          cells.push_back(cell.find("background-color:#252527") != cell.npos ? block : 0);
        }
        found = pos.blockRail(cells);
      }
      if (!found) {
        pos.measured = false;
        g_autofree auto text = vte_terminal_get_text_format(terminal, VTE_FORMAT_TEXT);
        if (text) pos.observe(text, rows);
      }
    } else {
      g_autofree auto text = vte_terminal_get_text_format(terminal, VTE_FORMAT_TEXT);
      if (text)
        pos.observe(text, rows);
    }
    syncPosition();
    return G_SOURCE_REMOVE;
  }, nullptr);
}
void bindScroll() {
  auto native = gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(terminal));
  bool relative = g_object_get_data(G_OBJECT(termWidget), "page-keys") &&
      gtk_adjustment_get_upper(native) - gtk_adjustment_get_lower(native)
          <= gtk_adjustment_get_page_size(native);
  auto target = relative ? pages : native;
  if (gtk_range_get_adjustment(GTK_RANGE(termScroll)) != target) {
    dragging = false;
    gtk_range_set_adjustment(GTK_RANGE(termScroll), target);
  }
  syncPosition();
  scheduleSample();
}
void pageBy(int delta) {
  if (!delta || !terminal || exited(termWidget))
    return;
  delta = clamp(delta, -16, 16);
  position().request(delta);
  syncPosition();
  auto keys = providers::pageKeys(delta);
  vte_terminal_feed_child(terminal, keys.data(), keys.size());
}
} // namespace

bool paging() {
  return gtk_range_get_adjustment(GTK_RANGE(termScroll)) == pages;
}
void scrollStep(int step) {
  if (paging())
    return pageBy(step);
  auto adj = gtk_range_get_adjustment(GTK_RANGE(termScroll));
  gtk_adjustment_set_value(adj, gtk_adjustment_get_value(adj) + step);
}
// Reattached full-screen sessions may omit the mouse tracking escape
// sequence. VTE would then turn wheel motion into prompt history arrows.
static gboolean pageWheel(GtkWidget *widget, GdkEventScroll *event, gpointer) {
  if ((widget != termScroll && widget != termWidget) || !paging())
    return FALSE;
  if (widget == termWidget && (event->state & gtk_accelerator_get_default_mod_mask()))
    return FALSE;
  if (event->direction == GDK_SCROLL_SMOOTH) {
    static double distance = 0;
    if (event->is_stop) {
      distance = 0;
      return TRUE;
    }
    distance += event->delta_y;
    if (abs(distance) < 1) return TRUE;
    pageBy(distance < 0 ? -1 : 1);
    distance = 0;
  } else if (event->direction == GDK_SCROLL_UP || event->direction == GDK_SCROLL_DOWN)
    pageBy(event->direction == GDK_SCROLL_UP ? -1 : 1);
  else return FALSE;
  return TRUE;
}
void initPaging() {
  pages = gtk_adjustment_new(8, 0, 9, 1, 1, 1);
  g_object_set_data_full(G_OBJECT(termScroll), "pages",
                         g_object_ref_sink(pages), g_object_unref);
  g_signal_connect(termScroll, "change-value",
      G_CALLBACK(+[](GtkRange *, GtkScrollType, double value, gpointer) -> gboolean {
        if (!paging())
          return FALSE;
        double old = gtk_adjustment_get_value(pages);
        double target = clamp(value, 0., gtk_adjustment_get_upper(pages) - 1.);
        int steps = int(round(target - old));
        if (!steps && target != old &&
            (target == 0 || target == gtk_adjustment_get_upper(pages) - 1))
          steps = target < old ? -1 : 1;
        if (steps) {
          dragging = true;
          pageBy(steps);
          gtk_adjustment_set_value(pages, old + steps);
        }
        return TRUE;
      }), nullptr);
  g_signal_connect(termScroll, "event-after",
      G_CALLBACK(+[](GtkWidget *, GdkEvent *event, gpointer) {
        if (event->type == GDK_BUTTON_RELEASE) {
          dragging = false;
          scheduleSample();
        }
      }), nullptr);
  g_signal_connect(termScroll, "scroll-event", G_CALLBACK(pageWheel), nullptr);
}

bool hasLiveTerminal(providers::Id target) {
  auto widget = target == providers::current ? termWidget : parked[target];
  return widget && !exited(widget);
}

// An exited terminal still holds the failure message until dismissed.
bool hasConnectionTerminal(providers::Id target) {
  auto widget = target == providers::current ? termWidget : parked[target];
  return widget && !g_object_get_data(G_OBJECT(widget), "offline");
}

providers::Id previousTerminal() {
  for (auto id : recentTabs)
    if (id != providers::current && hasLiveTerminal(id) &&
        !g_object_get_data(G_OBJECT(parked[id]), "disconnected"))
      return id;
  return providers::Count;
}

namespace {
struct ConversationView {
  GtkWidget *widget;
  transcript::Position scroll;
};
using Conversations = map<string, ConversationView>;
Conversations conversations[providers::Count];

bool reusable(GtkWidget *widget) {
  return widget && !exited(widget) &&
         !g_object_get_data(G_OBJECT(widget), "disconnected");
}

void destroyConversations(Conversations &views) {
  for (auto &[id, view] : views) destroyTerminalWidget(view.widget);
  views.clear();
}

void clearConversations(providers::Id target) {
  destroyConversations(conversations[target]);
}
}

bool backgroundConversation(const string &id) {
  auto &views = conversations[providers::current];
  auto it = views.find(id);
  return it != views.end() && reusable(it->second.widget);
}

bool hasConversations(providers::Id target) {
  for (auto &[id, view] : conversations[target])
    if (reusable(view.widget)) return true;
  return false;
}

void closeConversation(const string &id) {
  if (id.empty() || !backgroundConversation(id)) return;
  auto target = providers::current;
  auto link = direct::connection();
  auto d = gtk_message_dialog_new(GTK_WINDOW(win), GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION,
      GTK_BUTTONS_OK_CANCEL, "Close this background terminal? Running work may stop.");
  gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_CANCEL);
  decorate(d);
  auto result = gtk_dialog_run(GTK_DIALOG(d));
  gtk_widget_destroy(d);
  if (result == GTK_RESPONSE_OK && target == providers::current && link == direct::connection())
    if (auto node = conversations[target].extract(id); node)
      destroyTerminalWidget(node.mapped().widget);
}

void discardParked(providers::Id target) {
  clearConversations(target);
  if (parked[target]) destroyTerminalWidget(exchange(parked[target], nullptr));
}
namespace {
const char *agentActivity() {
  if (direct::enabled()) return direct::activity();
  if (providers::claude()) return "CLAUDE";
  return providers::gemini() ? "GEMINI" : providers::copilot() ? "COPILOT" : providers::freebuff() ? "FREEBUFF" : "HERMES";
}
}

void toggleTerminal(providers::Id target) {
  erase(recentTabs, providers::current);
  if (hasLiveTerminal(providers::current))
    recentTabs.insert(recentTabs.begin(), providers::current);
  ++clipboard::generation;
  if (!providers::local()) {
    cloudConnected = connected;
    cloudState = gtk_label_get_text(GTK_LABEL(activityLabel));
  }
  resetActivity();
  if (termWidget)
    gtk_widget_hide(termWidget);
  dragging = false;
  if (disconnectedTerminal()) {
    terminal = nullptr;
    destroyTerminalWidget(exchange(termWidget, nullptr));
  }
  parked[providers::current]=termWidget;
  termWidget=exchange(parked[target],nullptr);
  terminal = termWidget ? VTE_TERMINAL(termWidget) : nullptr;
  providers::current=target;
  if (!termWidget) {
    if (providers::local())
      openLocal();
    else
      openTerminal(project(), "", "bash");
    return;
  }
  bindScroll();
  resetFiles();
  applyTheme();
  gtk_widget_show(termWidget);
  gtk_widget_grab_focus(termWidget);
  if (exited(termWidget)) {
    setActivity("EXITED");
  } else if (providers::local()) {
    if (direct::ssh()) status(string(providers::name()) + " · SSH · " + direct::destination());
    setActivity(agentActivity());
  } else {
    connected = cloudConnected;
    setActivity(cloudState);
    if (connected)
      viewSession(cloudSession);
  }
}

namespace profiles {
struct SavedTab {
  GtkWidget *widget;
  Conversations sessions;
  transcript::Position scroll;
};
static map<Key,SavedTab> savedTabs;
vector<Key> background() {
  vector<Key> result;
  for (auto &[key,tab] : savedTabs) result.push_back(key);
  return result;
}
bool close(const Key &key) {
  auto node = savedTabs.extract(key);
  if (!node) return false;
  destroyConversations(node.mapped().sessions);
  destroyTerminalWidget(node.mapped().widget);
  return true;
}
void select(providers::Id id, const string &name, bool signIn) {
  if (id == providers::Hermes) {
    auto names = hermes::profiles();
    if (find(names.begin(), names.end(), name) == names.end()) return;
  } else {
    if (!supports(id)) return;
    directory(id,name);
  }
  const bool active = id == providers::current;
  auto &slot = active ? termWidget : parked[id];
  string previousName = id == providers::Hermes ? hermes::activeProfile() : selected[id];
  bool changed = previousName != name;
  if (changed) {
    if (active) {
      ++clipboard::generation;
      clearSessions();
      gtk_entry_set_text(GTK_ENTRY(searchBox),"");
      resetActivity();
      terminal = nullptr;
      dragging = false;
    }
    if (slot) {
      auto previous = exchange(slot,nullptr);
      if (g_object_get_data(G_OBJECT(previous),"offline")) destroyTerminalWidget(previous);
      else {
        gtk_widget_hide(previous);
        savedTabs.emplace(Key{id,previousName},
                          SavedTab{previous,exchange(conversations[id], {}),move(positions[id])});
      }
    }
    clearConversations(id);
    if (id == providers::Hermes) hermes::profile = name;
    else selected[id] = name;
    positions[id] = {};
    if (auto node = savedTabs.extract(Key{id,name}); node) {
      slot = node.mapped().widget;
      conversations[id] = move(node.mapped().sessions);
      positions[id] = move(node.mapped().scroll);
    }
    if (active && slot) {
      terminal = VTE_TERMINAL(slot);
      bindScroll();
      resetFiles();
      applyTheme();
      gtk_widget_show(slot);
      gtk_widget_grab_focus(slot);
      setActivity(exited(slot) ? "EXITED" : agentActivity());
      highlightSession();
    }
  }
  bool existing = slot != nullptr;
  if (!active) {
    if (!existing) hermes::setup = signIn;
    switchProvider(id);
  } else if (!existing) openLocal("", "", signIn);
  if (existing && (signIn || !hasLiveTerminal(id))) openLocal("", "", signIn);
  if (termWidget) gtk_widget_grab_focus(termWidget);
  if (active && changed) refresh();
  status(title(id,name));
  updateDisconnectButton();
}
}

namespace {
struct CloudView {
  GtkWidget *widget;
  string session;
  bool connected;
  string state;
  Conversations sessions;
};
map<CloudKey, CloudView> backgroundCloud;
}

vector<CloudKey> openAccounts() {
  vector<CloudKey> keys;
  for (const auto &[key, view] : backgroundCloud) keys.push_back(key);
  return keys;
}

bool closeBackground(const CloudKey &key) {
  auto it = backgroundCloud.find(key);
  if (it == backgroundCloud.end()) return false;
  auto widget = it->second.widget;
  destroyConversations(it->second.sessions);
  backgroundCloud.erase(it);
  destroyTerminalWidget(widget);
  return true;
}

// The credential store stays authoritative. Only live terminal state is parked.
void changeCloudView(const CloudKey &old, bool keep) {
  bool visible = !providers::local();
  auto &slot = visible ? termWidget : parked[providers::Cloud];
  if (visible) {
    ++clipboard::generation;
    cloudConnected = connected;
    cloudState = gtk_label_get_text(GTK_LABEL(activityLabel));
    resetActivity();
    terminal = nullptr;
    dragging = false;
  }
  if (slot) {
    auto w = exchange(slot, nullptr);
    if (keep && !old.first.empty() && !g_object_get_data(G_OBJECT(w), "offline")) {
      gtk_widget_hide(w);
      backgroundCloud.emplace(old, CloudView{w, cloudSession, cloudConnected, cloudState,
                                           exchange(conversations[providers::Cloud], {})});
    } else destroyTerminalWidget(w);
  }
  clearConversations(providers::Cloud);
  cloudSession.clear();
  cloudConnected = false;
  cloudState.clear();
  if (auto node = backgroundCloud.extract(cloudKey(config)); node) {
    auto &view = node.mapped();
    slot = view.widget;
    conversations[providers::Cloud] = move(view.sessions);
    cloudSession = view.session;
    cloudConnected = view.connected;
    cloudState = view.state;
  }
  if (!visible) return;
  if (!slot) return openTerminal(project(), "", "bash");
  terminal = VTE_TERMINAL(slot);
  bindScroll();
  resetFiles();
  applyTheme();
  gtk_widget_show(slot);
  gtk_widget_grab_focus(slot);
  connected = cloudConnected && !exited(slot);
  setActivity(exited(slot) ? "EXITED" : cloudState);
  if (connected) viewSession(cloudSession);
}

providers::Id parkedProvider() {
  for (auto id : {providers::Native, providers::SSH, providers::Shell, providers::RemoteHermes, providers::RemoteCopilot, providers::RemoteGemini, providers::Hermes, providers::Claude, providers::Freebuff, providers::Copilot, providers::Gemini})
    if (parked[id]) return id;
  return providers::Cloud;
}

bool confirmReplacement(GtkWindow *parent, providers::Id target) {
  auto widget = providers::current == target ? termWidget : parked[target];
  if ((!widget || exited(widget)) && !hasConversations(target)) return true;
  auto d = gtk_message_dialog_new(parent, GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION,
      GTK_BUTTONS_NONE, "Replace the running %s terminal?",
      direct::ssh(target) ? "SSH" : "local Codex");
  gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(d),
      "Changing this connection closes its terminals, including background tasks.");
  gtk_dialog_add_buttons(GTK_DIALOG(d), "Cancel", GTK_RESPONSE_CANCEL, "Replace", GTK_RESPONSE_ACCEPT, nullptr);
  gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_CANCEL);
  decorate(d);
  auto result = gtk_dialog_run(GTK_DIALOG(d));
  gtk_widget_destroy(d);
  return result == GTK_RESPONSE_ACCEPT;
}

void dropCloudTerminal() {
  clearConversations(providers::Cloud);
  if (providers::local() && parked[providers::Cloud]) {
    destroyTerminalWidget(parked[providers::Cloud]);
    parked[providers::Cloud]=nullptr;
    cloudSession.clear();
    cloudConnected=false;
  }
}

namespace {
// Only named conversations can be matched reliably by sidebar ID. SSH also
// keeps its initial PTY because it owns the authenticated control socket.
void parkConversation() {
  auto &views = conversations[providers::current];
  erase_if(views, [](const auto &entry) {
    if (reusable(entry.second.widget)) return false;
    destroyTerminalWidget(entry.second.widget);
    return true;
  });
  if (!termWidget) return;
  auto key = static_cast<const char *>(g_object_get_data(G_OBJECT(termWidget), "active-session-id"));
  bool keep = reusable(termWidget) && (key || direct::ssh());
  ++clipboard::generation;
  resetActivity();
  dragging = false;
  auto old = exchange(termWidget, nullptr);
  terminal = nullptr;
  if (keep) {
    gtk_widget_hide(old);
    views.emplace(key ? key : "", ConversationView{old, position()});
  } else destroyTerminalWidget(old);
}

bool restoreConversation(const string &id) {
  if (!backgroundConversation(id)) return false;
  parkConversation();
  auto next = conversations[providers::current].extract(id);
  termWidget = next.mapped().widget;
  terminal = VTE_TERMINAL(termWidget);
  position() = next.mapped().scroll;
  bindScroll();
  resetFiles();
  applyTheme();
  gtk_widget_show(termWidget);
  gtk_widget_grab_focus(termWidget);
  highlightSession();
  if (!providers::local()) {
    cloudSession = id;
    auto state = static_cast<const char *>(g_object_get_data(G_OBJECT(termWidget), "bridge-state"));
    connected = !state || string_view(state) == "READY";
    setActivity(connected ? "READY" : state);
    if (connected) {
      viewSession(id);
      pendingActivity = g_timeout_add(150, activity, nullptr);
    }
    auto path = static_cast<const char *>(g_object_get_data(G_OBJECT(termWidget), "session-path"));
    status(path ? path : "");
  } else {
    setActivity(agentActivity());
    status(string(providers::name()) + (direct::ssh() ? " · SSH · " + direct::destination() : " · local"));
  }
  updateDisconnectButton();
  return true;
}
}

void redrawCloudSession() {
  if (providers::local() || !connected || !reusable(termWidget)) return;
  auto pointer = static_cast<CodexPointer *>(g_object_get_data(G_OBJECT(termWidget), "codex-pointer"));
  if (pointer && pointer->control >= 0)
    send(pointer->control, "R", 1, MSG_NOSIGNAL | MSG_DONTWAIT);
}

bool focusCloudSession(const string &id) {
  if (providers::local() || id.empty()) return false;
  if (id == cloudSession && reusable(termWidget)) {
    gtk_widget_grab_focus(termWidget);
    return true;
  }
  // Hit the live terminal before requesting project details from CloudCLI.
  return restoreConversation(id);
}

void openLocal(string sid, string profile, bool setup) {
  if (direct::ssh() && disconnectedTerminal() && !direct::connection()) {
    sshDialog(GTK_WINDOW(win));
    return;
  }
  if (!setup && !sid.empty() && termWidget && !exited(termWidget)) {
    auto pid = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(termWidget), "local-pid"));
    auto launched = static_cast<const char *>(
        g_object_get_data(G_OBJECT(termWidget), "active-session-id"));
    string original = launched ? launched : "";
    bool same = direct::enabled() ? original == sid : providers::gemini() ? gemini::alreadyOpen(pid, sid, original)
        : providers::copilot() ? activeSession::copilot(pid, sid, original)
        : (providers::claude() || providers::freebuff()) ? original == sid
        : activeSession::hermes(hermes::profileHome(hermes::activeProfile()), pid, sid, original);
    if (same) {
      g_object_set_data_full(G_OBJECT(termWidget), "active-session-id",
                             g_strdup(sid.c_str()), g_free);
      highlightSession();
      gtk_widget_grab_focus(termWidget);
      return;
    }
  }
  if (!setup && profile.empty() && !direct::signingIn && !direct::shell()) {
    if (restoreConversation(sid)) return;
    auto link = direct::connection();
    bool localNew = !direct::ssh() && sid.empty() && termWidget &&
                    g_object_get_data(G_OBJECT(termWidget), "active-session-id");
    if (localNew || (!sid.empty() && (!direct::ssh() || (link && access(link->socket.c_str(), F_OK) == 0)))) {
      parkConversation();
      if (localNew) {
        openTerminal("", "", "local");
        return;
      }
    }
  }
  if (sid.empty() && termWidget && (!exited(termWidget) || hasConversations(providers::current))) {
    auto dialog = gtk_message_dialog_new(GTK_WINDOW(win), GTK_DIALOG_MODAL,
        GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE, "Replace the running %s terminal?",providers::name());
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dialog),
        "This replaces the current terminal. Running tasks may stop.");
    gtk_dialog_add_buttons(GTK_DIALOG(dialog), "Cancel", GTK_RESPONSE_CANCEL,
        "Replace", GTK_RESPONSE_ACCEPT, nullptr);
    gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_CANCEL);
    decorate(dialog);
    int result = gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
    if (result != GTK_RESPONSE_ACCEPT)
      return;
  }
  if (!profile.empty() || setup) {
    if(providers::current == providers::Hermes)hermes::profile = profile;
    hermes::setup = setup;
    gtk_entry_set_text(GTK_ENTRY(searchBox), "");
    refresh();
  }
  openTerminal("", sid, "local");
}

void openTerminal(string path, string sid, string mode) {
  if (mode != "local" && focusCloudSession(sid)) return;
  if (!providers::local() && mode != "offline") parkConversation();
  if (mode == "offline" || (direct::ssh() && (sid.empty() || termWidget)))
    clearConversations(providers::current);
  ++clipboard::generation;
  resetActivity();
  if (!providers::local())
    cloudSession = sid;
  if (termWidget)
    destroyTerminalWidget(termWidget);
  termWidget = vte_terminal_new();
  if (!sid.empty())
    g_object_set_data_full(G_OBJECT(termWidget), "active-session-id",
                           g_strdup(sid.c_str()), g_free);
  highlightSession();
  g_signal_connect(termWidget, "focus-in-event",
      G_CALLBACK(+[](GtkWidget *w, GdkEventFocus *, gpointer) -> gboolean {
        if (w == termWidget) highlightSession();
        return FALSE;
      }), nullptr);
  g_object_set_data_full(G_OBJECT(termWidget),"session-path",g_strdup(path.c_str()),g_free);
  g_signal_connect(termWidget, "notify::current-directory-uri", G_CALLBACK(+[](GtkWidget *w, GParamSpec *, gpointer) { if(w == termWidget) resetFiles(); }), nullptr);
  terminal = VTE_TERMINAL(termWidget);
  pack(frameBox, termWidget, true);
  vte_terminal_set_scrollback_lines(terminal, 10000);
  vte_terminal_set_scroll_on_output(terminal, FALSE);
  vte_terminal_set_scroll_on_keystroke(terminal, TRUE);
  bool paged = mode == "codex" || mode == "reattach" ||
               (mode == "local" && !hermes::setup && !direct::signingIn &&
                (providers::copilot() || providers::freebuff() ||
                 (direct::enabled() && direct::codex())));
  if (!direct::ssh() && !direct::signingIn && (paged || (mode == "local" && !hermes::setup)))
    g_object_set_data(G_OBJECT(termWidget), "image-paste", GINT_TO_POINTER(1));
  if (paged) {
    position() = {};
    dragging = false;
    action(termWidget, "contents-changed", [owner = termWidget] {
      if (owner == termWidget)
        scheduleSample();
    });
    g_signal_connect(termWidget, "key-press-event",
        G_CALLBACK(+[](GtkWidget *w, GdkEventKey *key, gpointer) -> gboolean {
          if (w == termWidget && paging() && !(key->state & gtk_accelerator_get_default_mod_mask()) &&
              (key->keyval == GDK_KEY_Page_Up || key->keyval == GDK_KEY_Page_Down)) {
            position().request(key->keyval == GDK_KEY_Page_Up ? -1 : 1);
            syncPosition();
          }
          return FALSE;
        }), nullptr);
    if (!providers::copilot())
      g_signal_connect(termWidget, "scroll-event", G_CALLBACK(pageWheel), nullptr);
    g_object_set_data(G_OBJECT(termWidget), "page-keys", GINT_TO_POINTER(1));
    auto adj = gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(terminal));
    g_signal_connect_object(adj, "changed",
        G_CALLBACK(+[](GtkAdjustment *, GtkWidget *owner) {
          if (owner == termWidget)
            bindScroll();
        }), termWidget, G_CONNECT_DEFAULT);
  }
  bindScroll();
  if (mode != "local" && mode != "offline") resetFiles();
  vte_terminal_set_allow_hyperlink(terminal, true);
  auto re = vte_regex_new_for_match(R"link((?i)https?://[^\s<>"'`]+)link", -1,
                                    VTE_REGEX_FLAGS_DEFAULT | 0x400, nullptr);
  if (re) {
    auto tag = vte_terminal_match_add_regex(terminal, re, 0);
    vte_terminal_match_set_cursor_name(terminal, tag, "pointer");
    vte_regex_unref(re);
  }
  g_signal_connect(termWidget, "button-press-event", G_CALLBACK(press),
                   nullptr);
  g_signal_connect(termWidget, "button-release-event", G_CALLBACK(release),
                   nullptr);
  g_signal_connect(termWidget, "key-press-event", G_CALLBACK(keys), nullptr);
  auto current = termWidget;
  action(termWidget, "window-title-changed", [current, mode, sid] {
    if (mode == "local") return;
    auto t = vte_terminal_get_window_title(VTE_TERMINAL(current));
    if (!t)
      return;
    string title = t, prefix = "NeuralDeck · ";
    if (title.starts_with(prefix))
      g_object_set_data_full(G_OBJECT(current), "bridge-state",
                             g_strdup(title.c_str() + prefix.size()), g_free);
    if (title.starts_with(prefix))
      g_object_set_data(G_OBJECT(current), "disconnected",
                        GINT_TO_POINTER(title == prefix + "DISCONNECTED"));
    if (current != termWidget && current != parked[providers::Cloud]) {
      for (auto &[key, view] : backgroundCloud) {
        if (view.widget == current && title.starts_with(prefix)) {
          view.state = title.substr(prefix.size());
          view.connected = view.state == "READY";
        }
      }
      return;
    }
    if (current == parked[providers::Cloud]) {
      if (title.starts_with(prefix)) {
        cloudState = title.substr(prefix.size());
        cloudConnected = cloudState == "READY";
      } else if (cloudState == "CONNECTING") {
        cloudConnected = mode != "bash";
        cloudState = cloudConnected ? "READY" : "SHELL";
      }
      return;
    }
    if (title.starts_with(prefix)) {
      auto state = title.substr(prefix.size());
      connected = state == "READY";
      viewSession(connected ? sid : string{});
      setActivity(state);
    } else {
      // VTE can coalesce the bridge's READY and the program's first OSC title.
      if (string(gtk_label_get_text(GTK_LABEL(activityLabel))) ==
          "CONNECTING") {
        connected = mode != "bash";
        if (connected)
          viewSession(sid);
        setActivity(connected ? "READY" : "SHELL");
        if (connected && !pendingActivity)
          pendingActivity = g_timeout_add(150, activity, nullptr);
      }
      if (title != gtk_label_get_text(GTK_LABEL(statusLabel)))
        status(title);
    }
  });
  if (mode == "codex" || mode == "reattach")
    action(termWidget, "contents-changed", [current] {
      if (current == termWidget && connected && !pendingActivity)
        pendingActivity = g_timeout_add(150, activity, nullptr);
    });
  g_signal_connect(termWidget, "child-exited",
                   G_CALLBACK(+[](GtkWidget *w, int, gpointer) {
                     g_object_set_data(G_OBJECT(w), "exited", GINT_TO_POINTER(1));
                     scheduleTabs();
                     if (w == termWidget) {
                       highlightSession();
                       viewSession({});
                       connected = false;
                       setActivity("EXITED");
                       status("Shell exited");
                       if (direct::ssh()) {
                         if (!hasConversations(providers::current)) clearSessions();
                         auto link = direct::connection();
                         if (link && link->password) {
                           link->askpass.clear();
                           g_autofree auto output = vte_terminal_get_text(VTE_TERMINAL(w), nullptr, nullptr, nullptr);
                           if (output && string_view(output).find("Permission denied (publickey)") != string_view::npos)
                             status("SSH server requires a key. Password login was not offered.");
                         }
                       }
                       updateDisconnectButton();
                     }
                   }),
                   nullptr);
  bindTerminal();
  gtk_widget_show(termWidget);
  gtk_widget_grab_focus(termWidget);
  if (mode == "offline") {
    g_object_set_data(G_OBJECT(termWidget), "offline", GINT_TO_POINTER(1));
    g_object_set_data(G_OBJECT(termWidget), "exited", GINT_TO_POINTER(1));
    vte_terminal_set_input_enabled(terminal, FALSE);
    string name = direct::ssh() ? "SSH" : providers::name();
    string message = name + " disconnected. Select " + name + " to reconnect.";
    vte_terminal_feed(terminal, message.c_str(), -1);
    setActivity("DISCONNECTED");
    status("Disconnected");
    resetFiles();
    updateDisconnectButton();
    return;
  }
  updateDisconnectButton();
  if (mode == "local") {
    if (direct::ssh()) status(string(providers::name()) + " · SSH · " + direct::destination());
    setActivity(agentActivity());
    if (direct::ssh()) bindPointer(termWidget, -1);
    hermes::spawn(terminal, sid);
    scheduleTabs();
    resetFiles();
    return;
  }
  string exe = fs::canonical("/proc/self/exe");
  char *args[] = {exe.data(),  const_cast<char *>("--shell"),
                  path.data(), sid.data(),
                  mode.data(), nullptr};
  setActivity("CONNECTING");
  status(path);
  int channel[2] = {-1, -1}, target = 3;
  bool controlled = mode != "bash" &&
      socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, channel) == 0;
  if (controlled) bindPointer(termWidget, channel[0]);
  // VTE takes ownership of the child socket.
  string identity = "NEURALDECK_EXPECTED_ACCOUNT=" + J(cloudKey(config)).dump();
  const char *env[] = {identity.c_str(), controlled ? "NEURALDECK_SELECTION_FD=3" : nullptr, nullptr};
  vte_terminal_spawn_with_fds_async(
      terminal, VTE_PTY_DEFAULT, nullptr, args, env,
      channel + 1, controlled ? 1 : 0, &target, controlled ? 1 : 0, G_SPAWN_DEFAULT,
      nullptr, nullptr, nullptr, -1, nullptr,
      [](VteTerminal *t, GPid, GError *e, gpointer) {
        if (t == terminal && e)
          status(e->message);
      },
      nullptr);
}
