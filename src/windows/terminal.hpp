#pragma once
#include "../active_session.hpp"
#include "conpty.hpp"
#include <vterm.h>
#include "../files.hpp"
string cloudPath;
void resetFiles();
#include "../transcript_scroll.hpp"
bool sampleDirty = false;
using Cell = VTermScreenCell;
VTerm *vt = nullptr;
VTermScreen *screen = nullptr;
int rows = 25, cols = 80, cw = 9, ch = 18, offset = 0;
bool cursor = true, paged = false, alternate = false;
deque<vector<Cell>> history;
int anchor = -1, endSel = -1;
HWND term;
HFONT normalFont, boldFont, uiFont;
J theme;
wstring themeName;
COLORREF bg, fg, panel, accent, ink;
unique_ptr<Gdiplus::Bitmap> wallpaper;
COLORREF color(string s) {
  auto v = strtoul(s.c_str() + (s.starts_with("#") ? 1 : 0), nullptr, 16);
  return RGB(v >> 16, (v >> 8) & 255, v & 255);
}
VTermColor rgb(COLORREF c) {
  VTermColor v;
  vterm_color_rgb(&v, GetRValue(c), GetGValue(c), GetBValue(c));
  return v;
}
COLORREF paintColor(VTermColor c) {
  vterm_screen_convert_color_to_rgb(screen, &c);
  return RGB(c.rgb.red, c.rgb.green, c.rgb.blue);
}
// VTerm callbacks are synchronous. Swap the complete screen state while
// decoding output from the background provider, including terminal replies.
struct Parked {
  VTerm *vt = nullptr;
  VTermScreen *screen = nullptr;
  deque<vector<Cell>> history;
  int anchor = -1, endSel = -1, offset = 0;
  bool cursor = true, paged = false, alternate = false;
} screens[providers::Count];
struct WindowsTask {
  bool enabled = false;
  alerts::Monitor monitor;
} taskWatch[providers::Count];

void removeAlert() {
  NOTIFYICONDATAW icon{sizeof(icon)};
  icon.hWnd = mainWin;
  icon.uID = 1;
  Shell_NotifyIconW(NIM_DELETE, &icon);
}
void taskAlert(providers::Id id, alerts::Event e) {
  NOTIFYICONDATAW icon{sizeof(icon)};
  icon.hWnd = mainWin;
  icon.uID = 1;
  icon.uFlags = NIF_ICON | NIF_INFO | NIF_TIP;
  icon.hIcon = (HICON)SendMessageW(mainWin, WM_GETICON, ICON_SMALL, 0);
  if (!icon.hIcon)
    icon.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
  wcscpy_s(icon.szTip, L"NeuralDeck");
  auto name = id == providers::Cloud     ? L"Codex"
              : id == providers::Copilot ? L"Copilot"
                                         : L"Hermes";
  wcscpy_s(icon.szInfoTitle, (wstring(L"NeuralDeck · ") + name).c_str());
  wcscpy_s(icon.szInfo, wide(alerts::message(e)).c_str());
  icon.dwInfoFlags = NIIF_INFO | NIIF_RESPECT_QUIET_TIME;
  if (!Shell_NotifyIconW(NIM_MODIFY, &icon))
    Shell_NotifyIconW(NIM_ADD, &icon);
  SetTimer(mainWin, 3, 20000, nullptr);
}
void checkTaskAlerts() {
  for (auto id : {providers::Cloud, providers::Hermes, providers::Copilot}) {
    auto &watch = taskWatch[id];
    auto &m = watch.monitor;
    auto now = static_cast<int64_t>(GetTickCount64());
    if (!watch.enabled || (!m.dirty && (!m.deadline || now < m.deadline)))
      continue;
    auto v = id == providers::current ? vt : screens[id].vt;
    auto s = id == providers::current ? screen : screens[id].screen;
    if (!v || !s || !config.value(alerts::preference, true)) {
      m = {};
      continue;
    }
    int h, w;
    vterm_get_size(v, &h, &w);
    VTermPos pos;
    vterm_state_get_cursorpos(vterm_obtain_state(v), &pos);
    string text;
    for (int y = max(0, pos.row - 10); y < min(h, pos.row + 5); ++y) {
      for (int x = 0; x < w; ++x) {
        Cell c{};
        if (vterm_screen_get_cell(s, {y, x}, &c) && c.chars[0] &&
            c.chars[0] <= 0x10ffff) {
          auto code = c.chars[0];
          if (code < 128)
            text += char(code);
          else if (code == 0x203a || code == 0x276f || code == 0x279c)
            text += "›";
          else if (code == 0x2026)
            text += "…";
          else
            text += " ";
        } else
          text += " ";
      }
      text += "\n";
    }
    auto e = m.check(move(text), now);
    if (e != alerts::Event::None &&
        (id != providers::current || GetForegroundWindow() != mainWin))
      taskAlert(id, e);
  }
}

