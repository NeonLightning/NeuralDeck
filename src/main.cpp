#include "icon.hpp"
#include "ui.hpp"
#include "ssh_login_form.hpp"
#include "client.hpp"
#include "hermes.hpp"
#include "logins.hpp"
#include "auth_refresh.hpp"
#include "protocol.hpp"
#include <fontconfig/fontconfig.h>

bool login(bool allowLocal) {
  auto d = gtk_dialog_new_with_buttons(
      allowLocal ? "NeuralDeck — Sign in" : "NeuralDeck — Codex connection",
      win ? GTK_WINDOW(win) : nullptr, GTK_DIALOG_MODAL, "Cancel",
      GTK_RESPONSE_CANCEL, "Sign in", GTK_RESPONSE_OK, nullptr);
  // The startup dialog appears before the terminal's theme is loaded.
  // Keep its frame separate from the form's padding and provider tabs.
  gtk_container_set_border_width(GTK_CONTAINER(d), 0);
  auto bar = box(false, 6);
  css(bar, "bar");
  auto title = label(gtk_window_get_title(GTK_WINDOW(d)));
  styleClass(title, "app-title");
  gtk_label_set_ellipsize(GTK_LABEL(title), PANGO_ELLIPSIZE_END);
  gtk_widget_set_margin_start(title, 12);
  pack(bar, title, true);
  decorate(d, bar);
  g_autoptr(GtkCssProvider) style = gtk_css_provider_new();
  gtk_css_provider_load_from_data(style,
      "#bar.titlebar {padding: 5px 7px 5px 0; min-height: 30px;"
      "background-image: none; background-color: @theme_bg_color;"
      "border: 0; border-bottom: 1px solid alpha(@theme_fg_color, 0.24);"
      "box-shadow: none; color: @theme_fg_color; font-weight: bold;}", -1, nullptr);
  gtk_style_context_add_provider(gtk_widget_get_style_context(bar),
      GTK_STYLE_PROVIDER(style), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
  auto b = gtk_dialog_get_content_area(GTK_DIALOG(d));
  gtk_container_set_border_width(GTK_CONTAINER(b), 14);
  gtk_box_set_spacing(GTK_BOX(b), 8);
  auto tabs = gtk_notebook_new();
  pack(b, tabs, true);
  auto page = [tabs](const char *name) {
    auto panel = box(true, 8);
    gtk_container_set_border_width(GTK_CONTAINER(panel), 12);
    gtk_notebook_append_page(GTK_NOTEBOOK(tabs), panel, gtk_label_new(name));
    return panel;
  };
  auto codexPage = page("Codex");
  auto mode = gtk_combo_box_text_new();
  for (auto name : {"CloudCLI", "Local", "SSH"})
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(mode), name);
  pack(codexPage, label("Codex connection"));
  pack(codexPage, mode);
  auto stack = gtk_stack_new();
  gtk_stack_set_homogeneous(GTK_STACK(stack), false);
  pack(codexPage, stack);
  auto section = [stack](const char *id) {
    auto content = box(true, 8);
    gtk_stack_add_named(GTK_STACK(stack), content, id);
    return content;
  };
  b = section("cloud");
  constexpr int returnCloud = 18;
  if (win && providers::current != providers::Cloud && !str(config,"auth_token").empty())
    button(b, "Return to CloudCLI", [d]{ gtk_dialog_response(GTK_DIALOG(d), returnCloud); });
  pack(b, label("Sign in to the CloudCLI server that runs Codex."));
  auto field = [&](string name, string key) {
    pack(b, label(name));
    auto e = gtk_entry_new();
    gtk_entry_set_width_chars(GTK_ENTRY(e), 40);
    if (!key.empty())
      gtk_entry_set_text(GTK_ENTRY(e), str(config, key.c_str()).c_str());
    gtk_entry_set_activates_default(GTK_ENTRY(e), true);
    pack(b, e);
    return e;
  };
  auto saved = logins::list(config);
  auto picker = gtk_combo_box_text_new();
  pack(b, label("Saved logins"));
  pack(b, picker);
  gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(picker),
                                 "New CloudCLI login");
  for (const auto &row : saved)
    gtk_combo_box_text_append_text(
        GTK_COMBO_BOX_TEXT(picker),
        (str(row, "username") + "  ·  " + str(row, "url")).c_str());
  auto url = field("CloudCLI server URL", "url"),
       user = field("Username", "username"), pw = field("Password", "");
  gtk_entry_set_visibility(GTK_ENTRY(pw), false);
  gtk_entry_set_input_purpose(GTK_ENTRY(pw), GTK_INPUT_PURPOSE_PASSWORD);
  auto forget = button(b, "Forget saved login", [d] {
    gtk_dialog_response(GTK_DIALOG(d), GTK_RESPONSE_REJECT);
  });
  auto err = label("");
  auto choice = [picker] {
    return gtk_combo_box_get_active(GTK_COMBO_BOX(picker)) - 1;
  };
  action(picker, "changed", [&, choice] {
    int i = choice();
    bool known = i >= 0;
    gtk_entry_set_text(GTK_ENTRY(url),
                       known ? str(saved[i], "url").c_str() : "");
    gtk_entry_set_text(GTK_ENTRY(user),
                       known ? str(saved[i], "username").c_str() : "");
    gtk_entry_set_text(GTK_ENTRY(pw), "");
    gtk_entry_set_placeholder_text(
        GTK_ENTRY(pw), known ? "Leave blank to use saved login" : "");
    gtk_widget_set_sensitive(
        forget, known && (i != 0 || str(config, "auth_token").empty()));
    gtk_label_set_text(GTK_LABEL(err), "");
  });
  gtk_combo_box_set_active(GTK_COMBO_BOX(picker), saved.empty() ? 0 : 1);
  if (saved.empty()) {
    gtk_entry_set_text(GTK_ENTRY(url), str(config, "url").c_str());
    gtk_entry_set_text(GTK_ENTRY(user), str(config, "username").c_str());
  }
  if (win)
    pack(b, label("Open accounts stay in separate tabs."));
  gtk_label_set_max_width_chars(GTK_LABEL(err), 44);
  gtk_label_set_line_wrap(GTK_LABEL(err), true);
  pack(codexPage, err);
  auto local = section("local");
  pack(local, label("Run Codex CLI on this computer."));
  pack(local, label("Starting folder"));
  auto folder = gtk_entry_new();
  gtk_entry_set_placeholder_text(GTK_ENTRY(folder), "Home folder");
  gtk_entry_set_text(GTK_ENTRY(folder), direct::directory.c_str());
  pack(local, folder);
  if (direct::executable(false).empty())
    pack(local, label("Install codex on PATH or in ~/.local/bin."));
  auto remote = section("ssh");
  SSHLoginForm sshForm(remote,direct::host,direct::port,direct::passwordAuth);
  auto host=sshForm.host, port=sshForm.port, sshPassword=sshForm.password;
  pack(remote, label("Install Codex CLI on the remote host."));
  for (auto entry : {folder, host, port})
    gtk_entry_set_activates_default(GTK_ENTRY(entry), true);
  constexpr int directLogin = 17;
  button(local, "Sign in with ChatGPT", [d]{ gtk_dialog_response(GTK_DIALOG(d), directLogin); });
  button(remote, "Sign in to remote Codex with a device code", [d]{ gtk_dialog_response(GTK_DIALOG(d), directLogin); });
  auto change = [=] {
    int index = gtk_combo_box_get_active(GTK_COMBO_BOX(mode));
    gtk_stack_set_visible_child_name(GTK_STACK(stack), index == 1 ? "local" : index == 2 ? "ssh" : "cloud");
    auto submit = gtk_dialog_get_widget_for_response(GTK_DIALOG(d), GTK_RESPONSE_OK);
    gtk_button_set_label(GTK_BUTTON(submit), index == 1 ? "Open Codex" : index == 2 ? "Connect" : "Sign in");
    gtk_label_set_text(GTK_LABEL(err), "");
  };
  action(mode, "changed", change);
  GtkWidget *profiles = nullptr;
  constexpr int useHermes = 10, setupHermes = 11, useCopilot = 12,
                setupCopilot = 13, deviceCopilot = 14, useGoogle = 15, setupGoogle = 16,
                useFreebuff = 20, setupFreebuff = 21, useClaude = 22, setupClaude = 23;
  auto localButton = [d](GtkWidget *panel, const char *title, int response) {
    button(panel, title,
           [d, response] { gtk_dialog_response(GTK_DIALOG(d), response); });
  };
  if (allowLocal && !hermes::executable().empty()) {
    auto panel = page("Hermes");
    pack(panel, label("Local Hermes profile"));
    profiles = gtk_combo_box_text_new();
    pack(panel, profiles);
    for (auto &name : hermes::profiles())
      gtk_combo_box_text_append(GTK_COMBO_BOX_TEXT(profiles), name.c_str(),
                                name.c_str());
    gtk_combo_box_set_active_id(GTK_COMBO_BOX(profiles),
                                hermes::activeProfile().c_str());
    localButton(panel, "Use profile", useHermes);
    localButton(panel, "Sign in with Hermes", setupHermes);
    pack(panel, label("Hermes manages model providers and credentials."));
  }
  if (allowLocal && !claude::executable().empty()) {
    auto panel = page("Claude");
    pack(panel, label("Claude Code"));
    localButton(panel, "Open Claude", useClaude);
    localButton(panel, "Sign in with Claude", setupClaude);
    pack(panel, label("Claude Code manages your account. After signing in, choose New Claude."));
  }
  if (allowLocal && !freebuff::executable().empty()) {
    auto panel = page("Freebuff");
    pack(panel, label("Freebuff CLI"));
    localButton(panel, "Open Freebuff", useFreebuff);
    localButton(panel, "Sign in with Freebuff", setupFreebuff);
    pack(panel, label("Freebuff manages its own account and model provider."));
  }
  if (allowLocal && !gemini::executable().empty()) {
    auto panel = page("Gemini");
    pack(panel, label("Google Antigravity CLI"));
    localButton(panel, "Open Gemini", useGoogle);
    localButton(panel, "Sign in with Google in browser", setupGoogle);
    pack(panel, label("After sign-in, choose New Gemini."));
  }
  if (allowLocal && !hermes::executable(true).empty()) {
    auto panel = page("Copilot");
    pack(panel, label("GitHub Copilot CLI"));
    localButton(panel, "Use current GitHub account", useCopilot);
    localButton(panel, "Sign in with GitHub in browser", setupCopilot);
    localButton(panel, "Use device code", deviceCopilot);
    pack(panel, label("Use /user in Copilot to switch GitHub accounts."));
  }
  constexpr int openSSH = 19;
  if (allowLocal && !direct::executable(true).empty()) {
    auto panel = page("SSH");
    pack(panel, label("Connect directly with OpenSSH."));
    pack(panel, label("Choose a shell, Codex, Hermes, Copilot or Gemini."));
    localButton(panel, "Choose SSH connection…", openSSH);
  }
  gtk_notebook_set_show_tabs(GTK_NOTEBOOK(tabs),
                             gtk_notebook_get_n_pages(GTK_NOTEBOOK(tabs)) > 1);
  g_signal_connect(
      tabs, "switch-page",
      G_CALLBACK(+[](GtkNotebook *, GtkWidget *, guint index, gpointer dlg) {
        auto submit = gtk_dialog_get_widget_for_response(GTK_DIALOG(dlg),
                                                         GTK_RESPONSE_OK);
        gtk_widget_set_visible(submit, index == 0);
        gtk_widget_set_sensitive(submit, index == 0);
      }),
      d);
  gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_OK);
  gtk_widget_show_all(d);
  gtk_combo_box_set_active(GTK_COMBO_BOX(mode), direct::choice == providers::SSH ? 2 :
                           direct::choice == providers::Native ? 1 : 0);
  gtk_widget_grab_focus(direct::choice == providers::SSH ? host :
                        direct::choice == providers::Native ? folder : text(url).empty()    ? url
                        : text(user).empty() ? user
                                             : pw);
  bool ok = false;
  int response;
  while (true) {
    response = gtk_dialog_run(GTK_DIALOG(d));
    if (response == openSSH) {
      if (!sshDialog(GTK_WINDOW(d))) {
        auto last = config.value("codex_ssh", J::object());
        sshForm.reload(str(last,"host"),str(last,"port"),last.value("password_auth",false));
        continue;
      }
      ok = true;
      break;
    }
    if (response == returnCloud) {
      direct::choice = providers::Cloud;
      ok = true;
      break;
    }
    int selected = gtk_combo_box_get_active(GTK_COMBO_BOX(mode));
    if (selected && (response == GTK_RESPONSE_OK || response == directLogin)) {
      bool ssh = selected == 2;
      bool password = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(sshPassword));
      try {
        if (direct::executable(ssh).empty())
          throw runtime_error(ssh ? "OpenSSH was not found." : "Install Codex CLI and reopen NeuralDeck.");
        auto next = config;
        if (ssh) {
          if (!direct::validHost(text(host)) || !direct::validPort(text(port)))
            throw runtime_error("Enter an SSH alias or user@host and an optional port from 1 to 65535.");
          sshForm.store(next);
        } else {
          auto path = text(folder);
          if (!path.empty() && (!fs::path(path).is_absolute() || !fs::is_directory(path)))
            throw runtime_error("Choose an existing absolute folder or leave it empty.");
          next["codex_directory"] = path;
        }
        bool replace = response == directLogin || (ssh ?
            direct::host != text(host) || direct::port != text(port) || direct::passwordAuth != password ||
            sshProfiles::secret(config,text(host),text(port)) != text(sshForm.entry) :
            direct::directory != text(folder));
        if (win && replace && !confirmReplacement(GTK_WINDOW(d), ssh ? providers::SSH : providers::Native))
          continue;
        swap(config, next);
        try { save(); } catch (...) { swap(config, next); throw; }
        if (ssh) {
          direct::host = text(host);
          direct::port = text(port);
          direct::passwordAuth = password;
        } else direct::directory = text(folder);
        direct::choice = ssh ? providers::SSH : providers::Native;
        direct::signingIn = response == directLogin;
        if (!win) providers::current = direct::choice;
        ok = true;
        break;
      } catch (const exception &e) {
        gtk_label_set_text(GTK_LABEL(err), e.what());
        continue;
      }
    }
    if (response != GTK_RESPONSE_OK && response != GTK_RESPONSE_REJECT)
      break;
    try {
      int i = choice();
      if (response == GTK_RESPONSE_REJECT) {
        int index = i - (str(config, "auth_token").empty() ? 0 : 1);
        if (index < 0)
          continue;
        auto open = openAccounts();
        if (find(open.begin(), open.end(), cloudKey(saved[i])) != open.end())
          throw runtime_error("Close this account tab before forgetting its login.");
        auto old = config;
        config.at("saved_logins").erase(size_t(index));
        try {
          save();
        } catch (...) {
          config = old;
          throw;
        }
        gtk_combo_box_set_active(GTK_COMBO_BOX(picker), 0);
        gtk_combo_box_text_remove(GTK_COMBO_BOX_TEXT(picker), i + 1);
        saved.erase(size_t(i));
        continue;
      }
      auto address = text(url);
      while (!address.empty() && address.back() == '/')
        address.pop_back();
      g_autoptr(GUri) uri =
          g_uri_parse(address.c_str(), G_URI_FLAGS_NONE, nullptr);
      if (!uri || !g_uri_get_host(uri) || g_uri_get_userinfo(uri) ||
          g_uri_get_query(uri) || g_uri_get_fragment(uri) ||
          !(address.starts_with("https://") || address.starts_with("http://")))
        throw runtime_error("Enter a valid http:// or https:// address.");
      bool reuse = i >= 0 && text(pw).empty() &&
                   logins::matches(saved[i], address, text(user));
      if (text(user).empty() || (!reuse && text(pw).empty()))
        throw runtime_error("Enter your username and password.");
      if (address.starts_with("http://") &&
          string(g_uri_get_host(uri)) != "localhost" &&
          string(g_uri_get_host(uri)) != "127.0.0.1") {
        auto warn = gtk_message_dialog_new(
            GTK_WINDOW(d), GTK_DIALOG_MODAL, GTK_MESSAGE_WARNING,
            GTK_BUTTONS_YES_NO,
            "HTTP sends credentials unencrypted. Continue?");
        int answer = gtk_dialog_run(GTK_DIALOG(warn));
        gtk_widget_destroy(warn);
        if (answer != GTK_RESPONSE_YES)
          continue;
      }
      g_autoptr(SoupMessage) msg =
          reuse ? request("POST", address + "/api/auth/refresh", J::object(),
                          false)
                : request("POST", address + "/api/auth/login",
                          {{"username", text(user)}, {"password", text(pw)}},
                          false);
      if (reuse)
        soup_message_headers_replace(
            soup_message_get_request_headers(msg), "Authorization",
            ("Bearer " + str(saved[i], "auth_token")).c_str());
      gtk_entry_set_text(GTK_ENTRY(pw), "");
      gtk_label_set_text(GTK_LABEL(err), "Signing in…");
      for (auto field : {url, user, pw, picker, forget})
        gtk_widget_set_sensitive(field, false);
      gtk_widget_set_sensitive(tabs, false);
      gtk_dialog_set_response_sensitive(GTK_DIALOG(d), GTK_RESPONSE_OK, false);
      g_autoptr(GCancellable) cancel = g_cancellable_new();
      struct Result {
        GtkWidget *dialog;
        GBytes *bytes = nullptr;
        GError *error = nullptr;
        bool done = false;
      };
      Result result{d};
      soup_session_send_and_read_async(
          http, msg, 0, cancel,
          [](GObject *source, GAsyncResult *res, gpointer data) {
            auto &result = *static_cast<Result *>(data);
            result.bytes = soup_session_send_and_read_finish(
                SOUP_SESSION(source), res, &result.error);
            result.done = true;
            if (result.dialog)
              gtk_dialog_response(GTK_DIALOG(result.dialog),
                                  GTK_RESPONSE_APPLY);
          },
          &result);
      int response = gtk_dialog_run(GTK_DIALOG(d));
      result.dialog = nullptr;
      if (response != GTK_RESPONSE_APPLY) {
        g_cancellable_cancel(cancel);
        while (!result.done)
          g_main_context_iteration(nullptr, true);
        if (result.bytes)
          g_bytes_unref(result.bytes);
        g_clear_error(&result.error);
        break;
      }
      for (auto field : {url, user, pw, picker, forget})
        gtk_widget_set_sensitive(field, true);
      gtk_widget_set_sensitive(
          forget, i >= 0 && (i != 0 || str(config, "auth_token").empty()));
      gtk_widget_set_sensitive(tabs, true);
      gtk_dialog_set_response_sensitive(GTK_DIALOG(d), GTK_RESPONSE_OK, true);
      g_autoptr(GBytes) bytes = result.bytes;
      auto r = decode(msg, bytes, result.error);
      if (str(r, "token").empty())
        throw runtime_error("No login token received.");
      auto old = config;
      config = logins::activate(old, address, text(user), str(r, "token"));
      try {
        save();
      } catch (...) {
        config = old;
        throw;
      }
      unread::active.clear();
      ++account;
      direct::choice = providers::Cloud;
      ok = true;
      break;
    } catch (const exception &e) {
      gtk_label_set_text(GTK_LABEL(err), e.what());
      gtk_entry_set_text(GTK_ENTRY(pw), "");
      gtk_widget_grab_focus(pw);
    }
  }
  if (!ok && allowLocal && (response == useGoogle || response == setupGoogle)) {
    hermes::setup = response == setupGoogle;
    providers::current = providers::Gemini;
    ok = true;
  }
  if (!ok && profiles && (response == useHermes || response == setupHermes)) {
    if (auto id = gtk_combo_box_get_active_id(GTK_COMBO_BOX(profiles)))
      hermes::profile = id;
    hermes::setup = response == setupHermes;
    providers::current = providers::Hermes;
    ok = true;
  }
  if (!ok && allowLocal && (response == useClaude || response == setupClaude)) {
    hermes::setup = response == setupClaude;
    providers::current = providers::Claude;
    ok = true;
  }
  if (!ok && allowLocal && (response == useFreebuff || response == setupFreebuff)) {
    hermes::setup = response == setupFreebuff;
    providers::current = providers::Freebuff;
    ok = true;
  }
  if (!ok && allowLocal &&
      (response == useCopilot || response == setupCopilot || response == deviceCopilot)) {
    providers::deviceCode = response == deviceCopilot;
    hermes::setup = response != useCopilot;
    providers::current = providers::Copilot;
    ok = true;
  }
  gtk_widget_destroy(d);
  return ok;
}

