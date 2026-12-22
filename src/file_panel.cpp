#include "files.hpp"
#include "ssh_transfer.hpp"
#include "ui.hpp"

namespace {
using namespace files;
GtkWidget *panel, *split, *toggle, *location, *tree, *preview, *tools, *up,
    *renameItem, *removeItem, *copyButton, *newFile, *newDir;
GtkWidget *transferRow, *uploadButton, *downloadButton, *progress,
    *cancelTransfer;
shared_ptr<Transfer> transfer;
GtkWidget *reload, *transfers;
GtkListStore *model;
Result contents;
unsigned generation = 0;
bool busy = false;
int height = 270;

Location start() {
  Location loc;
  loc.local = providers::local() && !direct::ssh();
  if (direct::ssh()) {
    loc.root = "/";
    if (auto link = direct::connection())
      loc.id = link->socket;
  }
  if (!termWidget)
    return loc;
  if (auto uri = vte_terminal_get_current_directory_uri(terminal)) {
    g_autofree auto path = g_filename_from_uri(uri, nullptr, nullptr);
    if (path)
      loc.path = path;
  }
  if (direct::ssh())
    return loc;
  if (loc.local) {
    int pid =
        GPOINTER_TO_INT(g_object_get_data(G_OBJECT(termWidget), "local-pid"));
    if (pid > 0 && !g_object_get_data(G_OBJECT(termWidget), "exited")) {
      error_code ec;
      auto cwd = fs::read_symlink("/proc/" + to_string(pid) + "/cwd", ec);
      if (!ec)
        loc.path = cwd.string();
    }
    if (loc.path.empty())
      loc.path = g_get_home_dir();
  } else if (loc.path.empty()) {
    auto path = static_cast<char *>(
        g_object_get_data(G_OBJECT(termWidget), "session-path"));
    if (path)
      loc.path = path;
  }
  return loc;
}
void message(const string &s) {
  auto buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(preview));
  gtk_text_buffer_set_text(buffer, s.c_str(), -1);
}
Entry selected() {
  GtkTreeIter it;
  auto selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(tree));
  if (gtk_tree_selection_get_selected(selection, nullptr, &it)) {
    guint idx;
    gtk_tree_model_get(GTK_TREE_MODEL(model), &it, 2, &idx, -1);
    if (idx < contents.entries.size())
      return contents.entries[idx];
  }
  return {};
}
void controls() {
  auto &loc = contents.location;
  bool has = !selected().name.empty();
  bool ready = !busy && !transfer && direct::ssh() && loc.writable();
  gtk_widget_set_sensitive(uploadButton, ready);
  gtk_widget_set_sensitive(downloadButton,
                           ready && has && !selected().directory);
  gtk_widget_set_sensitive(copyButton, has || !loc.path.empty());
  gtk_widget_set_sensitive(up, !loc.path.empty() && parent(loc) != loc.path);
  for (auto w : {newFile, newDir})
    gtk_widget_set_sensitive(w, loc.writable());
  for (auto w : {removeItem, renameItem})
    gtk_widget_set_sensitive(w, has && loc.writable());
}
void describe() {
  auto e = selected();
  if (!e.name.empty())
    message(e.name + "\n\n" +
            (e.directory ? "Folder" : to_string(e.size) + " bytes") +
            "\nDouble-click to open.");
  else
    message(contents.message.empty() ? countLabel(contents.entries.size())
                                     : contents.message);
  controls();
}
void showLocation(const Location &loc) {
  auto title = string(loc.local ? "Local   " : "CloudCLI   ") + loc.path;
  if (direct::ssh())
    title = "SSH   " + direct::destination() + "   " + loc.path;
  gtk_label_set_text(GTK_LABEL(location), title.c_str());
  gtk_widget_set_tooltip_text(location, title.c_str());
}
void perform(Location loc, Op op = Op::List, Entry e = {}, string name = {}) {
  if (disconnectedTerminal()) return;
  auto gen = ++generation, login = account;
  int index = 0;
  GtkTreeIter cursor;
  if (gtk_tree_selection_get_selected(
          gtk_tree_view_get_selection(GTK_TREE_VIEW(tree)), nullptr, &cursor))
    gtk_tree_model_get(GTK_TREE_MODEL(model), &cursor, 2, &index, -1);
  auto selection = restoreSelection(contents.location, loc, selected().name,
                                    index, op, name);
  busy = true;
  controls();
  gtk_widget_set_sensitive(tools, false);

  message("Loading…");
  auto url = str(config, "url"), token = str(config, "auth_token");
  bool remote = direct::ssh();
  auto link = direct::connection();
  thread([=] {
    Result result;
    string error;
    try {
      auto request = [&](string method, string path, Json body) {
        g_autoptr(SoupSession) client = soup_session_new();
        soup_session_set_timeout(client, 30);
        g_autoptr(SoupMessage) msg =
            soup_message_new(method.c_str(), (url + path).c_str());
        if (!msg)
          throw runtime_error("Invalid CloudCLI address");
        soup_message_set_flags(msg, SOUP_MESSAGE_NO_REDIRECT);
        soup_message_headers_replace(soup_message_get_request_headers(msg),
                                     "Authorization",
                                     ("Bearer " + token).c_str());
        if (!body.is_null()) {
          string data = body.dump();
          g_autoptr(GBytes) bytes = g_bytes_new(data.data(), data.size());
          soup_message_set_request_body_from_bytes(msg, "application/json",
                                                   bytes);
        }
        GError *err = nullptr;
        g_autoptr(GBytes) bytes =
            soup_session_send_and_read(client, msg, nullptr, &err);
        return decode(msg, bytes, err);
      };
      result = remote ? runSSH(link, loc, op, e, name)
                      : files::run(loc, op, e, name, request);
    } catch (const exception &ex) {
      error = ex.what();
    }
    auto done = new Action([gen, login, op, selection, error,
                            result = move(result)]() mutable {
      if (gen != generation || login != account)
        return;
      busy = false;
      gtk_widget_set_sensitive(tools, true);
      gtk_widget_set_sensitive(tree, true);
      if (!error.empty()) {
        message(error);
        controls();
        return;
      }
      if (op == Op::Preview) {
        message(result.message);
        controls();
        return;
      }
      gtk_list_store_clear(model);
      contents = move(result);
      showLocation(contents.location);
      guint i = 0;
      for (auto &f : contents.entries) {
        GtkTreeIter it;
        gtk_list_store_insert_with_values(
            model, &it, -1, 0,
            f.directory ? "folder-symbolic" : "text-x-generic-symbolic", 1,
            f.name.c_str(), 2, i++, -1);
      }
      if (i) {
        auto path =
            gtk_tree_path_new_from_indices(selection.row(contents.entries), -1);
        gtk_tree_view_set_cursor(GTK_TREE_VIEW(tree), path, nullptr, false);
        gtk_tree_path_free(path);
      }
      describe();
    });
    g_idle_add(
        [](gpointer p) -> gboolean {
          unique_ptr<Action> done(static_cast<Action *>(p));
          (*done)();
          return G_SOURCE_REMOVE;
        },
        done);
  }).detach();
}
void beginTransfer(bool upload, string dropped = {}) {
  if (busy || transfer || !direct::ssh())
    return;
  auto link = direct::connection();
  auto loc = contents.location;
  auto entry = selected();
  auto gen = generation;
  if (!link || loc.id != link->socket || !loc.writable() ||
      (!upload && (entry.name.empty() || entry.directory)))
    return;
  string path = move(dropped);
  if (path.empty()) {
    string title = upload ? "Upload to " + link->destination + " " + loc.path
                          : "Download from " + link->destination;
    auto chooser = gtk_file_chooser_dialog_new(
        title.c_str(), GTK_WINDOW(win),
        upload ? GTK_FILE_CHOOSER_ACTION_OPEN : GTK_FILE_CHOOSER_ACTION_SAVE,
        "Cancel", GTK_RESPONSE_CANCEL, upload ? "Upload" : "Download",
        GTK_RESPONSE_ACCEPT, nullptr);
    gtk_file_chooser_set_local_only(GTK_FILE_CHOOSER(chooser), true);
    static string lastFolder;
    auto folder = lastFolder.empty()
                      ? g_get_user_special_dir(G_USER_DIRECTORY_DOWNLOAD)
                      : lastFolder.c_str();
    if (!folder || !g_file_test(folder, G_FILE_TEST_IS_DIR))
      folder = g_get_home_dir();
    gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(chooser), folder);
    if (!upload)
      gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(chooser),
                                        entry.name.c_str());
    if (gtk_dialog_run(GTK_DIALOG(chooser)) == GTK_RESPONSE_ACCEPT) {
      g_autofree auto chosen =
          gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(chooser));
      if (chosen) {
        path = chosen;
        lastFolder = fs::path(path).parent_path().string();
      }
    }
    gtk_widget_destroy(chooser);
  } else {
    auto ask = gtk_message_dialog_new(
        GTK_WINDOW(win), GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION,
        GTK_BUTTONS_OK_CANCEL, "Upload %s to %s?",
        fs::path(path).filename().c_str(), link->destination.c_str());
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(ask), "%s",
                                             loc.path.c_str());
    bool ok = gtk_dialog_run(GTK_DIALOG(ask)) == GTK_RESPONSE_OK;
    gtk_widget_destroy(ask);
    if (!ok)
      return;
  }
  if (gen != generation || path.empty() || transfer ||
      link != direct::connection())
    return;
  if (upload)
    entry = Entry{fs::path(path).filename().string()};
  bool overwrite = false;
  if (upload) {
    for (const auto &item : contents.entries) {
      if (item.name != entry.name)
        continue;
      if (item.directory) {
        message("A folder already has that name.");
        return;
      }
      overwrite = true;
      break;
    }
  } else {
    error_code ec;
    auto type = fs::symlink_status(path, ec);
    if (fs::exists(type) && !fs::is_regular_file(type)) {
      message("Only regular files can be replaced.");
      return;
    }
    overwrite = fs::is_regular_file(type);
  }
  if (overwrite) {
    auto destination =
        upload ? link->destination + "  " + join(loc, entry.name) : path;
    auto dlg = gtk_message_dialog_new(GTK_WINDOW(win), GTK_DIALOG_MODAL,
                                      GTK_MESSAGE_WARNING, GTK_BUTTONS_NONE,
                                      "Replace the existing file?");
    gtk_window_set_title(GTK_WINDOW(dlg), "Confirm overwrite");
    decorate(dlg);
    gtk_message_dialog_format_secondary_text(
        GTK_MESSAGE_DIALOG(dlg),
        "%s\n\nThe current contents will be lost once the transfer finishes.",
        destination.c_str());
    gtk_dialog_add_buttons(GTK_DIALOG(dlg), "Cancel", GTK_RESPONSE_CANCEL,
                           "Replace", GTK_RESPONSE_ACCEPT, nullptr);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_CANCEL);
    bool accept = gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT;
    gtk_widget_destroy(dlg);
    if (!accept || gen != generation || link != direct::connection() ||
        transfer)
      return;
  }
  auto job = shared_ptr<Transfer>(
      new Transfer{link, loc, entry, path, upload, overwrite});
  transfer = job;
  gtk_widget_show(transferRow);
  controls();
  auto text = string(upload ? "Uploading " : "Downloading ") + entry.name +
              " · " + link->destination;
  gtk_progress_bar_set_text(GTK_PROGRESS_BAR(progress), text.c_str());
  gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(progress), 0);
  gtk_widget_show(cancelTransfer);
  auto timer = g_timeout_add(
      120,
      [](gpointer) -> gboolean {
        if (!transfer)
          return G_SOURCE_REMOVE;
        auto total = transfer->total.load();
        if (total)
          gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(progress),
                                        double(transfer->done) / total);
        else
          gtk_progress_bar_pulse(GTK_PROGRESS_BAR(progress));
        return G_SOURCE_CONTINUE;
      },
      nullptr);
  thread([job, timer] {
    string error;
    try {
      job->run();
    } catch (const exception &e) {
      error = e.what();
    }
    auto callback = new Action([job, error, timer] {
      g_source_remove(timer);
      transfer.reset();
      gtk_widget_hide(cancelTransfer);
      auto result = error.empty()
                        ? string(job->upload ? "Uploaded " : "Downloaded ") +
                              job->remote.name
                        : error;
      if (!error.empty() && job->link == direct::connection())
        message(error);
      status(result);
      controls();
      gtk_widget_hide(transferRow);
      if (error.empty() && job->upload && job->link == direct::connection() &&
          contents.location.path == job->location.path &&
          gtk_widget_get_visible(panel) && !busy)
        perform(contents.location);
    });
    g_idle_add_full(
        G_PRIORITY_DEFAULT_IDLE,
        [](gpointer data) -> gboolean {
          (*static_cast<Action *>(data))();
          return G_SOURCE_REMOVE;
        },
        callback, [](gpointer data) { delete static_cast<Action *>(data); });
  }).detach();
}