void exchangeScreens(providers::Id provider) {
  sampleDirty = true;
  auto &parked = screens[provider];
  swap(vt, parked.vt);
  swap(screen, parked.screen);
  swap(history, parked.history);
  swap(anchor, parked.anchor);
  swap(endSel, parked.endSel);
  swap(offset, parked.offset);
  swap(cursor, parked.cursor);
  swap(paged, parked.paged);
  swap(alternate, parked.alternate);
}
providers::Id background = providers::Count;
string cloudLabel, cloudId;
void cloudStatus(string s) {
  cloudLabel = s;
  if (!providers::local())
    status(s);
}
void input(string data) {
  auto target =
      background == providers::Count ? providers::current : background;
  if (target != providers::Cloud) {
    if (hermes::running(target) && !data.empty())
      hermes::running(target)->send(move(data));
  } else if (active && !data.empty())
    active->send({{"type", "input"}, {"data", data}});
  offset = 0;
  anchor = -1;
  InvalidateRect(term, nullptr, FALSE);
}
void paste(string s) {
  if (!vt)
    return;
  vterm_keyboard_start_paste(vt);
  input(s);
  vterm_keyboard_end_paste(vt);
}
wstring clipboard() {
  wstring value;
  if (OpenClipboard(mainWin)) {
    auto p = GetClipboardData(CF_UNICODETEXT);
    if (p) {
      auto s = (wchar_t *)GlobalLock(p);
      if (s)
        value = s;
      GlobalUnlock(p);
    }
    CloseClipboard();
  }
  return value;
}
unsigned pasteGeneration = 0;
bool localSetup[providers::Count]{};
#include "image_paste.hpp"

