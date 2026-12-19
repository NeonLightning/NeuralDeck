// g++ -std=c++20 -Ithird_party tests/session_refresh.cpp -o build/test_sessions
#include "../src/session_refresh.hpp"
#include <cassert>
#include <map>

int main() {
  using namespace sessionRefresh;
  std::map<std::string, Reply> requests;
  auto fetch = [&](std::string path, Reply done) {
    requests.emplace(path, std::move(done));
  };
  Rows published;
  int updates = 0;
  auto apply = [&](Rows next) {
    published = std::move(next);
    ++updates;
  };
  auto respond = [&](std::string path, Json data) {
    requests.extract(path).mapped()(std::move(data));
  };
  Json a = {{"sessionId", "a"}, {"provider", "codex"}};
  Json b = {{"sessionId", "b"}, {"provider", "codex"}};
  Json other = {{"sessionId", "other"}, {"provider", "other"}};
  const std::string first = "recent?limit=100&offset=0";
  begin(apply)->cloud(fetch);
  respond(first, {{"conversations", {a, other}}, {"hasMore", true}});
  respond("pinned", {{"sessions", {b}}});
  assert(updates == 0 && !pending.expired());
  respond("recent?limit=100&offset=2", {{"conversations", {b}}});
  assert(pending.expired() && updates == 1 && published.size() == 2);
  assert(published[0]["pinned"] == true && published[1] == a);

  // A failed page must not replace the last good snapshot or block retries.
  begin(apply)->cloud(fetch);
  requests.erase(first);
  respond("pinned", {{"sessions", Json::array()}});
  assert(pending.expired() && updates == 1);

  // Results from a previous tab must not overwrite the current provider.
  begin(apply)->cloud(fetch);
  auto replacement = begin(apply);
  respond("pinned", {{"sessions", {a}}});
  respond(first, {{"conversations", {b}}});
  assert(updates == 1 && replacement->current());
}
