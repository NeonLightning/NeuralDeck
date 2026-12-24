#pragma once
#include "freebuff_data.hpp"
#include "client.hpp"

namespace freebuff {

string executable();
vector<J> sessions();
string projectRoot(const string &id);
inline J commands(bool skills) { return freebuffData::commands(skills); }

} // namespace freebuff
