#include "../session_refresh.hpp"
#include "../window_size.hpp"
#include "../contrast.hpp"
#include "../logins.hpp"
#include "../shortcuts.hpp"
#include "terminal.hpp"
#include "../auth_refresh.hpp"
#include "update.hpp"
#include <commctrl.h>
enum Id {
  Hotkeys = 99,
  Brand = 100,
  New,
  Bash,
  Help,
  Settings,
  Login,
  Refresh,
  Hide,
  Reveal,
  Search,
  Sessions,
  Footer,
  Server,
  User,
  Password,
  Project,
  ProjectLabel,
  SaveProject,
  Submit,
  Cancel,
  Title,
  Hint,
  PanelTitle,
  List,
  Query,
  Apply,
  Close,
  FontPicker,
  ResetFont,
  Draft,
  Preview,
  Description,
  UpdateCheck,
  UpdateStartup,
  UpdateStatus,
  ReleasePage,
  InstallUpdate,
  CodexTab,
  HermesTab,
  FreebuffTab,
  CopilotTab,
  ClaudeTab,
  Accounts,
  Saved,
  Forget,
  Profiles,
  Local,
  Setup,
  DeviceCode,
  MinWindow,
  MaxWindow,
  CloseWindowId,
  FileTab, FileUp, FileCurrent, FileReload, FileCreate, FolderCreate,
  FileRename, FileCopy, FileDelete, FileRows, FilePath, FileText
};
enum class Mode { Shell, SignIn, Picker, Commands, Compose, Rename, FileName };
bool filesVisible=false;

Mode mode = Mode::Shell;
providers::Id loginPage = providers::Cloud;
map<int, HWND> widgets;
vector<HWND> temporary;
map<wstring, J> themes;
vector<J> sessions, visible;
vector<pair<string, string>> commands, results;
J skills = J::array();
string renameId;