void transferControls(GtkWidget *row) {
  transfers = box(false, 0);
  styleClass(transfers, "linked");
  pack(row, transfers);
  transferRow = box(false, 4);
  pack(panel, transferRow);
  uploadButton = button(transfers, "Upload", [] { beginTransfer(true); });
  downloadButton = button(transfers, "Download", [] { beginTransfer(false); });
  progress = gtk_progress_bar_new();
  gtk_progress_bar_set_show_text(GTK_PROGRESS_BAR(progress), true);
  gtk_progress_bar_set_ellipsize(GTK_PROGRESS_BAR(progress),
                                 PANGO_ELLIPSIZE_MIDDLE);
  gtk_progress_bar_set_text(GTK_PROGRESS_BAR(progress),
                            "Drop a file here to upload");
  pack(transferRow, progress, true);
  cancelTransfer = button(transferRow, "Cancel", [] {
    if (transfer)
      g_cancellable_cancel(transfer->cancel);
  });
  gtk_widget_set_no_show_all(cancelTransfer, true);
  gtk_drag_dest_set(panel, GTK_DEST_DEFAULT_ALL, nullptr, 0, GDK_ACTION_COPY);
  gtk_drag_dest_add_uri_targets(panel);
  g_signal_connect(
      panel, "drag-data-received",
      G_CALLBACK(+[](GtkWidget *, GdkDragContext *, gint, gint,
                     GtkSelectionData *data, guint, guint, gpointer) {
        if (!direct::ssh() || busy || transfer)
          return;
        g_auto(GStrv) uris = gtk_selection_data_get_uris(data);
        if (!uris || !uris[0] || uris[1]) {
          message("Drop one local file at a time.");
          return;
        }
        g_autoptr(GFile) file = g_file_new_for_uri(uris[0]);
        g_autofree auto path = g_file_get_path(file);
        if (path)
          beginTransfer(true, path);
        else
          message("Choose a local file.");
      }),
      nullptr);
}

