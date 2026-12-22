// Run under Xvfb with an isolated HOME. Optional argument seeds a loopback
// test.
#include "ssh_login_form.hpp"
#include <cassert>
int main(int argc, char **argv) {
  gtk_init(&argc, &argv);
  if (!g_getenv("ND_TEST_HOME") ||
      string(g_get_home_dir()) != g_getenv("ND_TEST_HOME") ||
      fs::exists(fs::path(g_get_home_dir()) / "config.json"))
    throw runtime_error("Run with tests/ssh_profiles.sh in a fresh test home.");
  direct::Connection passwordLogin("fixture", "2222", true);
  for (auto options :
       {passwordLogin.args(false), passwordLogin.args(false, true),
        passwordLogin.args(true)}) {
    assert(find(options.begin(), options.end(), "PubkeyAuthentication=no") !=
           options.end());
    assert(find(options.begin(), options.end(), "IdentityAgent=none") !=
           options.end());
  }
  auto channel = passwordLogin.args(false, false, true);
  for (auto flag : {"-tt", "ControlMaster=no", "BatchMode=yes", "ProxyCommand=false",
                    "PubkeyAuthentication=no", "IdentityAgent=none"})
    assert(find(channel.begin(), channel.end(), flag) != channel.end());
  assert(find(channel.begin(), channel.end(), "BatchMode=no") == channel.end());
  assert(channel.at(1) == passwordLogin.socket);
  auto keys = direct::Connection("fixture", "").args(false);
  assert(find(keys.begin(), keys.end(), "PubkeyAuthentication=no") ==
         keys.end());
  configFile = fs::path(g_get_home_dir()) / "config.json";
  config = {{"codex_ssh", {{"host", "old-alias"}, {"port", ""}}}};
  auto parent = box(true);
  SSHLoginForm form(parent, "old-alias", "", false);
  const string port = argc > 1 ? argv[1] : "2233";
  const string host = "fixture@127.0.0.1";
  const string secret = "  fake-$'pass\\word!  ";
  auto add = [&](string dest, string service, string pw) {
    gtk_entry_set_text(GTK_ENTRY(form.host), dest.c_str());
    gtk_entry_set_text(GTK_ENTRY(form.port), service.c_str());
    assert(text(form.entry).empty());
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(form.password), true);
    gtk_entry_set_text(GTK_ENTRY(form.entry), pw.c_str());
    form.store(config);
    save();
    ifstream file(configFile);
    string raw((istreambuf_iterator<char>(file)), {});
    assert(raw.find("fixture") == string::npos &&
           raw.find("fake-") == string::npos);
    config = J::parse(raw);
    unlockConfig();
    form.reload(dest, service, true);
  };
  add(host, port, secret);
  add(host, "23456", "fake-second");
  add("second@127.0.0.1", port, "fake-third");
  assert(form.rows.size() == 4);
  gtk_combo_box_set_active(GTK_COMBO_BOX(form.picker), 3);
  assert(text(form.entry) == secret);
  gtk_combo_box_set_active(GTK_COMBO_BOX(form.picker), 2);
  assert(text(form.entry) == "fake-second");
  gtk_button_clicked(GTK_BUTTON(form.forget));
  assert(sshProfiles::secret(config, host, "23456").empty());
  assert(form.rows.size() == 3);
  gtk_combo_box_set_active(GTK_COMBO_BOX(form.picker), 2);
  assert(text(form.entry) == secret);
  gtk_entry_set_text(GTK_ENTRY(form.port), "10000");
  assert(text(form.entry).empty());
  gtk_combo_box_set_active(GTK_COMBO_BOX(form.picker), 1);
  gtk_entry_set_text(GTK_ENTRY(form.entry), "");
  form.store(config);
  assert(sshProfiles::secret(config, "second@127.0.0.1", port).empty());
  assert(sshProfiles::secret(config, host, port) == secret);
  gtk_widget_destroy(parent);
  cout << "Encrypted SSH login round trip, switching, migration, edit and "
          "forget passed\n";
}