bool hasHermes = false, hasClaude = false, hasFreebuff = false, hasCopilot = false;
vector<string> profileNames;
J saved;
bool authenticated = false, busy = false;
HBRUSH brush;
unique_ptr<Gdiplus::Bitmap> preview, bar, side;
int W, H;
int fileHeight(){return filesVisible?min(320,H/3):0;}
updates::State updateState;
#include "chrome.hpp"
HWND ctl(int id) { return widgets.at(id); }
wstring text(int id) {
  auto w = ctl(id);
  wstring s(GetWindowTextLengthW(w) + 1, 0);
  GetWindowTextW(w, s.data(), s.size());
  s.resize(wcslen(s.c_str()));
  return s;
}
void put(int id, wstring s) { SetWindowTextW(ctl(id), s.c_str()); }
void status(string s) {
  if (widgets.count(Footer) && s != activityText) {
    put(Footer, L"  " + wide(s));
    activityText = s;
  }
}
HWND add(int id, const wchar_t *kind, wstring name, DWORD flags = 0) {
  auto w = CreateWindowExW(0, kind, name.c_str(), WS_CHILD | flags, 0, 0, 10,
                           10, mainWin, (HMENU)(INT_PTR)id, nullptr, nullptr);
  check(w, "Cannot create control");
  widgets[id] = w;
  SendMessageW(w, WM_SETFONT, (WPARAM)uiFont, 0);
  return w;
}
void button(int id, wstring s) {
  add(id, L"BUTTON", s, BS_OWNERDRAW | WS_TABSTOP);
}
void edit(int id, int flags = 0) {
  add(id, L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL | flags);
}
void list(int id) {
  add(id, L"LISTBOX", L"",
      WS_TABSTOP | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL);
}
void place(int id, int x, int y, int w, int h) {
  auto win = ctl(id);
  SetWindowPos(win, nullptr, x, y, w, h,
               SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}
void layout(bool switching = false) {
  if (!term)
    return;
  RECT r;
  GetClientRect(mainWin, &r);
  W = r.right;
  H = r.bottom;
  if (!W || !H)
    return;
  if (switching)
    for (auto [id, w] : widgets)
      ShowWindow(w, SW_HIDE);
  place(MinWindow, W - 110, 10, 30, 28);
  place(MaxWindow, W - 76, 10, 30, 28);
  place(CloseWindowId, W - 42, 10, 30, 28);
  if (mode == Mode::SignIn) {
    int x = W / 2 - 215, y = max(102, H / 2 - 168);
    vector<int> tabs{CodexTab};
    if (hasHermes) tabs.push_back(HermesTab);
    if (hasFreebuff) tabs.push_back(FreebuffTab);
    if (hasClaude) tabs.push_back(ClaudeTab);
    if (hasCopilot) tabs.push_back(CopilotTab);
    int width = min(145, 435 / int(tabs.size()));
    int tabX = (W - int(tabs.size()) * width) / 2;
    for (auto id : tabs) {
      place(id, tabX, y - 86, width - 5, 34);
      tabX += width;
    }
    place(Title, x, y, 430, 38);
    if (loginPage == providers::Cloud) {
      place(Saved, x, y - 38, 302, 240);
      place(Forget, x + 308, y - 38, 122, 32);
      for (int i = 0; i < 3; ++i) {
        place(300 + i, x, y + 48 + i * 70, 430, 22);
        place(Server + i, x, y + 71 + i * 70, 430, 31);
      }
      place(Hint, x, y + 260, 430, 58);
      place(Submit, x + 266, y + 322, 164, 35);
    } else {
      if (loginPage == providers::Hermes)
        place(Profiles, x, y + 52, 430, 220);
      place(Hint, x, y + 106, 430, 85);
      place(Local, x, y + 205, 210, 38);
      place(Setup, x + 219, y + 205, 211, 38);
      if (loginPage == providers::Copilot) place(DeviceCode, x + 219, y + 250, 211, 38);
    }
    if (authenticated || providers::local() || hermes::any())
      place(Cancel, x, y + 322, 112, 35);
  } else if (mode == Mode::Picker || mode == Mode::Commands) {
    bool pick = mode == Mode::Picker;
    int x = 32, y = 60;
    place(PanelTitle, x, 20, W - (pick ? 480 : 190), 30);
    if (pick) {
      place(Accounts, W - 435, 12, 154, 36);
      if (!providers::local())
        place(Login, W - 272, 12, 140, 36);
    }
    if (!pick)
      place(Query, x, y, W - 64, 34);
    place(List, x, pick ? y : y + 46, pick ? 240 : W - 64,
          H - (pick ? 155 : 230));
    if (pick) {
      place(Preview, 294, 60, W - 326, H - 346);
      place(Description, 294, H - 279, W - 326, 32);
      place(FontPicker, 294, H - 244, 158, 34);
      place(ResetFont, 465, H - 244, 165, 34);
      place(ProjectLabel, 294, H - 200, 168, 34);
      place(Project, 466, H - 200, W - 600, 34);
      place(SaveProject, W - 124, H - 200, 92, 34);
      place(UpdateCheck, 294, H - 154, 200, 34);
      place(UpdateStartup, 506, H - 154, 280, 34);
      place(UpdateStatus, 294, H - 111, W - 326, 46);
      if (updateState.result.newer) {
        place(ReleasePage, 294, H - 60, 165, 36);
        place(InstallUpdate, 469, H - 60, 132, 36);
      }
    }
    place(Apply, W - 192, H - 60, 160, 36);
    place(Close, 32, H - 60, 110, 36);
  } else if (mode == Mode::Compose || mode == Mode::Rename || mode == Mode::FileName) {
    place(PanelTitle, 60, H / 2 - 82, W - 120, 32);
    place(Draft, 60, H / 2 - 35, W - 120, 38);
    place(Apply, W - 240, H / 2 + 23, 180, 36);
    place(Close, 60, H / 2 + 23, 100, 36);
  } else {
    bool show = config.value("show_sessions", true);
    int x = show ? 285 : 22;
    place(Hotkeys, 10, 11, 26, 26);
    place(Brand, 39, 10, 148, 30);
    place(CodexTab, 190, 7, 78, 34);
    int tabX = 269;
    if (hasHermes) {
      place(HermesTab, tabX, 7, 83, 34);
      tabX += 84;
    }
    if (hasFreebuff) {
      place(FreebuffTab, tabX, 7, 90, 34);
      tabX += 91;
    }
    if (hasClaude) {
      place(ClaudeTab, tabX, 7, 82, 34);
      tabX += 83;
    }
    if (hasCopilot)
      place(CopilotTab, tabX, 7, 89, 34);
    put(Help, W < (hasClaude ? 1240 : 1040) ? L"Tools" : L"Commands && Skills");
    int right = W - 124;
    for (auto [id, size] : vector<pair<int, int>>{{Settings, 100},
                                                  {Help, W < (hasClaude ? 1240 : 1040) ? 86 : 165},
                                                  {Bash, 72},
                                                  {New, 109}}) {
      if (id == Bash && providers::local())
        continue;
      right -= size;
      place(id, right, 7, size, 34);
      right -= 6;
    }
    if (show) {
      int pad = themeName == L"Acid Burn" ? acid::railWidth : 10;
      place(Refresh, pad, 58, 183 - 2 * pad, 32);
      place(Hide, 191 - pad, 58, 94, 32);
      place(Search, pad, 100, 285 - 2 * pad, 30);
      place(Sessions, pad, 140, 285 - 2 * pad, H - 168);
    } else
      place(Reveal, 0, H / 2 - 26, 21, 52);
    int dx = themeName == L"Acid Burn" ? acid::side : 0;
    int dy = dx ? acid::cap : 0;
    place(999, x + dx, 48 + dy, W - x - 2 * dx, H - 75 - 2 * dy - fileHeight());
    if(filesVisible){
      int y=H-26-fileHeight(),width=W-x;
      place(FilePath,x+4,y,width-8,22);
      int pos=x, step=min(105,(width-24)/8);
      for(int i=FileUp;i<=FileDelete;++i){
        if(i==FileCreate || i==FileRename) pos+=8;
        if(i==FileDelete) pos=W-step;
        place(i,pos,y+23,step-2,26);
        pos+=step;
      }
      place(FileRows,x,y+52,width*2/5,fileHeight()-54);
      place(FileText,x+width*2/5+5,y+52,width-width*2/5-6,fileHeight()-54);
    }
    place(FileTab,x,H-26,90,26);
    place(Footer, x+92, H - 26, W - x-92, 26);
  }
  RedrawWindow(mainWin, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}
void showMode(Mode next, int focus) {
  mode = next;
  layout(true);
  SetFocus(ctl(focus));
}
#include "file_panel.hpp"
unique_ptr<Gdiplus::Bitmap> imageFor(wstring name) {
  auto path = root / L"themes" / (name + L".png");
  if (name.ends_with(L".screen") && !fs::exists(path))
    path.replace_extension(L".jpg");
  if (!fs::exists(path))
    return {};
  auto pic = make_unique<Gdiplus::Bitmap>(path.c_str());
  if (pic->GetLastStatus() != Gdiplus::Ok)
    return {};
  int contrast = theme.value("art_contrast", 100);
  if (contrast != 100 &&
      (name.ends_with(L".screen") || name.ends_with(L".sidebar"))) {
    Gdiplus::Rect area(0, 0, pic->GetWidth(), pic->GetHeight());
    Gdiplus::BitmapData bits{};
    if (pic->LockBits(&area,
                      Gdiplus::ImageLockModeRead | Gdiplus::ImageLockModeWrite,
                      PixelFormat32bppRGB, &bits) == Gdiplus::Ok) {
      adjustContrast(static_cast<unsigned char *>(bits.Scan0), bits.Width,
                     bits.Height, bits.Stride, contrast);
      pic->UnlockBits(&bits);
    }
  }
  return pic;
}
void imageDraw(HDC dc, Gdiplus::Bitmap *p, RECT r) {
  if (!p)
    return;
  Gdiplus::Graphics g(dc);
  g.DrawImage(p, (int)r.left, (int)r.top, int(r.right - r.left),
              int(r.bottom - r.top));
}
void applyTheme() {
  theme = themes.at(themeName);
  bg = color(field(theme, "background"));
  fg = color(field(theme, "foreground"));
  panel = color(field(theme, "panel"));
  accent = color(field(theme, "accent"));
  ink = GetRValue(panel) * 3 + GetGValue(panel) * 6 + GetBValue(panel) > 1470
            ? RGB(22, 23, 26)
            : fg;
  if (brush)
    DeleteObject(brush);
  brush = CreateSolidBrush(panel);
  string face = field(config, "font", field(theme, "font", "Consolas 12"));
  auto n = face.find_last_of(' ');
  int size = n == string::npos ? 12 : clamp(atoi(face.c_str() + n + 1), 8, 36);
  face = face.substr(0, n);
  bool bold = face.ends_with(" Bold");
  if (bold)
    face.resize(face.size() - 5);
  auto dc = GetDC(mainWin);
  int height = -MulDiv(size, GetDeviceCaps(dc, LOGPIXELSY), 72);
  auto create = [&](int weight) {
    return CreateFontW(height, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                       CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN,
                       wide(face).c_str());
  };
  if (normalFont)
    DeleteObject(normalFont);
  if (boldFont)
    DeleteObject(boldFont);
  normalFont = create(bold ? 700 : 400);
  boldFont = create(700);
  auto old = SelectObject(dc, normalFont);
  TEXTMETRICW metrics;
  GetTextMetricsW(dc, &metrics);
  cw = max(4, int(metrics.tmAveCharWidth));
  ch = max(8, int(metrics.tmHeight));
  SelectObject(dc, old);
  ReleaseDC(mainWin, dc);
  auto prev = uiFont;
  uiFont = CreateFontW(-clamp(theme.value("ui_size", 16), 14, 19), 0, 0, 0, 400,
                       0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                       wide(field(theme, "ui_font", "Segoe UI")).c_str());
  for (auto [id, w] : widgets)
    SendMessageW(w, WM_SETFONT, (WPARAM)uiFont, FALSE);
  if (prev)
    DeleteObject(prev);
  wallpaper = imageFor(themeName + L".screen");
  bar = imageFor(themeName + L".bar");
  side = imageFor(themeName + L".sidebar");
  applyPalette();
  resizeTerm();
  InvalidateRect(mainWin, nullptr, TRUE);
}
string title(const J &j) {
  auto s = field(j, "sessionTitle");
  return s.empty() ? field(j, "sessionId") : s;
}
void populate() {
  visible.clear();
  auto q = lower(utf(text(Search)));
  SendMessageW(ctl(Sessions), LB_RESETCONTENT, 0, 0);
  for (auto &j : sessions) {
    auto t = title(j);
    if (lower(t + " " + field(j, "projectDisplayName")).find(q) == string::npos)
      continue;
    visible.push_back(j);
    auto line = (j.value("pinned", false) ? L"★  " : L"  ") + wide(t);
    if (!providers::local() &&
        unread::marked(config, field(j, "sessionId"), field(j, "lastActivity")))
      line = L"* " + line;
    if (themeName == L"Acid Burn")
      line = (visible.size() < 10 ? L"0" : L"") + to_wstring(visible.size()) +
             line;
    SendMessageW(ctl(Sessions), LB_ADDSTRING, 0, (LPARAM)line.c_str());
  }
}
void viewSession(const string &id) {
  if (!unread::viewing(config, id))
    return;
  if (!id.empty()) {
    auto top = SendMessageW(ctl(Sessions), LB_GETTOPINDEX, 0, 0);
    auto selected = SendMessageW(ctl(Sessions), LB_GETCURSEL, 0, 0);
    populate();
    SendMessageW(ctl(Sessions), LB_SETCURSEL, selected, 0);
    SendMessageW(ctl(Sessions), LB_SETTOPINDEX, top, 0);
  }
  save();
}
const string base = "/api/providers/sessions/";
void pollRenewals() {
  static authRefresh::Schedule renewals;
  set<authRefresh::Key> open;
  if (authenticated) open.emplace(field(config, "url"), field(config, "username"));
  renewals.poll(config, open, time(nullptr), [](authRefresh::Login login) {
    thread([login] {
      string token;
      try {
        token = field(Request(login.key.first + authRefresh::endpoint, login.token,
                              "POST", "{}").read(), "token");
      } catch (const exception &) {}
      post([login, token] {
        renewals.finish(config, login, token, time(nullptr), save);
      });
    }).detach();
  });
}

void refresh(bool automatic = false) {
  auto load = sessionRefresh::begin([automatic](vector<J> next) {
    if (!providers::local() && unread::initialize(config)) save();
    if (automatic && next == sessions) return;
    auto list = ctl(Sessions);
    auto top = SendMessageW(list, LB_GETTOPINDEX, 0, 0);
    auto index = SendMessageW(list, LB_GETCURSEL, 0, 0);
    auto selected = index >= 0 && size_t(index) < visible.size()
        ? field(visible[index], "sessionId") : string{};
    sessions = move(next);
    populate();
    for (size_t i = 0; i < visible.size(); ++i)
      if (!selected.empty() && field(visible[i], "sessionId") == selected) {
        SendMessageW(list, LB_SETCURSEL, i, 0);
        break;
      }
    SendMessageW(list, LB_SETTOPINDEX, top, 0);
  });
  if (providers::local()) {
    auto read = [claude = providers::claude(), github = providers::copilot(), freebuffAgent = providers::freebuff(), profile = hermes::profile] {
      if (claude) return claudeData::sessions(hermes::claudeRoot());
      return freebuffAgent ? hermes::freebuffSessions() : hermes::sessions(github, profile);
    };
    if (automatic || providers::claude()) load->local(read, post);
    else load->publish(read());
    return;
  }
  load->cloud([automatic](string path, sessionRefresh::Reply reply) {
    api(base + path, move(reply), "GET", nullptr,
        [automatic](string error) { if (!automatic) status(error); });
  });
}
void pollSessions() {
  if (mode == Mode::Shell && !IsIconic(mainWin) && IsWindowVisible(ctl(Sessions)) &&
      (providers::local() || authenticated) && sessionRefresh::pending.expired())
    refresh(true);
}
bool replaceLocal(providers::Id target = providers::current) {
  return !hermes::running(target) ||
         MessageBoxW(
             mainWin,
             L"Replace the running terminal? This can interrupt a task.",
             target == providers::Copilot ? L"Copilot" : target == providers::Claude ? L"Claude" : target == providers::Freebuff ? L"Freebuff" : L"Hermes",
             MB_YESNO | MB_DEFBUTTON2) == IDYES;
}
unsigned long openRequest = 0;
void openId(string id) {
  auto request = ++openRequest;
  if (providers::local()) {
    openLocal(id);
    return;
  }
  if (focusCloudSession(id)) return;
  status("OPENING SESSION");
  api(base + escape(id), [id, request](J j) {
    if (request == openRequest && !providers::local())
      openShell(false, id, j.at("project").at("path"));
  });
}
void sessionMenu(POINT pt) {
  ScreenToClient(ctl(Sessions), &pt);
  auto ix =
      SendMessageW(ctl(Sessions), LB_ITEMFROMPOINT, 0, MAKELPARAM(pt.x, pt.y));
  if (ix >= visible.size())
    return;
  SendMessageW(ctl(Sessions), LB_SETCURSEL, ix, 0);
  auto j = visible[ix];
  auto sid = field(j, "sessionId"), path = base + escape(sid);
  bool pinned = j.value("pinned", false);
  HMENU m = CreatePopupMenu();
  if (providers::local()) {
    AppendMenuW(m, MF_STRING, 1,
                providers::copilot() ? L"Resume in Copilot"
                : providers::claude() ? L"Resume in Claude"
                : providers::freebuff() ? L"Resume in Freebuff"
                                        : L"Resume in Hermes");
    AppendMenuW(m, MF_STRING, 2,
                providers::copilot() ? L"Copy Copilot session ID"
                : providers::claude() ? L"Copy Claude session ID"
                : providers::freebuff() ? L"Copy Freebuff session ID"
                                        : L"Copy Hermes session ID");
    ClientToScreen(ctl(Sessions), &pt);
    int choice =
        TrackPopupMenu(m, TPM_RETURNCMD, pt.x, pt.y, 0, mainWin, nullptr);
    DestroyMenu(m);
    if (choice == 1)
      openId(sid);
    if (choice == 2)
      copyText(wide(sid));
    return;
  }
  int n = 0;
  for (auto s :
       {pinned ? L"Unpin" : L"Pin to top", L"Rename", L"Copy Codex session ID",
        L"Fork session", L"Archive session", L"Delete session"})
    AppendMenuW(m, MF_STRING, ++n, s);
  ClientToScreen(ctl(Sessions), &pt);
  int id = TrackPopupMenu(m, TPM_RETURNCMD, pt.x, pt.y, 0, mainWin, nullptr);
  DestroyMenu(m);
  auto reload = [](J) { refresh(); };
  if (id == 1)
    api(path + "/pin", reload, "PUT", {{"isPinned", !pinned}});
  if (id == 2) {
    renameId = sid;
    put(PanelTitle, L"Rename session");
    put(Draft, wide(title(j)));
    put(Apply, L"Rename");
    showMode(Mode::Rename, Draft);
  }
  if (id == 3)
    api(path + "/provider-id", [](J j) {
      copyText(wide(field(j, "sessionId")));
      status("Session ID copied");
    });
  if (id == 4)
    api(
        path + "/fork",
        [](J j) {
          refresh();
          openId(j.at("sessionId"));
        },
        "POST", J::object());
  if (id >= 5 &&
      MessageBoxW(mainWin,
                  ((id == 6 ? L"Permanently delete " : L"Archive ") +
                   wide(title(j)) + L"?")
                      .c_str(),
                  L"NeuralDeck",
                  MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES)
    api(path + (id == 6 ? "?force=true" : "?force=false"), reload, "DELETE");
}
void renderUpdates() {
  put(Settings, updateState.result.newer ? L"Settings ↑" : L"Settings");
  put(UpdateStatus, wide(updateState.label()));
  put(UpdateStartup, updates::enabled(config) ? L"Check on startup: On"
                                              : L"Check on startup: Off");
  put(UpdateCheck,
      updateState.checking ? L"Checking..." : L"Check for updates");
  EnableWindow(ctl(UpdateCheck), !updateState.busy());
  EnableWindow(ctl(InstallUpdate), !updateState.busy());
  if (mode == Mode::Picker) {
    if (updateState.result.newer) {
      place(ReleasePage, 294, H - 60, 165, 36);
      place(InstallUpdate, 469, H - 60, 132, 36);
    } else {
      ShowWindow(ctl(ReleasePage), SW_HIDE);
      ShowWindow(ctl(InstallUpdate), SW_HIDE);
    }
  }
}

void installUpdate() {
  if (updateState.busy() || !updateState.result.newer)
    return;
  updateState.installing = true;
  renderUpdates();
  thread([release = updateState.result] {
    shared_ptr<updates::Stage> stage;
    string error;
    try {
      stage = updates::prepare(release);
    } catch (const fs::filesystem_error &) {
      error = "Check permissions and disk space.";
    } catch (const exception &e) {
      error = e.what();
    }
    post([stage, error] {
      try {
        if (stage) stage->install();
        updateState.finish(error);
      } catch (...) {
        updateState.finish("Cannot replace app. Close other copies and retry.");
      }
      renderUpdates();
    });
  }).detach();
}

void checkUpdates() {
  if (updateState.busy())
    return;
  updateState.checking = true;
  renderUpdates();
  thread([] {
    updates::Result result;
    try {
      result = updates::evaluate(Request(updates::api, "", "GET").read());
    } catch (const exception &) {
      // Never surface transport details or remote error text in Settings.
    }
    post([result] {
      updateState.result = result;
      updateState.checking = false;
      renderUpdates();
    });
  }).detach();
}

void loadSkills() {
  auto path = field(config, "project");
  skills = J::array();
  string url = "/api/providers/codex/skills";
  if (!path.empty())
    url += "?workspacePath=" + escape(path);
  api(url, [path](J d) {
    if (field(config, "project") == path)
      skills = d.at("skills");
  });
}

void changeTab(providers::Id target) {
  ++openRequest;
  if (target != providers::current) {
    if (!providers::local())
      viewSession({});
    exchangeScreens(providers::current);
    exchangeScreens(target);
    ++pasteGeneration;
    providers::current = target;
    resetFiles();
    if (target == providers::Cloud)
      viewSession(cloudId);
  }
  sessionRefresh::pending.reset();
  sessions.clear();
  put(Search, L"");
  populate();
  put(New, L"New " + wide(providers::name()));
  put(CopilotTab, L"Copilot");
  showMode(Mode::Shell, 999);
  applyPalette();
  status(!providers::local()    ? cloudLabel
         : !hermes::running()   ? "Terminal exited · start a new session"
         : providers::copilot() ? "LOCAL COPILOT"
         : providers::claude() ? "LOCAL CLAUDE"
         : providers::freebuff() ? "LOCAL FREEBUFF"
                                 : "LOCAL HERMES · " + hermes::profile);
}
void connected() {
  static bool firstConnection = true;
  if (firstConnection && updates::enabled(config))
    checkUpdates();
  firstConnection = false;
  authenticated = true;
  busy = false;
  EnableWindow(ctl(Submit), true);
  put(Password, L"");
  cloudId.clear();
  changeTab(providers::Cloud);
  refresh();
  loadSkills();
  openShell(true);
}
int savedIndex() {
  return int(SendMessageW(ctl(Saved), CB_GETCURSEL, 0, 0)) - 1;
}
void selectLogin() {
  int i = savedIndex();
  bool known = i >= 0 && i < int(saved.size());
  put(Server, known ? wide(field(saved[i], "url")) : L"");
  put(User, known ? wide(field(saved[i], "username")) : L"");
  put(Password, L"");
  EnableWindow(ctl(Forget),
               known && (i > 0 || field(config, "auth_token").empty()));
  put(Hint, known ? L"Leave the password blank to use this login. Signing in "
                    L"replaces the CloudCLI terminal."
                  : L"Enter your CloudCLI account details.");
}
void login(providers::Id page = providers::Cloud) {
  if (busy)
    return;
  loginPage = page;
  put(Password, L"");
  if (page == providers::Claude) {
    put(Title, L"Claude Code");
    put(Hint, L"Claude Code manages your account. After browser sign-in, choose New Claude.");
    put(Local, L"Open Claude");
    put(Setup, L"Sign in with Claude");
    showMode(Mode::SignIn, Local);
    return;
  }
  if (page == providers::Freebuff) {
    put(Title, L"Freebuff  /  Local CLI");
    put(Hint, L"Freebuff manages its own account and model provider. Sign "
              L"in opens the Freebuff CLI login.");
    put(Local, L"Open Freebuff");
    put(Setup, L"Sign in with Freebuff");
    showMode(Mode::SignIn, Local);
    return;
  }
  if (page == providers::Copilot) {
    put(Title, L"GitHub Copilot CLI");
    put(Hint, L"After GitHub sign-in, choose New Copilot. In "
              L"Copilot, /user switches accounts and /logout signs out.");
    put(Local, L"Use current account");
    put(Setup, L"Sign in with browser");
    showMode(Mode::SignIn, Local);
    return;
  }
  if (page == providers::Cloud) {
    put(Title, L"Codex  /  CloudCLI sign in");
    saved = logins::list(config);
    SendMessageW(ctl(Saved), CB_RESETCONTENT, 0, 0);
    SendMessageW(ctl(Saved), CB_ADDSTRING, 0, (LPARAM)L"New CloudCLI login");
    for (auto &j : saved) {
      auto name = wide(field(j, "username") + " · " + field(j, "url"));
      SendMessageW(ctl(Saved), CB_ADDSTRING, 0, (LPARAM)name.c_str());
    }
    SendMessageW(ctl(Saved), CB_SETCURSEL, saved.empty() ? 0 : 1, 0);
    selectLogin();
  } else {
    put(Title, L"Hermes  /  Local profile");
    put(Hint, L"Hermes manages each profile's provider and credentials. Sign "
              L"in to choose a model provider for this profile.");
    put(Local, L"Use profile");
    put(Setup, L"Sign in with Hermes");
    SendMessageW(ctl(Profiles), CB_RESETCONTENT, 0, 0);
    profileNames = hermes::profiles();
    for (auto &name : profileNames) {
      auto line = L"Hermes · " + wide(name);
      auto ix =
          SendMessageW(ctl(Profiles), CB_ADDSTRING, 0, (LPARAM)line.c_str());
      if (name == hermes::profile)
        SendMessageW(ctl(Profiles), CB_SETCURSEL, ix, 0);
    }
    showMode(Mode::SignIn, Profiles);
    return;
  }
  if (saved.empty()) {
    put(Server, wide(field(config, "url")));
    put(User, wide(field(config, "username")));
    put(Password, L"");
  }
  showMode(Mode::SignIn, text(Server).empty() ? Server
                         : text(User).empty() ? User
                                              : Password);
}
void submit() {
  if (busy)
    return;
  string url = utf(text(Server)), user = utf(text(User)),
         pw = utf(text(Password));
  while (url.ends_with('/'))
    url.pop_back();
  int i = savedIndex();
  string savedToken;
  if (i >= 0 && i < int(saved.size()) && pw.empty() &&
      logins::matches(saved[i], url, user))
    savedToken = field(saved[i], "auth_token");
  if (url.empty() || url.find_first_of("?#") != string::npos || user.empty() ||
      (pw.empty() && savedToken.empty())) {
    put(Hint, L"Enter a server URL, username and password.");
    return;
  }
  busy = true;
  put(Password, L"");
  put(Hint, L"Signing in…");
  EnableWindow(ctl(Submit), FALSE);
  auto gen = ++account;
  thread([=] {
    try {
      auto r =
          !savedToken.empty()
              ? Request(url + "/api/auth/refresh", savedToken, "POST", "{}")
                    .read()
              : Request(url + "/api/auth/login", "", "POST",
                        J{{"username", user}, {"password", pw}}.dump())
                    .read();
      auto token = field(r, "token");
      if (token.empty())
        throw runtime_error("No login token from CloudCLI");
      post([=] {
        if (gen != account)
          return;
        busy = false;
        EnableWindow(ctl(Submit), true);
        auto old = config;
        config = logins::activate(old, url, user, token);
        try {
          save();
        } catch (const exception &e) {
          config = old;
          put(Hint, wide(e.what()));
          return;
        }
        unread::active.clear();
        connected();
      });
    } catch (const exception &e) {
      post([gen, why = string(e.what())] {
        if (gen == account) {
          busy = false;
          EnableWindow(ctl(Submit), true);
          put(Hint, wide(why));
          SetFocus(ctl(Password));
        }
      });
    }
  }).detach();
}
void filter() {
  auto q = lower(utf(text(Query)));
  results.clear();
  SendMessageW(ctl(List), LB_RESETCONTENT, 0, 0);
  for (auto &p : commands)
    if (lower(p.first + " " + p.second).find(q) != string::npos) {
      results.push_back(p);
      auto label = wide(p.first + "   " + p.second);
      SendMessageW(ctl(List), LB_ADDSTRING, 0, (LPARAM)label.c_str());
    }
  SendMessageW(ctl(List), LB_SETCURSEL, 0, 0);
}
void display() {
  int i = SendMessageW(ctl(List), LB_GETCURSEL, 0, 0);
  if (i < 0 || i >= themes.size())
    return;
  auto &p = *next(themes.begin(), i);
  preview = imageFor(p.first);
  put(Description, p.first + L"    /    " +
                       wide(field(config, "font", field(p.second, "font"))));
  InvalidateRect(ctl(Preview), nullptr, TRUE);
}
void picker() {
  put(PanelTitle, L"Settings");
  put(Accounts, providers::copilot() ? L"GitHub account"
                : providers::claude() ? L"Claude account"
                : providers::freebuff() ? L"Freebuff account"
                : providers::local() ? L"Hermes profile"
                                     : L"Saved logins");
  put(Login, authenticated ? L"Sign out" : L"Sign in");
  put(Project, wide(field(config, "project")));
  put(Apply, L"Apply theme");
  SendMessageW(ctl(List), LB_RESETCONTENT, 0, 0);
  for (auto &[name, t] : themes)
    SendMessageW(ctl(List), LB_ADDSTRING, 0, (LPARAM)name.c_str());
  SendMessageW(ctl(List), LB_SETCURSEL,
               distance(themes.begin(), themes.find(themeName)), 0);
  showMode(Mode::Picker, List);
  display();
}
void help() {
  commands.clear();
  if (providers::local()) {
    for (bool skill : {false, true})
      for (auto &j : providers::copilot() ? providers::commands(skill)
                      : providers::claude() ? claudeData::commands(skill)
                      : providers::freebuff() ? freebuffData::commands(skill)
                                              : hermes::commands(skill))
        commands.emplace_back(j[0], j[1]);
  } else {
    for (auto &j : J::parse(suggestions))
      commands.emplace_back(j[0], j[1]);
    for (auto &j : skills)
      commands.emplace_back("$" + field(j, "name"), field(j, "description"));
  }
  put(PanelTitle, providers::copilot() ? L"Copilot commands and skills"
                  : providers::claude() ? L"Claude commands and skills"
                  : providers::freebuff() ? L"Freebuff commands and skills"
                  : providers::local() ? L"Hermes commands and skills"
                                       : L"Commands and skills");
  put(Apply, L"Insert");
  put(Query, L"");
  filter();
  showMode(Mode::Commands, Query);
}
void action(int id) {
  if(id>=FileTab && id<=FileDelete)return filePanel::command(id);
  switch (id) {
  case MinWindow:
    ShowWindow(mainWin, SW_MINIMIZE);
    break;
  case MaxWindow:
    ShowWindow(mainWin, IsZoomed(mainWin) ? SW_RESTORE : SW_MAXIMIZE);
    break;
  case CloseWindowId:
    PostMessageW(mainWin, WM_CLOSE, 0, 0);
    break;
  case Accounts:
    login(providers::current);
    break;
  case Forget: {
    if (busy)
      break;
    int index = savedIndex() - (field(config, "auth_token").empty() ? 0 : 1);
    if (index < 0)
      break;
    auto old = config;
    config.at("saved_logins").erase(size_t(index));
    try {
      save();
    } catch (...) {
      config = old;
      throw;
    }
    login();
    break;
  }
  case CodexTab:
    if (mode == Mode::SignIn || !providers::local() || !authenticated) {
      login();
      break;
    }
    changeTab(providers::Cloud);
    refresh();
    loadSkills();
    if (!vt)
      openShell(true);
    break;
  case CopilotTab: {
    if (busy || !hasCopilot)
      break;
    if (mode == Mode::SignIn || providers::copilot()) {
      login(providers::Copilot);
      break;
    }
    put(Password, L"");
    changeTab(providers::Copilot);
    if (!vt || !hermes::running())
      openLocal();
    refresh();
    break;
  }
  case ClaudeTab:
    if (!hasClaude) {
      status("Claude CLI not found");
      break;
    }
    if (mode == Mode::SignIn || providers::current == providers::Claude) {
      login(providers::Claude);
      break;
    }
    changeTab(providers::Claude);
    if (!vt)
      openLocal();
    refresh();
    break;
  case FreebuffTab:
    if (!hasFreebuff) {
      status("Freebuff CLI not found");
      break;
    }
    if (mode == Mode::SignIn || providers::current == providers::Freebuff) {
      login(providers::Freebuff);
      break;
    }
    changeTab(providers::Freebuff);
    if (!vt)
      openLocal();
    refresh();
    break;
  case HermesTab:
    if (!hasHermes) {
      status("Hermes CLI not found");
      break;
    }
    if (mode == Mode::SignIn || providers::current == providers::Hermes) {
      login(providers::Hermes);
      SetFocus(ctl(Profiles));
      break;
    }
    changeTab(providers::Hermes);
    if (!vt)
      openLocal();
    refresh();
    break;
  case DeviceCode:
  case Setup:
  case Local: {
    if (busy)
      break;
    if (loginPage == providers::Copilot) {
      if (id != Local && !replaceLocal(providers::Copilot))
        break;
      changeTab(providers::Copilot);
      if (id != Local || !hermes::running()) {
        providers::deviceCode = id == DeviceCode;
        openLocal("", id != Local);
      }
      refresh();
      break;
    }
    if (loginPage == providers::Freebuff || loginPage == providers::Claude) {
      if (id != Local && !replaceLocal(loginPage))
        break;
      changeTab(loginPage);
      if (id != Local || !hermes::running())
        openLocal("", id != Local);
      refresh();
      break;
    }
    auto &names = profileNames;
    int i = SendMessageW(ctl(Profiles), CB_GETCURSEL, 0, 0);
    if (i < 0 || i >= int(names.size()))
      break;
    bool replace = id == Setup || !hermes::running(providers::Hermes) ||
                   hermes::profile != names[i];
    if (replace && !replaceLocal(providers::Hermes))
      break;
    put(Password, L"");
    hermes::profile = names[i];
    changeTab(providers::Hermes);
    if (replace)
      openLocal("", id == Setup);
    refresh();
    break;
  }
  case New:
    if (providers::local()) {
      if (replaceLocal())
        openLocal();
    } else
      openShell();
    break;
  case Bash:
    openShell(true);
    break;
  case Hotkeys: {
    wstring help = L"F8\t\tCycle terminals\r\n";
    for (auto [key, desc] : cloudcli::shortcuts) {
      if (string_view(key) == "F8") continue;
      help += wide(key) + (strlen(key) > 7 ? L"\t" : L"\t\t") + wide(desc) +
              L"\r\n";
    }
    MessageBoxW(mainWin, help.c_str(), L"NeuralDeck — Keyboard shortcuts",
                MB_OK);
    SetFocus(term);
    break;
  }
  case Help:
    help();
    break;
  case SaveProject: {
    auto path = utf(text(Project));
    if (!cloudcli::validDirectory(path)) {
      MessageBoxW(mainWin,
                  L"Use an absolute server path beginning with / or leave it "
                  L"blank for the server default.",
                  L"Starting directory", MB_ICONWARNING);
      SetFocus(ctl(Project));
      return;
    }
    auto previous = field(config, "project");
    if (previous == path)
      return;
    config["project"] = path;
    try {
      save();
    } catch (...) {
      config["project"] = previous;
      throw;
    }
    EnableWindow(ctl(SaveProject), FALSE);
    SetFocus(ctl(Project));
    loadSkills();
    break;
  }
  case UpdateCheck:
    checkUpdates();
    break;
  case InstallUpdate:
    installUpdate();
    break;
  case ReleasePage:
    if (updateState.result.newer)
      ShellExecuteW(mainWin, L"open", wide(updates::page).c_str(), nullptr,
                    nullptr, SW_SHOWNORMAL);
    break;
  case UpdateStartup: {
    auto old = config;
    config[updates::preference] = !updates::enabled(config);
    try {
      save();
    } catch (const exception &e) {
      config = old;
      MessageBoxW(mainWin, wide(e.what()).c_str(), L"Cannot save preference",
                  MB_ICONERROR);
    }
    renderUpdates();
    break;
  }
  case Settings:
    picker();
    break;
  case Login:
    if (providers::local()) {
      login(providers::current);
      break;
    }
    if (authenticated) {
      if (MessageBoxW(mainWin,
                      L"Disconnect this client and clear the saved login?",
                      L"Sign out", MB_YESNO | MB_DEFBUTTON2) != IDYES)
        break;
      auto old = config;
      config = logins::signOut(old);
      try {
        save();
      } catch (const exception &e) {
        config = old;
        MessageBoxW(mainWin, wide(e.what()).c_str(), L"Sign out failed",
                    MB_ICONERROR);
        break;
      }
      ++account;
      authenticated = false;
      unread::active.clear();
      if (active) {
        active->stop();
        active.reset();
      }
      cloudId.clear();
      cloudPath.clear();
      filesVisible=false;
      put(FileTab,L"Files  ▲");
      filePanel::contents={};
      cloudLabel.clear();
      if (providers::local())
        exchangeScreens(providers::Cloud);
      sessions.clear();
      visible.clear();
      commands.clear();
      results.clear();
      skills = J::array();
      renameId.clear();
      put(Search, L"");
      put(Query, L"");
      put(Draft, L"");
      populate();
      saved = J::array();
      SendMessageW(ctl(Saved), CB_RESETCONTENT, 0, 0);
      history.clear();
      if (vt) {
        vterm_free(vt);
        vt = nullptr;
        screen = nullptr;
      }
      if (providers::local()) {
        exchangeScreens(providers::Cloud);
        changeTab(providers::current);
        refresh();
        break;
      }
      status("");
    }
    login();
    break;
  case Submit:
    submit();
    break;
  case Cancel:
    ++account;
    busy = false;
    EnableWindow(ctl(Submit), TRUE);
    put(Password, L"");
    if (!authenticated && hermes::any()) {
      changeTab(providers::local()                     ? providers::current
                : hermes::running(providers::Hermes)   ? providers::Hermes
                : hermes::running(providers::Claude) ? providers::Claude
                : hermes::running(providers::Freebuff) ? providers::Freebuff
                                                       : providers::Copilot);
      refresh();
      break;
    }
    put(CopilotTab, L"Copilot");
    [[fallthrough]];
  case Close:
    showMode(Mode::Shell, 999);
    break;
  case Refresh:
    refresh();
    break;
  case Hide:
  case Reveal:
    config["show_sessions"] = id == Reveal;
    showMode(Mode::Shell, 999);
    if (id == Reveal) pollSessions();
    save();
    break;
  case FontPicker:
  case ResetFont: {
    if (id == ResetFont)
      config.erase("font");
    else {
      LOGFONTW lf{};
      GetObjectW(normalFont, sizeof(lf), &lf);
      CHOOSEFONTW f{};
      f.lStructSize = sizeof(f);
      f.hwndOwner = mainWin;
      f.lpLogFont = &lf;
      f.Flags = CF_SCREENFONTS | CF_FIXEDPITCHONLY | CF_INITTOLOGFONTSTRUCT |
                CF_LIMITSIZE;
      f.nSizeMin = 8;
      f.nSizeMax = 36;
      if (!ChooseFontW(&f))
        return;
      config["font"] = utf(lf.lfFaceName) +
                       (lf.lfWeight >= 700 ? " Bold " : " ") +
                       to_string(f.iPointSize / 10);
    }
    applyTheme();
    save();
    display();
    break;
  }
  case Apply: {
    int i = SendMessageW(ctl(List), LB_GETCURSEL, 0, 0);
    if (mode == Mode::Picker && i >= 0 && i < themes.size()) {
      themeName = next(themes.begin(), i)->first;
      config["theme"] = lower(utf(themeName));
      applyTheme();
      populate();
      save();
    } else if (mode == Mode::Commands && i >= 0 && i < results.size()) {
      auto cmd = results[i].first;
      if (!cmd.starts_with('/') && !cmd.starts_with('$'))
        return;
      paste(cmd.substr(0, cmd.find(' ')) + " ");
    } else if (mode == Mode::Compose)
      paste(utf(text(Draft)));
    else if (mode==Mode::FileName && filePanel::dialogGeneration==filePanel::generation)
      filePanel::loadDir(filePanel::contents.location,filePanel::pending,filePanel::selected(),utf(text(Draft)));
    else if (mode == Mode::Rename && !text(Draft).empty())
      api(base + escape(renameId), [](J) { refresh(); }, "PUT",
          {{"summary", utf(text(Draft))}});
    showMode(Mode::Shell, 999);
    break;
  }
  }
}
void initialize() {
  add(Brand, L"STATIC", L"  NEURALDECK", SS_CENTERIMAGE);
  button(Hotkeys, L"?");
  button(MinWindow, L"Minimize");
  button(MaxWindow, L"Maximize or restore");
  button(CloseWindowId, L"Close");
  hasCopilot = !hermes::copilotExe().empty();
  button(CopilotTab, L"Copilot");
  hasHermes = !hermes::executable().empty();
  hasClaude = !hermes::claudeExe().empty();
  button(ClaudeTab, L"Claude");
  hasFreebuff = !hermes::freebuffExe().empty();
  hermes::profile = hermes::initialProfile();
  button(CodexTab, L"Codex");
  button(HermesTab, L"Hermes");
  button(FreebuffTab, L"Freebuff");
  button(Accounts, L"Saved logins");
  for (int id : {Saved, Profiles})
    add(id, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP);
  button(Forget, L"Forget");
  button(Local, L"Use Hermes");
  button(Setup, L"Set up login");
  button(DeviceCode, L"Use device code");
  button(New, L"New Codex");
  button(Bash, L"Bash");
  button(Help, L"Commands && Skills");
  button(Settings, L"Settings");
  button(Login, L"Sign in");
  button(Refresh, L"Refresh");
  button(Hide, L"Hide");
  button(Reveal, L"▶");
  edit(Search);
  list(Sessions);
  button(FileTab,L"Files  ▲");
  button(FileUp,L"Up");
  button(FileCurrent,L"Current");
  button(FileReload,L"Refresh");
  button(FileCreate,L"+ File");
  button(FolderCreate,L"+ Folder");
  button(FileRename,L"Rename");
  button(FileCopy,L"Copy path");
  button(FileDelete,L"Delete");
  list(FileRows);
  add(FilePath,L"STATIC",L"",SS_PATHELLIPSIS|SS_NOPREFIX);
  add(FileText,L"EDIT",L"",ES_MULTILINE|ES_READONLY|WS_VSCROLL);
  add(Footer, L"STATIC", L"", SS_CENTERIMAGE);
  add(Title, L"STATIC", L"> NEURALDECK    /    CloudCLI sign in",
      SS_CENTERIMAGE);
  int n = 0;
  for (auto name : {L"Server URL", L"Username", L"Password"})
    add(300 + n++, L"STATIC", name);
  edit(Server);
  edit(User);
  edit(Password, ES_PASSWORD);
  add(ProjectLabel, L"STATIC", L"Starting directory", SS_CENTERIMAGE);
  edit(Project);
  SendMessageW(ctl(Project), EM_SETCUEBANNER, TRUE, (LPARAM)L"Server default");
  button(SaveProject, L"Save");
  button(Submit, L"CloudCLI sign in");
  button(Cancel, L"Cancel");
  add(Hint, L"STATIC", L"");
  add(PanelTitle, L"STATIC", L"", SS_CENTERIMAGE);
  list(List);
  edit(Query);
  edit(Draft);
  button(Apply, L"Apply");
  button(Close, L"Cancel");
  button(FontPicker, L"Choose font");
  button(ResetFont, L"Use theme font");
  button(UpdateCheck, L"Check for updates");
  button(UpdateStartup, L"");
  add(UpdateStatus, L"STATIC", L"");
  button(ReleasePage, L"View release");
  button(InstallUpdate, L"Update");
  renderUpdates();
  add(Preview, L"STATIC", L"", SS_OWNERDRAW);
  add(Description, L"STATIC", L"", SS_CENTER);
  term = add(999, L"NeuralDeckTerminal", L"");
  applyTheme();
}
bool shortcut(MSG &m) {
  if (m.message != WM_KEYDOWN)
    return false;
  int k = m.wParam;
  if (mode != Mode::Shell) {
    if (k == VK_ESCAPE) {
      if (mode != Mode::SignIn)
        action(Close);
      else if (authenticated || providers::local() || hermes::any())
        action(Cancel);
      else
        PostMessageW(mainWin, WM_CLOSE, 0, 0);
      return true;
    }
    if (k == VK_RETURN && mode == Mode::SignIn) {
      int id = GetDlgCtrlID(GetFocus());
      if (id == Saved || id == Profiles) {
        if (SendMessageW(ctl(id), CB_GETDROPPEDSTATE, 0, 0))
          return false;
        action(id == Profiles ? Local : Submit);
        return true;
      }
      if (id == CodexTab || id == HermesTab || id == ClaudeTab || id == FreebuffTab || id == CopilotTab ||
          id == Local || id == DeviceCode || id == Setup || id == Forget || id == Cancel) {
        action(id);
        return true;
      }
    }
    if (k == VK_RETURN) {
      int id = GetDlgCtrlID(GetFocus());
      if (mode == Mode::Picker && (id == Project || id == SaveProject))
        action(SaveProject);
      else if (mode == Mode::Picker &&
               (id == Login || id == Accounts || id == UpdateCheck ||
                id == UpdateStartup || id == ReleasePage || id == InstallUpdate))
        action(id);
      else
        action(mode == Mode::SignIn ? Submit : Apply);
      return true;
    }
    if (k == VK_TAB) {
      SetFocus(
          GetNextDlgTabItem(mainWin, GetFocus(), GetKeyState(VK_SHIFT) < 0));
      return true;
    }
    return false;
  }
  // Handle copy before TranslateMessage can also generate a Ctrl+C interrupt.
  if (GetFocus() == term && GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_MENU) >= 0 &&
      ((k == 'C' && (anchor >= 0 || GetKeyState(VK_SHIFT) < 0)) ||
       (k == VK_INSERT && GetKeyState(VK_SHIFT) >= 0))) {
    if (anchor >= 0)
      copyText(rangeText(anchor, endSel));
    else
      status("Select text first");
    return true;
  }
  if(k==VK_F9){action(FileTab);return true;}
  if(GetFocus()==ctl(FileRows)){
    switch(k){
    case VK_RIGHT: case VK_RETURN: filePanel::openItem();return true;
    case VK_DELETE: action(FileDelete);return true;
    case VK_LEFT: case VK_BACK: if(IsWindowEnabled(ctl(FileUp)))action(FileUp);return true;
    case VK_F2: if(IsWindowEnabled(ctl(FileRename)))action(FileRename);return true;
    case VK_F5: action(FileReload);return true;
    case VK_ESCAPE: SetFocus(term);return true;
    case 'C': if(GetKeyState(VK_CONTROL)<0){action(FileCopy);return true;} break;
    }
  }
  switch (k) {
  case VK_F8: {
    auto next = providers::next(hasHermes, hasCopilot, false, hasFreebuff, hasClaude);
    if (next != providers::current)
      action(next == providers::Cloud    ? CodexTab
             : next == providers::Hermes ? HermesTab
             : next == providers::Claude ? ClaudeTab
             : next == providers::Freebuff ? FreebuffTab
                                         : CopilotTab);
  } break;
  case VK_F1:
    help();
    break;
  case VK_F2:
    if (!config.value("show_sessions", true))
      action(Reveal);
    SetFocus(ctl(Search));
    break;
  case VK_F3:
    SetFocus(term);
    break;
  case VK_F4:
    picker();
    break;
  case VK_F5:
    refresh();
    break;
  case VK_F6:
    picker();
    SetFocus(ctl(providers::local() ? Accounts : Login));
    break;
  case VK_F7:
    put(PanelTitle, L"Local draft    /    Enter pastes without submitting");
    put(Apply, L"Paste into terminal");
    put(Draft, L"");
    showMode(Mode::Compose, Draft);
    break;
  case VK_RETURN:
    if (GetFocus() == ctl(Sessions) || GetFocus() == ctl(Search)) {
      int i = SendMessageW(ctl(Sessions), LB_GETCURSEL, 0, 0);
      if (i < 0)
        i = 0;
      if (i < visible.size())
        openId(field(visible[i], "sessionId"));
      break;
    }
    [[fallthrough]];
  default:
    return false;
  }
  return true;
}
LRESULT CALLBACK windowProc(HWND w, UINT m, WPARAM k, LPARAM l) {
  try {
    switch (m) {
    case WM_NCCALCSIZE:
      if (k) {
        auto &rect = reinterpret_cast<NCCALCSIZE_PARAMS *>(l)->rgrc[0];
        if (IsZoomed(w)) {
          MONITORINFO mon{sizeof(MONITORINFO)};
          if (GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST),
                              &mon))
            rect = mon.rcWork;
        }
        return 0;
      }
      break;
    case WM_NCHITTEST:
      return hitTest(w, l);
    case WM_GETMINMAXINFO:
      ((MINMAXINFO *)l)->ptMinTrackSize = {hasClaude ? 1150 : hasCopilot ? 970 : 830, 550};
      return 0;
    case WM_SIZE:
      if (k != SIZE_MINIMIZED)
        layout();
      return 0;
    case WM_COMMAND: {
      int id = LOWORD(k), evt = HIWORD(k);
      if(id==FileRows && evt==LBN_DBLCLK)filePanel::openItem();
      else if(id==FileRows && evt==LBN_SELCHANGE)filePanel::describe();
      else if (id == Saved && evt == CBN_SELCHANGE)
        selectLogin();
      else if (id == Sessions && evt == LBN_SELCHANGE) {
        int i = SendMessageW(ctl(Sessions), LB_GETCURSEL, 0, 0);
        if (i >= 0 && i < visible.size())
          openId(field(visible[i], "sessionId"));
      } else if (id == Project && evt == EN_CHANGE)
        EnableWindow(ctl(SaveProject),
                     utf(text(Project)) != field(config, "project"));
      else if (id == Search && evt == EN_CHANGE)
        populate();
      else if (id == Query && evt == EN_CHANGE)
        filter();
      else if (id == List && evt == LBN_SELCHANGE && mode == Mode::Picker)
        display();
      else if (id == List && evt == LBN_DBLCLK)
        action(Apply);
      else if (evt == BN_CLICKED)
        action(id);
      return 0;
    }
    case WM_CONTEXTMENU:
      if ((HWND)k == ctl(Sessions)) {
        sessionMenu({short(LOWORD(l)), short(HIWORD(l))});
        return 0;
      }
      break;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLOREDIT: {
      if (!brush)
        break;
      SetBkColor((HDC)k, panel);
      SetTextColor((HDC)k, ink);
      return (LRESULT)brush;
    }
    case WM_ERASEBKGND:
      return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      auto dc = BeginPaint(w, &ps);
      RECT r;
      GetClientRect(w, &r);
      fill(dc, r, panel);
      if (mode == Mode::Shell) {
        if (config.value("show_sessions", true))
          imageDraw(dc, side.get(), {0, 48, 285, H});
        int x = config.value("show_sessions", true) ? 285 : 22;
        if (themeName == L"Acid Burn")
          acidTrim(dc, x, W - x, H - 75 - fileHeight());
        int width = min(460, W - 792);
        int left = 190 + (W - 792 - width) / 2;
        if (width > 0)
          imageDraw(dc, bar.get(), {left, 4, left + width, 40});
        fill(dc, {0, 46, W, 48}, accent);
      }
      EndPaint(w, &ps);
      return 0;
    }
    case WM_DRAWITEM: {
      auto &it = *(DRAWITEMSTRUCT *)l;
      auto r = it.rcItem;
      auto dc = it.hDC;
      if (it.CtlID >= MinWindow && it.CtlID <= CloseWindowId) {
        windowSymbol(it);
        return TRUE;
      }
      if (it.CtlID == Preview) {
        fill(dc, r, panel);
        if (preview) {
          double ratio = min(double(r.right) / preview->GetWidth(),
                             double(r.bottom) / preview->GetHeight());
          LONG width = LONG(preview->GetWidth() * ratio);
          LONG height = LONG(preview->GetHeight() * ratio);
          r.left = (r.right - width) / 2;
          r.top = (r.bottom - height) / 2;
          r.right = r.left + width;
          r.bottom = r.top + height;
          imageDraw(dc, preview.get(), r);
        }
        return TRUE;
      }
      bool selected = it.itemState & (ODS_SELECTED | ODS_FOCUS);
      if ((mode == Mode::Shell || mode == Mode::SignIn) &&
          (it.CtlID == CodexTab || it.CtlID == HermesTab ||
           it.CtlID == ClaudeTab || it.CtlID == FreebuffTab || it.CtlID == CopilotTab))
      {
        auto activeTab = mode == Mode::SignIn ? loginPage : providers::current;
        selected = it.CtlID == (activeTab == providers::Claude ? int(ClaudeTab) : CodexTab + int(activeTab));
      }
      fill(dc, r, accent);
      InflateRect(&r, -1, -1);
      if (!selected)
        fill(dc, r, bg);
      SetBkMode(dc, TRANSPARENT);
      SetTextColor(dc, selected ? bg : accent);
      auto s = text(it.CtlID);
      DrawTextW(dc, s.c_str(), -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
      return TRUE;
    }
    case WM_TIMER:
      if (k == 1) { pollRenewals(); pollSessions(); }
      return 0;
    case WM_APP + 1: {
      unique_ptr<Task> f((Task *)l);
      execute(*f);
      return 0;
    }
    case WM_CLOSE: {
      WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
      if (GetWindowPlacement(w, &placement)) {
        auto r = placement.rcNormalPosition;
        if (!IsIconic(w) && !IsZoomed(w))
          GetWindowRect(w, &r);
        WindowSize size{int(r.right - r.left), int(r.bottom - r.top),
                        IsZoomed(w) != 0 || (IsIconic(w) && (placement.flags & WPF_RESTORETOMAXIMIZED))};
        size.store(config);
        save();
      }
      break;
    }
    case WM_DESTROY:
      KillTimer(w, 1);
      sessionRefresh::pending.reset();
      PostQuitMessage(0);
      viewSession({});
      return 0;
    }
  } catch (const exception &e) {
    status(e.what());
  }
  return DefWindowProcW(w, m, k, l);
}
int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR args, int show) {
  try {
    ULONG_PTR tok;
    Gdiplus::GdiplusStartupInput start;
    Gdiplus::GdiplusStartup(&tok, &start, nullptr);
    wchar_t path[32768];
    GetModuleFileNameW(nullptr, path, 32768);
    root = fs::path(path).parent_path();
    // The previous executable stays locked until its process exits.
    DeleteFileW((root / L".neuraldeck-previous.exe").c_str());
    load();
    for (auto &f : fs::directory_iterator(root / L"themes/fonts"))
      if (f.path().extension() == L".ttf")
        AddFontResourceExW(f.path().c_str(), FR_PRIVATE, nullptr);
    for (auto &f : fs::directory_iterator(root / L"themes"))
      if (f.path().extension() == L".json") {
        auto j = readJson(f.path());
        if (j.empty())
          continue;
        auto name = f.path().stem().wstring();
        themes[name] = j;
        if (lower(utf(name)) == lower(field(config, "theme", "terminal 80")))
          themeName = name;
      }
    if (themes.empty())
      throw runtime_error("No themes found");
    if (themeName.empty())
      themeName = themes.begin()->first;
    WNDCLASSW wc{};
    wc.hInstance = instance;
    wc.lpfnWndProc = terminalProc;
    wc.hCursor = LoadCursorW(nullptr, IDC_IBEAM);
    wc.lpszClassName = L"NeuralDeckTerminal";
    RegisterClassW(&wc);
    wc.lpszClassName = L"NeuralDeck";
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = windowProc;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&wc);
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    WindowSize size{1160, 720};
    size.restore(config, work.right - work.left, work.bottom - work.top);
    mainWin = CreateWindowW(wc.lpszClassName, L"NeuralDeck",
                            WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                            CW_USEDEFAULT, CW_USEDEFAULT, size.width, size.height, nullptr,
                            nullptr, instance, nullptr);
    check(mainWin, "Window creation failed");
    SetWindowPos(mainWin, nullptr, 0, 0, 0, 0,
                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                     SWP_NOACTIVATE);
    initialize();
    if (wstring(args) == L"--hermes" && !hasHermes)
      throw runtime_error("Install hermes.exe or set NEURALDECK_HERMES_EXE.");
    if (wstring(args) == L"--claude" && !hasClaude)
      throw runtime_error("Install claude.exe or set NEURALDECK_CLAUDE_EXE.");
    if (wstring(args) == L"--freebuff" && !hasFreebuff)
      throw runtime_error("Install freebuff.exe or set NEURALDECK_FREEBUFF_EXE.");
    if (wstring(args) == L"--copilot") {
      if (!hasCopilot)
        throw runtime_error(
            "Install copilot.exe or set NEURALDECK_COPILOT_EXE.");
      authenticated = !field(config, "auth_token").empty();
      action(CopilotTab);
    } else if (wstring(args) == L"--hermes" && hasHermes) {
      authenticated = !field(config, "auth_token").empty();
      action(HermesTab);
    } else if (wstring(args) == L"--claude" && hasClaude) {
      authenticated = !field(config, "auth_token").empty();
      action(ClaudeTab);
    } else if (wstring(args) == L"--freebuff" && hasFreebuff) {
      authenticated = !field(config, "auth_token").empty();
      action(FreebuffTab);
    } else if (field(config, "auth_token").empty() ||
               wstring(args) == L"--login")
      login();
    else
      connected();
    ShowWindow(mainWin, size.maximized ? SW_SHOWMAXIMIZED : show);
    UpdateWindow(mainWin);
    SetTimer(mainWin, 1, sessionRefresh::interval * 1000, nullptr);
    if (mode == Mode::Shell)
      SetFocus(term);
    else if (mode == Mode::SignIn && loginPage == providers::Cloud) SetFocus(ctl(Server));
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
      try {
        if (shortcut(m))
          continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
      } catch (const exception &e) {
        status(e.what());
      }
    }
    for (auto &c : hermes::consoles)
      if (c)
        c->stop();
    if (active)
      active->stop();
    ExitProcess(0);
  } catch (const exception &e) {
    MessageBoxW(nullptr, wide(e.what()).c_str(), L"NeuralDeck", MB_ICONERROR);
    return 1;
  }
}