void change(Op op) {
  if (busy)
    return;
  auto gen = generation;
  auto e = selected();
  auto loc = contents.location;
  if (!loc.writable() ||
      ((op == Op::Rename || op == Op::Delete) && e.name.empty()))
    return;
  string name;
  bool accept = false;
  if (op == Op::Delete) {
    auto question = prompt(loc, e);
    if (direct::ssh())
      question.replace(0, question.find('\n'),
                       "Permanently delete from " + direct::destination() +
                           "?");
    auto dlg = gtk_message_dialog_new(GTK_WINDOW(win), GTK_DIALOG_MODAL,
                                      GTK_MESSAGE_WARNING, GTK_BUTTONS_NONE,
                                      "%s", question.c_str());
    decorate(dlg);
    gtk_dialog_add_buttons(GTK_DIALOG(dlg), "Cancel", GTK_RESPONSE_CANCEL,
                           loc.local ? "Move to Trash" : "Delete permanently",
                           GTK_RESPONSE_ACCEPT, nullptr);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_CANCEL);
    accept = gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT;
    gtk_widget_destroy(dlg);
  } else {
    auto title = op == Op::Rename   ? "Rename"
                 : op == Op::Folder ? "New folder"
                                    : "New file";
    auto dlg = gtk_dialog_new_with_buttons(
        title, GTK_WINDOW(win), GTK_DIALOG_MODAL, "Cancel", GTK_RESPONSE_CANCEL,
        title, GTK_RESPONSE_ACCEPT, nullptr);
    decorate(dlg);
    auto entry = gtk_entry_new();
    gtk_entry_set_width_chars(GTK_ENTRY(entry), 40);
    gtk_entry_set_activates_default(GTK_ENTRY(entry), true);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    if (op == Op::Rename)
      gtk_entry_set_text(GTK_ENTRY(entry), e.name.c_str());
    gtk_container_set_border_width(GTK_CONTAINER(dlg), 12);
    pack(gtk_dialog_get_content_area(GTK_DIALOG(dlg)), entry);
    gtk_widget_show_all(dlg);
    accept = gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT;
    name = text(entry);
    gtk_widget_destroy(dlg);
  }
  if (accept && gen == generation)
    perform(loc, op, e, name);
}
void activate() {
  if (busy)
    return;
  auto loc = contents.location;
  auto entry = selected();
  if (entry.name.empty())
    return;
  if (entry.directory) {
    loc.path = join(loc, entry.name);
    perform(loc);
  } else
    perform(loc, Op::Preview, entry);
}
} // namespace
void resetFiles() {
  ++generation;
  if (!panel || !gtk_widget_get_visible(panel))
    return;
  gtk_widget_set_visible(transferRow, bool(transfer));
  gtk_widget_set_visible(transfers, direct::ssh());
  gtk_list_store_clear(model);
  contents = {};
  auto loc = start();
  showLocation(loc);
  if (disconnectedTerminal()) {
    busy = false;
    gtk_widget_set_sensitive(tools, false);
    message("Disconnected");
    return;
  }
  if (direct::ssh() && !loc.id.empty() && access(loc.id.c_str(), F_OK) != 0) {
    // The PTY can be visible before interactive SSH authentication finishes.
    busy = false;
    gtk_widget_set_sensitive(tools, true);

    controls();
    message("Waiting for SSH authentication…");
    g_timeout_add(
        400,
        [](gpointer data) -> gboolean {
          if (GPOINTER_TO_UINT(data) != generation || !direct::ssh())
            return G_SOURCE_REMOVE;
          auto link = direct::connection();
          if (!link || !termWidget ||
              g_object_get_data(G_OBJECT(termWidget), "exited")) {
            message("SSH disconnected.");
            return G_SOURCE_REMOVE;
          }
          if (access(link->socket.c_str(), F_OK) != 0)
            return G_SOURCE_CONTINUE;
          resetFiles();
          return G_SOURCE_REMOVE;
        },
        GUINT_TO_POINTER(generation));
    return;
  }
  perform(loc);
}
void filePanel(GtkWidget *deck, GtkWidget *viewport, GtkWidget *footer) {
  split = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
  gtk_paned_set_wide_handle(GTK_PANED(split), true);
  pack(deck, split, true);
  gtk_paned_pack1(GTK_PANED(split), viewport, true, false);
  panel = box(true, 4);
  gtk_container_set_border_width(GTK_CONTAINER(panel), 5);
  gtk_paned_pack2(GTK_PANED(split), panel, false, false);
  tools = box(true, 4);
  pack(panel, tools);
  auto top = box(false, 10), row = box(false, 10);
  pack(tools, top);
  pack(tools, row);
  auto group = [](GtkWidget *row) {
    auto buttons = box(false, 0);
    styleClass(buttons, "linked");
    pack(row, buttons);
    return buttons;
  };
  auto nav = group(top), create = group(row), edit = group(row);
  up = button(nav, "Up", [] {
    auto loc = contents.location;
    loc.path = parent(loc);
    perform(loc);
  });
  button(nav, "Current", resetFiles);
  reload = button(nav, "Refresh", [] {
    if (contents.location.path.empty())
      resetFiles();
    else
      perform(contents.location);
  });
  location = label("");
  gtk_label_set_ellipsize(GTK_LABEL(location), PANGO_ELLIPSIZE_MIDDLE);
  pack(top, location, true);
  newFile = button(create, "+ File", [] { change(Op::File); });
  newDir = button(create, "+ Folder", [] { change(Op::Folder); });
  renameItem = button(edit, "Rename", [] { change(Op::Rename); });
  copyButton = button(edit, "Copy path", [] {
    auto e = selected();
    auto loc = contents.location;
    copyText(e.name.empty() ? loc.path : join(loc, e.name));
    status("Path copied");
  });
  transferControls(row);
  pack(row, label(""), true);
  removeItem = button(row, "Delete", [] { change(Op::Delete); });
  gtk_widget_set_tooltip_text(up, "Parent folder (Backspace or Left)");
  gtk_widget_set_tooltip_text(reload, "Refresh files (F5)");
  gtk_widget_set_tooltip_text(renameItem, "Rename (F2)");
  gtk_widget_set_tooltip_text(removeItem, "Delete selected item (Delete)");
  auto body = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
  pack(panel, body, true);
  model = gtk_list_store_new(3, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_UINT);
  tree = gtk_tree_view_new_with_model(GTK_TREE_MODEL(model));
  g_object_unref(model);
  gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(tree), false);
  gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(tree), -1, "Type",
                                              gtk_cell_renderer_pixbuf_new(),
                                              "icon-name", 0, nullptr);
  gtk_tree_view_insert_column_with_attributes(GTK_TREE_VIEW(tree), -1, "Name",
                                              gtk_cell_renderer_text_new(),
                                              "text", 1, nullptr);
  gtk_tree_view_set_search_column(GTK_TREE_VIEW(tree), 1);
  gtk_paned_pack1(GTK_PANED(body), scroll(tree), false, true);
  gtk_paned_set_position(GTK_PANED(body), 300);
  preview = gtk_text_view_new();
  gtk_text_view_set_editable(GTK_TEXT_VIEW(preview), false);
  gtk_text_view_set_monospace(GTK_TEXT_VIEW(preview), true);
  gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(preview), GTK_WRAP_WORD_CHAR);
  gtk_text_view_set_left_margin(GTK_TEXT_VIEW(preview), 10);
  gtk_text_view_set_top_margin(GTK_TEXT_VIEW(preview), 6);
  gtk_paned_pack2(GTK_PANED(body), scroll(preview), true, true);
  css(tree, "file-list");
  css(preview, "file-preview");
  action(tree, "cursor-changed", describe);
  g_signal_connect(
      tree, "row-activated",
      G_CALLBACK(+[](GtkTreeView *, GtkTreePath *, GtkTreeViewColumn *,
                     gpointer) { activate(); }),
      nullptr);

  gtk_widget_show_all(panel);
  gtk_widget_hide(panel);
  gtk_widget_set_no_show_all(panel, true);
  toggle = button(footer, "Files ▴", [] {
    if (gtk_widget_get_visible(panel)) {
      height = gtk_widget_get_allocated_height(split) -
               gtk_paned_get_position(GTK_PANED(split));
      gtk_widget_hide(panel);
      gtk_button_set_label(GTK_BUTTON(toggle), "Files ▴");
      if (termWidget)
        gtk_widget_grab_focus(termWidget);
    } else {
      auto h = gtk_widget_get_allocated_height(split);
      gtk_widget_show(panel);
      gtk_paned_set_position(GTK_PANED(split), max(h / 3, h - height));
      gtk_button_set_label(GTK_BUTTON(toggle), "Files ▾");
    }
    resetFiles();
    if (gtk_widget_get_visible(panel))
      gtk_widget_grab_focus(tree);
  });
  css(toggle, "files-tab");
  gtk_widget_set_tooltip_text(toggle, "Toggle files (F9)");
}