int main(int argc, char **argv) {
  try {
    umask(0077);
    if (argc == 5 && string(argv[1]) == "--shell") {
      sigset_t signals;
      sigemptyset(&signals);
      sigaddset(&signals, SIGWINCH);
      pthread_sigmask(SIG_BLOCK, &signals, nullptr);
    }
    homeDir = fs::canonical("/proc/self/exe").parent_path();
    if (auto root = getenv("NEURALDECK_APPDIR"))
      homeDir = root;
    else if (!fs::exists(homeDir / "themes") &&
             fs::exists(homeDir.parent_path() / "themes"))
      homeDir = homeDir.parent_path();
    configFile = homeDir / "config.json";
#ifdef NEURALDECK_APPIMAGE
    // The mounted AppImage only holds read-only program and theme files.
    configFile = fs::path(g_get_user_config_dir()) / "neuraldeck/config.json";
    fs::create_directories(configFile.parent_path());
    const auto previous = fs::path(g_get_user_config_dir()) / "cloudcodex/config.json";
    if (!fs::exists(configFile) && fs::is_regular_file(previous))
      fs::copy_file(previous, configFile, fs::copy_options::skip_existing);
#endif
    config = J::parse(ifstream(configFile), nullptr, false);
    if (!config.is_object())
      config = J::object();
    unlockConfig();
    http = soup_session_new();
    soup_session_set_timeout(http, 20);
    soup_session_set_user_agent(http, "Mozilla/5.0 (X11; Linux x86_64; "
                                      "rv:145.0) Gecko/20100101 Firefox/145.0");
    if (argc == 5 && string(argv[1]) == "--shell") {
      if (auto expected = getenv("NEURALDECK_EXPECTED_ACCOUNT");
          expected && J(cloudKey(config)).dump() != expected)
        throw runtime_error("Account changed during launch. Reopen this terminal.");
      return shell(argc, argv);
    }
    auto fonts = homeDir / "themes/fonts";
    if (fs::exists(fonts))
      FcConfigAppFontAddDir(nullptr, (const FcChar8 *)fonts.c_str());
    g_set_prgname("neuraldeck");
    g_set_application_name("NeuralDeck");
    gtk_init(&argc, &argv);
    setApplicationIcon();
    direct::directory = str(config, "codex_directory");
    if (config.contains("codex_ssh")) {
      direct::host = str(config["codex_ssh"], "host");
      direct::port = str(config["codex_ssh"], "port");
      direct::passwordAuth = config["codex_ssh"].value("password_auth", false);
    }
    bool signin =
        str(config, "auth_token").empty() || str(config, "url").empty();
    for (int i = 1; i < argc; i++) {
      string arg = argv[i];
      if (arg == "--local" || arg == "--ssh") {
        bool ssh = arg == "--ssh";
        if (direct::executable(ssh).empty()) throw runtime_error(ssh ? "OpenSSH not found" : "Codex CLI not found");
        if (ssh) {
          if (++i >= argc || !direct::validHost(argv[i])) throw runtime_error("Expected an SSH destination");
          direct::host = argv[i];
          direct::port.clear();
          direct::passwordAuth = false;
        }
        providers::current = direct::choice = ssh ? providers::SSH : providers::Native;
      } else if (arg == "--port" && i+1 < argc && direct::ssh()) {
        direct::port = argv[++i];
        if (!direct::validPort(direct::port)) throw runtime_error("Invalid SSH port");
      } else if (arg == "--ssh-password" && direct::ssh()) {
        direct::passwordAuth = true;
      } else if (arg == "--ssh-app" && direct::ssh() && i+1 < argc) {
        string app = argv[++i];
        if (app == "shell") providers::current = providers::Shell;
        else if (app == "hermes") providers::current = providers::RemoteHermes;
        else if (app == "gemini") providers::current = providers::RemoteGemini;
        else if (app == "copilot") providers::current = providers::RemoteCopilot;
        else if (app == "codex") providers::current = providers::SSH;
        else throw runtime_error("Expected shell, codex, hermes, copilot or gemini");
      } else if (arg == "--gemini") {
        if (gemini::executable().empty()) throw runtime_error("Antigravity CLI not found");
        providers::current = providers::Gemini;
      } else if (arg == "--copilot") {
        if (hermes::executable(true).empty())
          throw runtime_error("Copilot CLI not found");
        providers::current = providers::Copilot;
      } else if (arg == "--hermes") {
        if (hermes::executable().empty())
          throw runtime_error("Hermes not found in PATH or ~/.local/bin");
        providers::current = providers::Hermes;
      } else if (arg == "--claude") {
        if (claude::executable().empty())
          throw runtime_error("Claude CLI not found in PATH or ~/.local/bin");
        providers::current = providers::Claude;
      } else if (arg == "--freebuff") {
        if (freebuff::executable().empty())
          throw runtime_error("Freebuff CLI not found in PATH or ~/.local/bin");
        providers::current = providers::Freebuff;
      } else if (arg == "--login")
        signin = true;
      else if (arg == "--project" && i + 1 < argc) {
        if (providers::claude()) claude::directory = argv[++i];
        else if (direct::enabled()) direct::directory = argv[++i];
        else config["project"] = argv[++i];
      }
      else {
        cout << "neuraldeck [--login | --local | --ssh HOST [--port PORT] [--ssh-password] [--ssh-app shell|codex|hermes|copilot|gemini] | --hermes | --claude | --freebuff | --copilot | --gemini] [--project PATH]"
             << endl;
        return 0;
      }
    }
    if (providers::claude() && !claude::directory.empty() &&
        (!fs::path(claude::directory).is_absolute() || !fs::is_directory(claude::directory)))
      throw runtime_error("Choose an existing absolute Claude project folder.");
    if (providers::current == providers::Native && !direct::directory.empty() &&
        (!fs::path(direct::directory).is_absolute() || !fs::is_directory(direct::directory)))
      throw runtime_error("Choose an existing absolute starting folder.");
    if (providers::local())
      return desktop();
    if (!signin) {
      try {
        auto token = str(config, "auth_token");
        if (authRefresh::expiry(token) < time(nullptr) + 86400) {
          auto r = syncRequest("POST", str(config, "url") + authRefresh::endpoint,
                               J::object(), true);
          if (str(r, "token").empty())
            throw runtime_error("Sign in again");
          config["auth_token"] = r["token"];
          save();
        }
      } catch (const exception &) {
        signin = true;
      }
    }
    if (signin && !login(true))
      return 0;
    if (!signin && argc > 1)
      save();
    return desktop();
  } catch (const exception &e) {
    fail(e.what());
    return 1;
  }
}
