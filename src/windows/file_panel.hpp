#pragma once
namespace filePanel {
using namespace files;
Result contents;
unsigned generation = 0, dialogGeneration = 0;
bool busy = false;
Op pending = Op::List;
Entry selected() {
  int index = SendMessageW(ctl(FileRows), LB_GETCURSEL, 0, 0);
  return index >= 0 && size_t(index) < contents.entries.size()
             ? contents.entries[index]
             : Entry{};
}
void controls() {
  bool has = !selected().name.empty();
  auto &loc = contents.location;
  for (int id = FileUp; id < FileRows; ++id)
    EnableWindow(ctl(id), !busy);
  EnableWindow(ctl(FileUp), !busy && parent(loc) != loc.path);
  for (int id : {FileCreate, FolderCreate})
    EnableWindow(ctl(id), !busy && loc.writable());
  for (int id : {FileRename, FileDelete})
    EnableWindow(ctl(id), !busy && has && loc.writable());
}
void describe() {
  auto e = selected();
  if (!e.name.empty())
    put(FileText, wide(e.name + "\r\n" +
                       (e.directory ? "Folder" : to_string(e.size) + " bytes") +
                       "\r\nDouble-click to open."));
  else
    put(FileText,
        wide(contents.message.empty() ? countLabel(contents.entries.size())
                                      : contents.message));
  controls();
}
void loadDir(Location loc, Op op = Op::List, Entry entry = {},
             string name = {}) {
  unsigned gen = ++generation, login = account;
  auto selection = restoreSelection(
      contents.location, loc, selected().name,
      int(SendMessageW(ctl(FileRows), LB_GETCURSEL, 0, 0)), op, name);
  busy = true;
  controls();
  put(FileText, L"Loading…");
  auto url = field(config, "url"), token = field(config, "auth_token");
  thread([=] {
    Result result;
    string error;
    try {
      result = files::run(loc, op, entry, name,
                          [&](string method, string path, Json body) {
                            return Request(url + path, token, method,
                                           body.is_null() ? "" : body.dump())
                                .read();
                          });
    } catch (const exception &e) {
      error = e.what();
    }
    post([gen, login, op, selection, error, result = move(result)]() mutable {
      if (gen != generation || login != account)
        return;
      busy = false;
      controls();
      if (!error.empty()) {
        put(FileText, wide(error));
        return;
      }
      if (op == Op::Preview) {
        put(FileText, wide(result.message));
        return;
      }
      contents = move(result);
      put(FilePath, (contents.location.local ? L"Local    " : L"CloudCLI    ") +
                        wide(contents.location.path));
      auto rows = ctl(FileRows);
      SendMessageW(rows, WM_SETREDRAW, FALSE, 0);
      SendMessageW(rows, LB_RESETCONTENT, 0, 0);
      for (auto &e : contents.entries) {
        auto title = wide(e.name) + (e.directory ? L"/" : L"");
        SendMessageW(rows, LB_ADDSTRING, 0, (LPARAM)title.c_str());
      }
      if (!contents.entries.empty())
        SendMessageW(rows, LB_SETCURSEL, selection.row(contents.entries), 0);
      SendMessageW(rows, WM_SETREDRAW, TRUE, 0);
      InvalidateRect(rows, nullptr, TRUE);
      describe();
    });
  }).detach();
}
void openItem() {
  if (busy)
    return;
  auto e = selected();
  if (e.name.empty())
    return;
  auto loc = contents.location;
  if (e.directory) {
    loc.path = join(loc, e.name);
    loadDir(loc);
  } else
    loadDir(loc, Op::Preview, e);
}
void command(int id) {
  if (id == FileTab) {
    filesVisible = !filesVisible;
    put(FileTab, filesVisible ? L"Files  ▼" : L"Files  ▲");
    showMode(Mode::Shell, 999);
    resetFiles();
    SetFocus(filesVisible ? ctl(FileRows) : term);
    return;
  }
  if (busy)
    return;
  auto loc = contents.location;
  auto e = selected();
  if (id == FileUp) {
    loc.path = parent(loc);
    loadDir(loc);
  } else if (id == FileCurrent)
    resetFiles();
  else if (id == FileReload) {
    if (loc.path.empty())
      resetFiles();
    else
      loadDir(loc);
  } else if (id == FileCopy) {
    copyText(wide(e.name.empty() ? loc.path : join(loc, e.name)));
    status("Path copied");
  } else if (id == FileDelete && !e.name.empty()) {
    auto gen = generation;
    if (MessageBoxW(mainWin, wide(prompt(loc, e)).c_str(), L"Delete",
                    MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES &&
        gen == generation)
      loadDir(loc, Op::Delete, e);
  } else if (id == FileRename || id == FileCreate || id == FolderCreate) {
    pending = id == FileRename   ? Op::Rename
              : id == FileCreate ? Op::File
                                 : Op::Folder;
    dialogGeneration = generation;
    put(PanelTitle, id == FileRename   ? L"Rename item"
                    : id == FileCreate ? L"New file"
                                       : L"New folder");
    put(Draft, id == FileRename ? wide(e.name) : L"");
    put(Apply, id == FileRename ? L"Rename" : L"Create");
    showMode(Mode::FileName, Draft);
  }
}
} // namespace filePanel
void resetFiles() {
  ++filePanel::generation;
  if (!filesVisible)
    return;
  filePanel::contents = {};
  SendMessageW(ctl(FileRows), LB_RESETCONTENT, 0, 0);
  files::Location loc;
  loc.local = providers::local();
  loc.path = loc.local ? utf(hermes::env(L"USERPROFILE").wstring()) : cloudPath;
  put(FilePath, (loc.local ? L"Local    " : L"CloudCLI    ") + wide(loc.path));
  filePanel::loadDir(loc);
}