bool filesKey(GdkEventKey *e) {
  if (e->keyval == GDK_KEY_F9) {
    gtk_button_clicked(GTK_BUTTON(toggle));
    return true;
  }
  if (!gtk_widget_get_visible(panel) || !gtk_widget_has_focus(tree))
    return false;
  if (e->keyval == GDK_KEY_Escape && termWidget) {
    gtk_widget_grab_focus(termWidget);
    return true;
  }
  if (busy)
    return false;
  GtkWidget *target = nullptr;
  switch (e->keyval) {
  case GDK_KEY_KP_Delete:
  case GDK_KEY_Delete:
    target = removeItem;
    break;
  case GDK_KEY_F2:
    target = renameItem;
    break;
  case GDK_KEY_F5:
    target = reload;
    break;
  case GDK_KEY_Up:
    if (!(e->state & GDK_MOD1_MASK))
      return false;
    [[fallthrough]];
  case GDK_KEY_Left:
  case GDK_KEY_BackSpace:
    target = up;
    break;
  case GDK_KEY_Right:
  case GDK_KEY_Return:
  case GDK_KEY_KP_Enter:
    activate();
    return true;
  case GDK_KEY_c:
    if (!(e->state & GDK_CONTROL_MASK))
      return false;
    target = copyButton;
    break;
  default:
    return false;
  }
  if (gtk_widget_is_sensitive(target))
    gtk_button_clicked(GTK_BUTTON(target));
  if (gtk_widget_get_visible(panel))
    gtk_widget_grab_focus(tree);
  return true;
}
