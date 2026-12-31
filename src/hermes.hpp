#pragma once
#include "providers.hpp"
#include "gemini.hpp"
#include "hermes_data.hpp"
#include "freebuff.hpp"
#include "claude.hpp"
#include "client.hpp"
#include "account_profiles.hpp"
#include "codex_linux.hpp"

namespace gemini {
string executable();
vector<J> sessions(const string &profile);
}
namespace hermes {

inline string profile;
inline bool setup = false;
string activeProfile();
fs::path profileHome(const string &name);
vector<string> profiles();
string executable(bool github=false);
vector<J> sessions(bool github, const string &name);
void spawn(VteTerminal *term, const string &id);

} // namespace hermes
