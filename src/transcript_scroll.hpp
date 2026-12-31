#pragma once
#include <algorithm>
#include <cmath>
#include <functional>
#include <string_view>
#include <vector>

namespace transcript {
// Distances in viewport heights from the live end. Never retain terminal text.
struct Position {
  double back = 0, span = 8;
  bool measured = false, away = false;
  std::vector<size_t> previous;
  int pending = 0;

  double value() const { return span - back; }
  void request(int delta) {
    pending = delta;
    if (!measured) {
      back = std::max(0., back - delta);
      span = std::max(span, back + 1);
    }
  }

  // Copilot paints the track and thumb with the same glyph in two colors.
  // Ignore isolated borders, gaps and ambiguous multi-run decorations.
  bool rail(const std::vector<int> &colors) {
    measured = false;
    int first = 0, end = 0;
    for (int i = 0, n = int(colors.size()); i < n;) {
      if (colors[i] < 0) { ++i; continue; }
      int start = i;
      while (i < n && colors[i] >= 0) ++i;
      if (i - start > end - first) { first = start; end = i; }
    }
    if (end - first < 5) return false;
    int a = first;
    while (a < end && colors[a] == colors[first]) ++a;
    if (a == end) return false;
    int b = a;
    while (b < end && colors[b] == colors[a]) ++b;
    if (b < end) {
      for (int i = b; i < end; ++i)
        if (colors[i] != colors[first]) return false;
    } else if (colors[first] > colors[a]) {
      b = a;
      a = first;
    }
    span = double(end - first) / (b - a) - 1;
    back = double(end - b) / (b - a);
    measured = true;
    pending = 0;
    return true;
  }

  // Freebuff's OpenTUI rail draws the thumb in half-row increments.
  inline static constexpr unsigned blockTrackColor = 0x252527;
  bool blockRail(const std::vector<char32_t> &cells) {
    int top = 0, bottom = int(cells.size());
    while (top < bottom && !cells[top]) ++top;
    while (bottom > top && !cells[bottom - 1]) --bottom;
    int first = -1, end = 0;
    bool gap = false;
    for (int row = top; row < bottom; ++row) {
      auto cell = cells[row];
      if (!cell) return false;
      int start = (row - top) * 2 + (cell == U'▄');
      int stop = (row - top) * 2 + (cell == U'▀' ? 1 : 2);
      if (cell != U'█' && cell != U'▀' && cell != U'▄') {
        if (first >= 0) gap = true;
        continue;
      }
      if (gap || (first >= 0 && start != end)) return false;
      if (first < 0) first = start;
      end = stop;
    }
    int track = (bottom - top) * 2;
    if (first < 0 || track < 10 || end - first >= track) return false;
    double thumb = end - first;
    span = track / thumb - 1;
    back = (track - end) / thumb;
    measured = true;
    pending = 0;
    return true;
  }

  // Match non-blank rows displaced by the same amount. Ignore stationary
  // chrome, and use requested page counts when whole pages don't overlap.
  void observe(std::string_view text, int height) {
    std::vector<size_t> now;
    bool cue = false;
    while (!text.empty()) {
      auto line = text.substr(0, text.find('\n'));
      text.remove_prefix(std::min(text.size(), line.size() + 1));
      if (line.ends_with('\r')) line.remove_suffix(1);
      auto start = line.find_first_not_of(" \r\t");
      line = start == line.npos ? std::string_view{} : line.substr(start);
      if (line.starts_with("↓ Back to bottom") || line.starts_with("↓ Bottom") ||
          line.starts_with("New activity · ↓") || line.starts_with("New · ↓")) {
        cue = true;
        break;
      }
      now.push_back(line.size() < 3 ? 0 : std::hash<std::string_view>{}(line));
    }
    if (away && !cue) {
      back = 0;
    } else if ((cue || back > 0) && !pending && now != previous) {
      int best = 0, score = 1;
      int n = int(std::min(now.size(), previous.size()));
      for (int shift = 1 - n; shift < n; ++shift) {
        if (!shift) continue;
        int count = 0;
        for (int i = std::max(0, -shift); i < std::min(n, n - shift); ++i)
          if (now[i + shift] && now[i + shift] != previous[i + shift] &&
              now[i + shift] == previous[i]) ++count;
        if (count > score) { score = count; best = shift; }
      }
      back = std::max(0., back + double(best) / std::max(1, height - 1));
    }
    if (cue && back == 0) back = 1. / std::max(1, height);
    span = std::max(span, back + 1);
    previous.swap(now);
    away = cue;
    pending = 0;
  }
};
inline int contrast(unsigned fg, unsigned bg) {
  auto light = [](unsigned c) {
    return int((c >> 16) & 255) * 3 + int((c >> 8) & 255) * 6 + int(c & 255);
  };
  return std::abs(light(fg) - light(bg));
}
} // namespace transcript
