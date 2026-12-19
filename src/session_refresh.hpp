#pragma once
#include "providers.hpp"
#include <functional>
#include <memory>
#include <set>
#include <thread>
#include <vector>

namespace sessionRefresh {
using Json = nlohmann::json;
using Rows = std::vector<Json>;
using Reply = std::function<void(Json)>;
using Fetch = std::function<void(std::string, Reply)>;
using Publish = std::function<void(Rows)>;
inline constexpr int interval = 5;

// Requests own the pending load. A failed request releases it automatically.
// A manual reload or provider switch supersedes an older batch.
struct Load;
inline std::weak_ptr<Load> pending;
struct Load : std::enable_shared_from_this<Load> {
  Fetch fetch;
  Publish publish;
  Rows rows;
  Json pins;
  bool complete = false;
  bool current() const { return pending.lock().get() == this; }
  void finish() {
    if (!current() || !complete || pins.is_null()) return;
    Rows result;
    std::set<std::string> seen;
    auto append = [&](Json &row, bool pinned) {
      if (row.value("provider", "") != "codex" ||
          !seen.insert(row.at("sessionId").get<std::string>()).second) return;
      if (pinned) row["pinned"] = true;
      result.push_back(std::move(row));
    };
    for (auto &row : pins) append(row, true);
    for (auto &row : rows) append(row, false);
    publish(std::move(result));
  }
  void page(size_t offset) {
    fetch("recent?limit=100&offset=" + std::to_string(offset),
          [self = shared_from_this(), offset](Json data) {
      if (!self->current()) return;
      auto &page = data.at("conversations").get_ref<Json::array_t &>();
      for (auto &row : page)
        if (row.value("provider", "") == "codex")
          self->rows.push_back(std::move(row));
      auto next = offset + page.size();
      if (!page.empty() && next < 1000 && data.value("hasMore", false))
        return self->page(next);
      self->complete = true;
      self->finish();
    });
  }
  void cloud(Fetch request) {
    fetch = std::move(request);
    page(0);
    fetch("pinned", [self = shared_from_this()](Json data) {
      if (!self->current()) return;
      self->pins = std::move(data.at("sessions"));
      self->finish();
    });
  }
  // Only the database read runs off the UI thread. Provider and profile
  // are captured by the caller, and results are applied on the UI thread.
  template<class Read, class Post> void local(Read read, Post post) {
    std::thread([self = shared_from_this(), read, post] {
      try {
        auto result = read();
        post([self, result = std::move(result)]() mutable {
          if (self->current()) self->publish(std::move(result));
        });
      } catch (const std::exception &) {
        // A locked database can be retried on the next tick.
      }
    }).detach();
  }
};
inline std::shared_ptr<Load> begin(Publish publish) {
  auto load = std::make_shared<Load>();
  pending = load;
  load->publish = std::move(publish);
  return load;
}
} // namespace sessionRefresh