void copyText(wstring value) {
  if (!OpenClipboard(mainWin))
    return;
  auto bytes = (value.size() + 1) * sizeof(wchar_t);
  auto h = GlobalAlloc(GMEM_MOVEABLE, bytes);
  if (h) {
    memcpy(GlobalLock(h), value.c_str(), bytes);
    GlobalUnlock(h);
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, h))
      GlobalFree(h);
  }
  CloseClipboard();
}
void applyPalette() {
  if (!screen)
    return;
  auto f = rgb(fg), b = rgb(bg);
  vterm_screen_set_default_colors(screen, &f, &b);
  auto pal = theme["palette"];
  if (pal.is_array())
    for (int i = 0; i < min(16, (int)pal.size()); i++) {
      auto c = rgb(color(pal[i]));
      vterm_state_set_palette_color(vterm_obtain_state(vt), i, &c);
    }
}
constexpr int scrollWidth = 20;
int pageDrag = -1;
transcript::Position positions[providers::Count];
auto &pagePosition() { return positions[providers::current]; }
void pageBy(int delta) {
  delta = clamp(delta, -16, 16);
  pagePosition().request(delta);
  input(providers::pageKeys(delta));
  InvalidateRect(term, nullptr, FALSE);
}
bool paging() { return paged && (alternate || history.empty()); }
void scrollStep(int lines) {
  if (paging())
    pageBy(lines < 0 ? -1 : 1);
  else {
    offset = clamp(offset - lines, 0, int(history.size()));
    anchor = -1;
    InvalidateRect(term, nullptr, FALSE);
  }
}
struct ScrollTrack {
  int left, top, height, travel;
};
ScrollTrack scrollTrack(const RECT &r) {
  int lines = int(history.size());
  int length = max(0, int(r.bottom) - 2 * scrollWidth);
  int height = clamp(MulDiv(length, rows, rows + lines), min(28, length), length);
  if (paging())
    height = min(length, max(36, int(round(length / (pagePosition().span + 1)))));
  int travel = length - height;
  int top = lines ? MulDiv(lines - offset, travel, lines) : 0;
  if (paging())
    top = pageDrag >= 0 ? min(pageDrag, travel)
                        : int(round(travel * pagePosition().value() / pagePosition().span));
  return {int(r.right) - scrollWidth, top + scrollWidth, height, travel};
}
void scrollTo(int distanceFromBottom) {
  offset = clamp(distanceFromBottom, 0, int(history.size()));
  anchor = -1;
  InvalidateRect(term, nullptr, FALSE);
}
void resizeTerm() {
  if (!term)
    return;
  RECT r;
  GetClientRect(term, &r);
  int w = max(4, int(r.right - 18 - scrollWidth) / cw), h = max(2, int(r.bottom - 14) / ch);
  if (w == cols && h == rows)
    return;
  cols = w;
  rows = h;
  anchor = -1;
  if (vt)
    vterm_set_size(vt, rows, cols);
  for (auto p : {providers::Cloud, providers::Hermes, providers::Copilot}) {
    if (auto c = hermes::running(p))
      c->resize(c->pc, {SHORT(cols), SHORT(rows)});
    if (screens[p].vt) {
      exchangeScreens(p);
      background = p;
      vterm_set_size(vt, rows, cols);
      background = providers::Count;
      exchangeScreens(p);
    }
  }
  if (active)
    active->send({{"type", "resize"}, {"cols", cols}, {"rows", rows}});
  InvalidateRect(term, nullptr, FALSE);
}
void resetScreen(bool supportsPaging) {
  ++pasteGeneration;
  paged = supportsPaging;
  alternate = false;
  pageDrag = -1;
  pagePosition() = {};
  if (vt)
    vterm_free(vt);
  history.clear();
  anchor = -1;
  offset = 0;
  cursor = true;
  vt = vterm_new(rows, cols);
  vterm_set_utf8(vt, 1);
  vterm_output_set_callback(
      vt, [](const char *p, size_t n, void *) { input(string(p, n)); },
      nullptr);
  screen = vterm_obtain_screen(vt);
  static VTermScreenCallbacks cb{};
  cb.settermprop = [](VTermProp prop, VTermValue *value, void *) {
    if (prop == VTERM_PROP_ALTSCREEN) {
      alternate = value->boolean;
      offset = 0;
    }
    return 1;
  };
  cb.movecursor = [](VTermPos, VTermPos, int visible, void *) {
    cursor = visible;
    return 1;
  };
  cb.sb_pushline = [](int n, const Cell *c, void *) {
    history.emplace_back(c, c + n);
    if (history.size() > 10000)
      history.pop_front();
    if (offset)
      offset = min(offset + 1, int(history.size()));
    return 1;
  };
  cb.sb_popline = [](int n, Cell *c, void *) {
    if (history.empty())
      return 0;
    auto &v = history.back();
    copy_n(v.data(), min(n, (int)v.size()), c);
    history.pop_back();
    offset = max(0, offset - 1);
    return 1;
  };
  cb.sb_clear = [](void *) {
    history.clear();
    offset = 0;
    return 1;
  };
  vterm_screen_set_callbacks(screen, &cb, nullptr);
  vterm_screen_enable_altscreen(screen, 1);
  vterm_screen_reset(screen, 1);
  applyPalette();
  InvalidateRect(term, nullptr, FALSE);
}
void openLocal(string id = "", bool setup = false) {
  auto current = hermes::running();
  if (!setup && !id.empty() && current &&
      WaitForSingleObject(current->process.h, 0) == WAIT_TIMEOUT) {
    auto home = hermes::basePath();
    if (!hermes::profile.empty() && hermes::profile != "default")
      home /= fs::path("profiles") / wide(hermes::profile);
    if (providers::copilot() ? id == current->sessionId
        : activeSession::hermes(home, GetProcessId(current->process.h), id, current->sessionId)) {
      SetFocus(term);
      return;
    }
  }
  if (hermes::running()) {
    hermes::running()->stop();
    hermes::running().reset();
  }
  localSetup[providers::current] = setup;
  taskWatch[providers::current] = {!setup,{}};
  resetScreen(providers::copilot() && !setup);
  status(providers::copilot() ? "LOCAL COPILOT"
                              : "LOCAL HERMES · " + hermes::profile);
  hermes::start(cols, rows, id, setup);
  resetFiles();
}
bool focusCloudSession(const string &id) {
  if (providers::local() || !active || id.empty() || id != active->sessionId) return false;
  {
    lock_guard guard(active->lock);
    if (active->stopped) return false;
  }
  SetFocus(term);
  return true;
}
void openShell(bool bash = false, string sid = "", string path = "") {
  if (!bash && focusCloudSession(sid)) return;
  if (path.empty())
    path = field(config, "project");
  if (active) {
    active->stop();
    active.reset();
  }
  cloudId.clear();
  cloudPath=path;
  resetFiles();
  taskWatch[providers::Cloud] = {!bash,{}};
  resetScreen(!bash);
  cloudStatus("CONNECTING");
  SetFocus(term);
  InvalidateRect(term, nullptr, FALSE);
  startSocket(cloudcli::initialize(path, sid, bash, !bash, cols, rows,
                                   themeName == L"Light"));
}
string activityText;
void output(string data) {
  if (!vt)
    return;
  vterm_input_write(vt, data.data(), data.size());
  vterm_screen_flush_damage(screen);
  taskWatch[background==providers::Count ? providers::current : background].monitor.dirty=true;
  if (background != providers::Count || providers::local())
    return;
  if (data.find("› ") != string::npos)
    status("READY");
  else if (data.find("Thinking") != string::npos)
    status("THINKING");
  else if (data.find("• Ran") != string::npos)
    status("COMMAND");
  else if (data.find("• ") != string::npos)
    status("TALKING");
  InvalidateRect(term, nullptr, FALSE);
}
void feedProvider(providers::Id provider, string data) {
  bool hidden = provider != providers::current;
  if (hidden) {
    exchangeScreens(provider);
    background = provider;
  }
  try {
    sampleDirty = true;
    output(move(data));
  } catch (...) {
    if (hidden) {
      exchangeScreens(provider);
      background = providers::Count;
    }
    throw;
  }
  if (hidden) {
    exchangeScreens(provider);
    background = providers::Count;
  } else
    InvalidateRect(term, nullptr, FALSE);
}
void cloudOutput(string id, string data) {
  if(auto cwd=files::welcome(data); !cwd.empty() && cwd!=cloudPath){
    cloudPath=cwd;
    if(!providers::local())resetFiles();
  }
  cloudId = id;
  if (!providers::local())
    viewSession(id);
  feedProvider(providers::Cloud, move(data));
}
void hermes::receive(providers::Id provider, string data) {
  feedProvider(provider, move(data));
}
Cell cellAt(int y, int x) {
  Cell c{};
  y -= offset;
  if (y < 0) {
    int i = int(history.size()) + y;
    if (i >= 0 && x < int(history[i].size()))
      c = history[i][x];
  } else if (screen)
    vterm_screen_get_cell(screen, {y, x}, &c);
  return c;
}
wstring glyph(Cell c) {
  wstring s;
  for (uint32_t u : c.chars) {
    if (!u || u > 0x10ffff)
      break;
    if (u >= 65536) {
      u -= 65536;
      s += wchar_t(0xd800 + (u >> 10));
      u = 0xdc00 + (u & 1023);
    }
    s += wchar_t(u);
  }
  return s;
}
wstring rangeText(int a, int b) {
  if (a > b)
    swap(a, b);
  wstring result;
  for (int i = a; i <= b; i++) {
    if (i > a && i % cols == 0) {
      while (result.ends_with(L' '))
        result.pop_back();
      result += L"\r\n";
    }
    auto c = cellAt(i / cols, i % cols);
    if (c.chars[0] != UINT32_MAX)
      result += c.chars[0] ? glyph(c) : L" ";
  }
  return result;
}
void fill(HDC dc, RECT r, COLORREF c) {
  SetDCBrushColor(dc, c);
  FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
}
void sampleTranscript() {
  if (!screen || !paging() || rows <= 0 || cols <= 0)
    return;
  auto &pos = pagePosition();
  if (providers::copilot()) {
    vector<int> colors;
    for (int y = 0; y < rows; ++y) {
      auto c = cellAt(y, cols - 1);
      if (c.chars[0] != 0x2503 && c.chars[0] != 0x2502) {
        colors.push_back(-1);
        continue;
      }
      auto f = VTERM_COLOR_IS_DEFAULT_FG(&c.fg) ? fg : paintColor(c.fg);
      auto b = VTERM_COLOR_IS_DEFAULT_BG(&c.bg) ? bg : paintColor(c.bg);
      colors.push_back(transcript::contrast(f, b));
    }
    pos.rail(colors);
  } else {
    pos.observe(utf(rangeText(0, rows * cols - 1)), rows);
  }
}
void paintTerminal() {
  if (sampleDirty) {
    sampleDirty = false;
    sampleTranscript();
  }
  PAINTSTRUCT ps;
  HDC target = BeginPaint(term, &ps);
  RECT r;
  GetClientRect(term, &r);
  HDC dc = CreateCompatibleDC(target);
  auto bitmap = CreateCompatibleBitmap(target, r.right, r.bottom);
  auto old = SelectObject(dc, bitmap);
  fill(dc, r, bg);
  if (wallpaper) {
    Gdiplus::Graphics g(dc);
    if (field(theme, "screen_layout") == "right-fade") {
      int w = wallpaper->GetWidth(), h = wallpaper->GetHeight();
      double ratio = min(double(r.right) / w, double(r.bottom) / h);
      w = max(1, int(w * ratio));
      h = max(1, int(h * ratio));
      Gdiplus::Rect rect(int(r.right) - w, (int(r.bottom) - h) / 2, w, h);
      g.DrawImage(wallpaper.get(), rect);
      auto shade = [](BYTE a) {
        return Gdiplus::Color(a, GetRValue(bg), GetGValue(bg), GetBValue(bg));
      };
      Gdiplus::LinearGradientBrush fade(rect, shade(255), shade(148),
                                       Gdiplus::LinearGradientModeHorizontal);
      Gdiplus::REAL blend[] = {0, .71f, 1}, stops[] = {0, .45f, 1};
      fade.SetBlend(blend, stops, 3);
      g.FillRectangle(&fade, rect);
    } else if (themeName == L"Acid Burn") {
      int w = wallpaper->GetWidth(), h = wallpaper->GetHeight();
      double ratio = min(double(r.right) / w, double(r.bottom) / h);
      w = int(w * ratio);
      h = int(h * ratio);
      g.DrawImage(wallpaper.get(), int(r.right - w) / 2, int(r.bottom - h) / 2,
                  w, h);
      Gdiplus::SolidBrush shade(Gdiplus::Color(194, 9, 7, 9));
      g.FillRectangle(&shade, 0, 0, int(r.right), int(r.bottom));
    } else
      g.DrawImage(wallpaper.get(), 0, 0, (int)r.right, (int)r.bottom);
  }
  SetBkMode(dc, TRANSPARENT);
  VTermPos pos{};
  if (vt)
    vterm_state_get_cursorpos(vterm_obtain_state(vt), &pos);
  if (screen)
    for (int y = 0; y < rows; y++)
      for (int x = 0; x < cols; x++) {
        auto c = cellAt(y, x);
        int i = y * cols + x;
        bool selected =
            anchor >= 0 && i >= min(anchor, endSel) && i <= max(anchor, endSel);
        auto f = VTERM_COLOR_IS_DEFAULT_FG(&c.fg) ? fg : paintColor(c.fg),
             b = VTERM_COLOR_IS_DEFAULT_BG(&c.bg) ? bg : paintColor(c.bg);
        if (c.attrs.reverse)
          swap(f, b);
        if (selected) {
          b = accent;
          f = bg;
        }
        int left = 9 + x * cw, top = 7 + y * ch;
        RECT rect{left, top, left + cw * max(1, int(c.width)), top + ch};
        if (selected || b != bg && c.width)
          fill(dc, rect, b);
        if (c.chars[0] && c.chars[0] != UINT32_MAX) {
          auto s = glyph(c);
          SetTextColor(dc, f);
          SelectObject(dc, c.attrs.bold ? boldFont : normalFont);
          ExtTextOutW(dc, left, top, ETO_CLIPPED, &rect, s.data(), s.size(),
                      nullptr);
          if (c.attrs.underline)
            fill(dc, {left, top + ch - 2, left + cw, top + ch - 1}, f);
        }
      }
  if (vt && cursor && !offset && GetFocus() == term) {
    int x = 9 + cw * pos.col, y = 7 + ch * pos.row;
    RECT caret{x, y, x + cw, y + ch};
    auto kind = field(theme, "cursor");
    if (kind == "IBEAM")
      caret.right = x + 2;
    else if (kind == "UNDERLINE")
      caret.top = y + ch - 2;
    InvertRect(dc, &caret);
  }
  auto bar = scrollTrack(r);
  fill(dc, {bar.left, 0, r.right, r.bottom}, bg);
  fill(dc, {bar.left, 0, bar.left + 1, r.bottom}, accent);
  int center = bar.left + scrollWidth / 2;
  for (int dir : {-1, 1}) {
    int top = dir < 0 ? 0 : int(r.bottom) - scrollWidth;
    fill(dc, {bar.left, top, r.right, top + scrollWidth}, accent);
    for (int i = 0; i < 6; ++i) {
      int y = top + scrollWidth / 2 + dir * (3 - i);
      fill(dc, {center - i, y, center + i + 1, y + 1}, bg);
    }
  }
  if (bar.height >= 20) {
    RECT thumb{bar.left + 3, bar.top + 3, r.right - 3, bar.top + bar.height - 3};
    fill(dc, thumb, accent);
    if (themeName == L"Cereal Killer") {
      auto stripe = color(field(theme, "secondary", "#ea5839"));
      fill(dc, {thumb.left, thumb.top, thumb.left + 2, thumb.bottom}, stripe);
      fill(dc, {thumb.right - 2, thumb.top, thumb.right, thumb.bottom}, stripe);
    }
    for (int dy : {-4, 0, 4}) {
      int y = bar.top + bar.height / 2 + dy;
      fill(dc, {center - 4, y, center + 4, y + 2}, bg);
    }
  }
  BitBlt(target, 0, 0, r.right, r.bottom, dc, 0, 0, SRCCOPY);
  SelectObject(dc, old);
  DeleteObject(bitmap);
  DeleteDC(dc);
  EndPaint(term, &ps);
}
void openLink(int i) {
  int start = i / cols * cols;
  auto line = rangeText(start, start + cols - 1);
  int p = i % cols;
  if (p >= line.size())
    return;
  auto a = line.find_last_of(L" \t<>\"", p) + 1;
  auto b = line.find_first_of(L" \t<>\"", p);
  auto url = line.substr(a, b - a);
  if (url.starts_with(L"https://") || url.starts_with(L"http://"))
    ShellExecuteW(mainWin, L"open", url.c_str(), nullptr, nullptr,
                  SW_SHOWNORMAL);
}
LRESULT CALLBACK terminalProc(HWND w, UINT m, WPARAM k, LPARAM l) {
  static int dragY = -1;
  auto index = [=] {
    return clamp((int(short(HIWORD(l))) - 7) / ch, 0, rows - 1) * cols +
           clamp((int(short(LOWORD(l))) - 9) / cw, 0, cols - 1);
  };
  bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
  switch (m) {
  case WM_PAINT:
    paintTerminal();
    return 0;
  case WM_ERASEBKGND:
    return 1;
  case WM_SIZE:
    resizeTerm();
    return 0;
  case WM_SETFOCUS:
  case WM_KILLFOCUS:
    InvalidateRect(w, nullptr, FALSE);
    return 0;
  case WM_MOUSEWHEEL:
    if (GET_WHEEL_DELTA_WPARAM(k))
      scrollStep(GET_WHEEL_DELTA_WPARAM(k) > 0 ? -3 : 3);
    return 0;
  case WM_LBUTTONDOWN: {
    SetFocus(w);
    RECT r;
    GetClientRect(w, &r);
    auto bar = scrollTrack(r);
    if (int(short(LOWORD(l))) >= bar.left) {
      int y = short(HIWORD(l));
      if (y < scrollWidth)
        scrollStep(-1);
      else if (y >= r.bottom - scrollWidth)
        scrollStep(1);
      else if (y < bar.top)
        scrollStep(-rows);
      else if (y >= bar.top + bar.height)
        scrollStep(rows);
      else if (bar.travel > 0) {
        dragY = y - bar.top;
        SetCapture(w);
      }
      return 0;
    }
    SetCapture(w);
    anchor = endSel = index();
    return 0;
  }
  case WM_MOUSEMOVE:
    if (GetCapture() == w && dragY >= 0) {
      RECT r;
      GetClientRect(w, &r);
      auto bar = scrollTrack(r);
      int top = clamp(int(short(HIWORD(l))) - dragY - scrollWidth, 0, bar.travel);
      if (bar.travel && paging()) {
        int delta = int(round((top + scrollWidth - bar.top) * pagePosition().span / bar.travel));
        if (delta) {
          pageBy(delta);
          pageDrag = top;
        }
      } else if (bar.travel)
        scrollTo(MulDiv(bar.travel - top, int(history.size()), bar.travel));
    } else if (GetCapture() == w) {
      endSel = index();
      InvalidateRect(w, nullptr, FALSE);
    }
    return 0;
  case WM_CAPTURECHANGED:
    if (pageDrag >= 0) {
      pageDrag = -1;
      InvalidateRect(w, nullptr, FALSE);
    }
    dragY = -1;
    return 0;
  case WM_LBUTTONUP:
    if (GetCapture() != w)
      return 0;
    if (dragY >= 0) {
      ReleaseCapture();
      return 0;
    }
    ReleaseCapture();
    if (anchor == index()) {
      openLink(index());
      anchor = -1;
      InvalidateRect(w, nullptr, FALSE);
    }
    return 0;
  case WM_CONTEXTMENU: {
    HMENU menu = CreatePopupMenu();
    auto selected = anchor >= 0 ? rangeText(anchor, endSel) : wstring{};
    AppendMenuW(menu, MF_STRING | (selected.empty() ? MF_GRAYED : 0), 1, L"Copy");
    AppendMenuW(menu, MF_STRING, 2, L"Paste");
    POINT pt;
    GetCursorPos(&pt);
    int id = TrackPopupMenu(menu, TPM_RETURNCMD, pt.x, pt.y, 0, w, nullptr);
    DestroyMenu(menu);
    if (id == 1)
      copyText(selected);
    if (id == 2)
      pasteClipboard();
    return 0;
  }
  case WM_KEYDOWN: {
    if (!vt)
      return 0;
    if (ctrl && k == 'C' && shift) {
      if (anchor >= 0)
        copyText(rangeText(anchor, endSel));
      return 0;
    }
    if ((ctrl && k == 'V') || (shift && k == VK_INSERT)) {
      pasteClipboard();
      return 0;
    }
    if (paging() && !ctrl && !shift && (k == VK_PRIOR || k == VK_NEXT)) {
      pageBy(k == VK_PRIOR ? -1 : 1);
      return 0;
    }
    static const map<int, VTermKey> keys = {
        {VK_UP, VTERM_KEY_UP},         {VK_DOWN, VTERM_KEY_DOWN},
        {VK_LEFT, VTERM_KEY_LEFT},     {VK_RIGHT, VTERM_KEY_RIGHT},
        {VK_HOME, VTERM_KEY_HOME},     {VK_END, VTERM_KEY_END},
        {VK_DELETE, VTERM_KEY_DEL},    {VK_PRIOR, VTERM_KEY_PAGEUP},
        {VK_NEXT, VTERM_KEY_PAGEDOWN}, {VK_INSERT, VTERM_KEY_INS}};
    if (keys.count(k))
      vterm_keyboard_key(vt, keys.at(k),
                         VTermModifier((shift ? VTERM_MOD_SHIFT : 0) |
                                       (ctrl ? VTERM_MOD_CTRL : 0)));
    return 0;
  }
  case WM_CHAR: {
    if (!vt || k == 22 || k == 3 && shift)
      return 0;
    static wchar_t high = 0;
    if (k >= 0xd800 && k <= 0xdbff) {
      high = k;
      return 0;
    }
    wstring s;
    if (high) {
      s += high;
      high = 0;
    }
    s += wchar_t(k == 8 ? 127 : k);
    input(utf(s));
    return 0;
  }
  }
  return DefWindowProcW(w, m, k, l);
}
