#include "../src/auth_refresh.hpp"
#include <cassert>
using namespace authRefresh;
int main() {
  Json config{{"url","https://a"},{"username","one"},{"auth_token","original"}};
  Schedule schedule;
  std::set<Key> open{{"https://a","one"}};
  std::vector<Login> requests;
  auto poll = [&](std::time_t t) {
    schedule.poll(config,open,t,[&](Login login){ requests.push_back(login); });
  };
  poll(0);
  poll(interval-1);
  assert(requests.empty());
  poll(interval);
  poll(interval+10);
  assert(requests.size()==1);
  schedule.finish(config, requests.back(), "", interval+10, []{assert(false);});
  poll(interval+69);
  assert(requests.size()==1);
  poll(interval+70);
  assert(requests.size()==2);
  config = logins::activate(config,"https://b","two","other");
  int writes=0;
  schedule.finish(config,requests.back(),"rotated",interval+70,[&]{++writes;});
  assert(writes==1 && config.at("auth_token")=="other");
  assert(config.at("saved_logins")[0].at("auth_token")=="rotated");
  poll(2*interval+71);
  assert(requests.back().token=="rotated");
  config.erase("saved_logins");
  schedule.finish(config,requests.back(),"late",2*interval+72,[&]{++writes;});
  assert(writes==1 && !config.contains("saved_logins"));
  assert(delay(10,110)==50 && delay(10,9)==0);
}
