#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

namespace alerts {
inline constexpr char preference[] = "task_notifications";
enum class Event { None, Input, Finished };

// Only inspect recent rendered UI. Do not retain the conversation or pass
// terminal output to the desktop notification service.
struct Monitor {
  bool dirty = false;
  bool working = false;
  bool prompting = false;
  std::int64_t deadline = 0;
  Event check(std::string text, std::int64_t now) {
    dirty = false;
    for (char &c : text)
      if (c >= 'A' && c <= 'Z')
        c += 'a' - 'A';
    auto any = [&](std::initializer_list<std::string_view> markers) {
      for (auto marker : markers)
        if (text.find(marker) != text.npos)
          return true;
      return false;
    };
    if (any({"would you like to run the following command",
             "waiting for approval", "requires your approval",
             "allow this command", "approve this action",
             "do you want to proceed?", "yes, proceed (y)", "allow once",
             "enter to confirm", "approve once", "waiting for your input"})) {
      deadline = 0;
      if (prompting)
        return Event::None;
      prompting = true;
      return Event::Input;
    }
    prompting = false;
    if (any({"esc to interrupt", "esc to cancel", "esc to stop",
             "ctrl+c to interrupt", "ctrl+c to cancel", "ctrl+c to stop",
             "thinking…", "thinking...", "working…", "working...", "reasoning…",
             "generating…"})) {
      working = true;
      deadline = 0;
      return Event::None;
    }
    if (!working)
      return Event::None;
    bool ready =
        any({"› ", "❯ ", "➜ ", "\n> ", "type your message", "ask anything",
             "send a message", "worked for ", "task completed",
             "press ? for shortcuts", "? for shortcuts"});
    if (!ready) {
      deadline = 0;
    } else if (!deadline) {
      deadline = now + 1500;
    } else if (now >= deadline) {
      working = false;
      deadline = 0;
      return Event::Finished;
    }
    return Event::None;
  }
};
inline const char *message(Event e) {
  return e == Event::Input ? "Needs your input" : "Task finished";
}
} // namespace alerts
