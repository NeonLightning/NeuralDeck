#pragma once
namespace cloudcli {
struct Shortcut {
  const char *key, *action;
};
inline constexpr Shortcut shortcuts[] = {
    {"F1", "Browse commands and skills"},
    {"F2", "Show sessions and focus search"},
    {"F3", "Focus the terminal"},
    {"F4", "Preview and choose a theme"},
#ifdef __linux__
    {"F5", "Refresh sessions and redraw CloudCLI Codex"},
#else
    {"F5", "Refresh sessions"},
#endif
    {"F6", "Open account settings"},
    {"F7", "Write a local draft"},
    {"F8", "Cycle through open account and terminal tabs"},
    {"F9", "Open or close Files"},
    {"Enter", "Open a selected session or paste a draft"},
    {"Up / Down", "Select an item in Files"},
    {"Enter / Right", "Open the selected folder or preview a file"},
    {"Left / Backspace", "Go up one folder in Files"},
    {"F2 / F5", "Rename / refresh in Files"},
    {"Delete", "Confirm deletion in Files"},
    {"Esc", "Return from Files to the terminal or close a dialog"},
    {"Ctrl + Shift + C", "Copy selected terminal text"},
    {"Ctrl + V", "Paste text or an image"},
    {"Ctrl + Shift + V", "Paste text or an image"},
    {"Shift + Insert", "Paste text or an image"},
    {"Ctrl + C", "Copy selection, otherwise interrupt"},
    {"?", "Show Codex shortcuts at an empty prompt"},
    {"/", "Browse Codex slash commands"},
    {"Alt + F4", "Close the window"}};
} // namespace cloudcli
