#pragma once
#include "ssh_profiles.hpp"
#include "ui.hpp"

struct SSHLoginForm {
  GtkWidget *picker = gtk_combo_box_text_new(), *host = gtk_entry_new(),
            *port = gtk_entry_new(), *password, *entry = gtk_entry_new(),
            *forget;
  J rows;
  bool loading = false;
  SSHLoginForm(GtkWidget *parent, string h, string p, bool enabled) {
    auto line = box();
    pack(parent, label("Saved SSH logins"));
    pack(parent, line);
    pack(line, picker, true);
    forget = button(line, "Forget", [this] { removeSelected(); });
    gtk_entry_set_placeholder_text(GTK_ENTRY(host),
                                   "user@host or SSH config alias");
    gtk_entry_set_placeholder_text(GTK_ENTRY(port), "Port (optional)");
    pack(parent, host);
    pack(parent, port);
    password = sshPasswordOption(parent, enabled);
    gtk_entry_set_visibility(GTK_ENTRY(entry), false);
    gtk_entry_set_input_purpose(GTK_ENTRY(entry), GTK_INPUT_PURPOSE_PASSWORD);
    gtk_entry_set_placeholder_text(GTK_ENTRY(entry),
                                   "Leave empty to prompt in the terminal");
    pack(parent, entry);
    pack(parent,
         label("Logins and passwords are saved encrypted on Connect."));
    for (auto w : {host, port, entry})
      gtk_entry_set_activates_default(GTK_ENTRY(w), true);
    action(picker, "changed", [this] {
      if (loading)
        return;
      auto index = gtk_combo_box_get_active(GTK_COMBO_BOX(picker));
      auto row = index > 0 ? rows.at(index - 1) : J::object();
      select(str(row, "host"), str(row, "port"),
             row.value("password_auth", false));
    });
    for (auto w : {host, port})
      action(w, "changed", [this] {
        if (loading)
          return;
        loading = true;
        gtk_combo_box_set_active(GTK_COMBO_BOX(picker), 0);
        gtk_widget_set_sensitive(forget, false);
        gtk_entry_set_text(GTK_ENTRY(entry), "");
        loading = false;
      });
    action(password, "toggled", [this] {
      gtk_widget_set_sensitive(entry, usesPassword());
      if (!usesPassword())
        gtk_entry_set_text(GTK_ENTRY(entry), "");
    });
    reload(h, p, enabled);
  }
  bool usesPassword() const {
    return gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(password));
  }
  void select(string h, string p, bool enabled) {
    loading = true;
    gtk_entry_set_text(GTK_ENTRY(host), h.c_str());
    gtk_entry_set_text(GTK_ENTRY(port), p.c_str());
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(password), enabled);
    gtk_widget_set_sensitive(entry, enabled);
    gtk_widget_set_sensitive(
        forget, gtk_combo_box_get_active(GTK_COMBO_BOX(picker)) > 0);
    gtk_entry_set_text(GTK_ENTRY(entry),
                       enabled ? sshProfiles::secret(config, h, p).c_str()
                               : "");
    loading = false;
  }
  void reload(string h, string p, bool enabled) {
    loading = true;
    rows = sshProfiles::list(config);
    auto combo = GTK_COMBO_BOX_TEXT(picker);
    gtk_combo_box_text_remove_all(combo);
    gtk_combo_box_text_append_text(combo, "New SSH login");
    int index = 0;
    for (size_t i = 0; i < rows.size(); ++i) {
      auto &row = rows[i];
      auto name = str(row, "host"), service = str(row, "port");
      if (!service.empty())
        name += "  (port " + service + ")";
      gtk_combo_box_text_append_text(combo, name.c_str());
      if (sshProfiles::matches(row, h, p))
        index = i + 1;
    }
    gtk_combo_box_set_active(GTK_COMBO_BOX(combo), index);
    select(h, p, enabled);
  }
  void removeSelected() {
    if (gtk_combo_box_get_active(GTK_COMBO_BOX(picker)) <= 0)
      return;
    auto next = config;
    sshProfiles::update(next, text(host), text(port), false, "", true);
    swap(config, next);
    try {
      save();
    } catch (...) {
      swap(config, next);
      throw;
    }
    reload("", "", false);
  }
  void store(J &next) const {
    sshProfiles::update(next, text(host), text(port), usesPassword(),
                        text(entry));
  }
};
