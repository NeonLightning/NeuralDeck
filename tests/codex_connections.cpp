#include "../src/codex_connections.hpp"
#include <cassert>

int main() {
  using namespace direct;
  for (auto s : {"host", "user@dev-box", "user@::1", "127.0.0.1"}) assert(validHost(s));
  for (auto s : {"", "-F", "user@-o", "user@host:22", "user@@host", "host;id", "a b", "x\ny"}) assert(!validHost(s));
  for (auto s : {"", "22", "65535"}) assert(validPort(s));
  for (auto s : {"0", "-1", "65536", "22 ", "22xyz"}) assert(!validPort(s));

  const string id = "abcd1234-1111-2222-3333-444455556666";
  assert(remoteCommand(id, false).find(" resume " + id) != string::npos);
  assert(remoteCommand("", true).find("login --device-auth") != string::npos);
  try { remoteCommand("$(id)", false); assert(false); } catch (const invalid_argument &) {}
  istringstream data(R"(invalid
{"id":null}
{"id":"-oProxyCommand"}
{"id":"abcd1234-1111-2222-3333-444455556666","thread_name":"old"}
{"id":"abcd1234-1111-2222-3333-444455556667","updated_at":"2026-01-01"}
{"id":"abcd1234-1111-2222-3333-444455556666","thread_name":"new","updated_at":"2026-01-02"}
)");
  auto rows = parseIndex(data, true);
  assert(rows.size() == 2 && rows.front()["sessionTitle"] == "new");
  assert(rows.front()["provider"] == "codex-ssh");
  providers::current = providers::SSH;
  assert(providers::next(true, true) == providers::Hermes);
}
