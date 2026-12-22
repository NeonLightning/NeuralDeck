#pragma once
#include "client.hpp"
#include "providers.hpp"

namespace profiles {
using Key = pair<providers::Id,string>;
inline string selected[providers::Count];
inline bool supports(providers::Id id) {
  return id == providers::Gemini || id == providers::Copilot;
}
inline string title(providers::Id id, const string &name) {
  if (id == providers::Hermes) return "Hermes · " + name;
  return string(id == providers::Gemini ? "Gemini" : "Copilot") + " · " +
         (name.empty() ? "Default" : name);
}
inline bool valid(const string &name) {
  return !name.empty() && name.size() <= 48 && g_utf8_validate(name.c_str(), -1, nullptr)
      && name.front() != '.' && name.front() != ' ' && name.back() != ' '
      && g_ascii_strcasecmp(name.c_str(), "Default") != 0
      && none_of(name.begin(), name.end(), [](unsigned char c) {
           return c < 32 || c == 127 || c == '/' || c == '\\';
         });
}
inline fs::path base(providers::Id id) {
  return fs::path(g_get_user_data_dir()) / "neuraldeck" / "profiles" /
         (id == providers::Gemini ? "gemini" : "copilot");
}
inline fs::path directory(providers::Id id, const string &name) {
  if (name.empty()) return {};
  if (!supports(id) || !valid(name)) throw runtime_error("Invalid profile name.");
  auto path = base(id) / name;
  if (fs::is_symlink(path)) throw runtime_error("Unexpected profile link.");
  return path;
}
inline vector<string> list(providers::Id id) {
  vector<string> names{""};
  error_code ec;
  for (fs::directory_iterator it(base(id), ec), end; !ec && it != end; it.increment(ec)) {
    auto name = it->path().filename().string();
    if (valid(name) && !it->is_symlink(ec) && it->is_directory(ec)) names.push_back(name);
  }
  sort(names.begin()+1, names.end());
  return names;
}
inline void create(providers::Id id, const string &name) {
  if (!valid(name)) throw runtime_error("Enter a unique name up to 48 bytes without slashes.");
  auto path = directory(id,name);
  if (g_mkdir_with_parents(path.parent_path().c_str(),0700) ||
      mkdir(path.c_str(),0700)) throw runtime_error("Profile already exists or cannot be created.");
}
// Keep the parent process and the default CLI installation unchanged.
inline vector<string> environment(providers::Id id, const string &name) {
  if (name.empty()) return {};
  auto path = directory(id,name).string();
  if (id == providers::Copilot)
    return {"-u","COPILOT_GITHUB_TOKEN","-u","GH_TOKEN","-u","GITHUB_TOKEN",
            "-u","COPILOT_PROVIDER_API_KEY","-u","COPILOT_PROVIDER_BEARER_TOKEN",
            "COPILOT_HOME="+path,"GH_CONFIG_DIR="+path+"/gh"};
  return {"-u","GEMINI_API_KEY","-u","GOOGLE_API_KEY","-u","GOOGLE_APPLICATION_CREDENTIALS",
          "HOME="+path,"XDG_CONFIG_HOME="+path+"/.config","XDG_DATA_HOME="+path+"/.local/share",
          "XDG_STATE_HOME="+path+"/.local/state","XDG_CACHE_HOME="+path+"/.cache",
          "CLOUDSDK_CONFIG="+path+"/.config/gcloud"};
}
vector<Key> background();
bool close(const Key &key);
void select(providers::Id id, const string &name, bool signIn=false);
}
