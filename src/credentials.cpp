#include "client.hpp"
#include "unread.hpp"
#include <sodium.h>
namespace {
constexpr const char *fields[] = {"url", "username", "auth_token", "api_key", "codex_ssh", "codex_directory", "saved_logins", "hidden_ssh_sessions", unread::key};
constexpr size_t N = crypto_secretbox_NONCEBYTES, M = crypto_secretbox_MACBYTES;
struct Key {
  unsigned char bytes[crypto_secretbox_KEYBYTES];
  ~Key() { sodium_memzero(bytes, sizeof bytes); }
  explicit Key(bool create) {
    if (sodium_init() < 0)
      throw runtime_error("Cannot initialize libsodium");
    auto dir = fs::path(g_get_home_dir()) / ".local/share/neuraldeck";
    auto path = dir / "credentials.key";
    // Reuse the original key for existing portable and AppImage installs.
    const auto previous = dir.parent_path() / "cloudcodex/credentials.key";
    if (!fs::exists(path) && fs::is_regular_file(previous)) {
      fs::create_directories(dir);
      if (link(previous.c_str(), path.c_str()) != 0 && errno != EEXIST)
        path = previous;
    }
    if (create && !fs::exists(path)) {
      fs::create_directories(dir);
      string temp = (dir / "key.XXXXXX").string();
      int fd = mkstemp(temp.data());
      if (fd < 0)
        throw runtime_error("Unable to create local key");
      randombytes_buf(bytes, sizeof bytes);
      bool ok =
          write(fd, bytes, sizeof bytes) == sizeof bytes && fsync(fd) == 0;
      close(fd);
      if (ok)
        ok = link(temp.c_str(), path.c_str()) == 0 || errno == EEXIST;
      unlink(temp.c_str());
      if (!ok)
        throw runtime_error("Unable to store local key");
    }
    int fd = open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    struct stat st{};
    bool ok = fd >= 0 && fstat(fd, &st) == 0 && S_ISREG(st.st_mode) &&
              st.st_uid == getuid() && !(st.st_mode & 077) &&
              st.st_size == sizeof bytes &&
              read(fd, bytes, sizeof bytes) == sizeof bytes;
    if (fd >= 0)
      close(fd);
    if (!ok)
      throw runtime_error("Missing or unsafe NeuralDeck key");
  }
};
} // namespace
string sealedConfig() {
  J out = config, priv = J::object();
  out.erase("password");
  for (auto k : fields)
    if (out.contains(k)) {
      priv[k] = out[k];
      out.erase(k);
    }
  if (!priv.empty()) {
    Key key(true);
    auto plain = priv.dump();
    vector<unsigned char> payload(N + M + plain.size());
    randombytes_buf(payload.data(), N);
    if (crypto_secretbox_easy(payload.data() + N,
                              (const unsigned char *)plain.data(), plain.size(),
                              payload.data(), key.bytes))
      throw runtime_error("Encryption failed");
    g_autofree auto encoded = g_base64_encode(payload.data(), payload.size());
    out["credentials_v1"] = encoded;
  }
  return out.dump(2);
}
void unlockConfig() {
  bool legacy = config.erase("password") > 0;
  for (auto k : fields)
    legacy |= config.contains(k);
  if (config.contains("credentials_v1")) {
    auto encoded = str(config, "credentials_v1");
    config.erase("credentials_v1");
    for (auto k : fields)
      config.erase(k);
    try {
      Key key(false);
      gsize n = 0;
      g_autofree auto payload = g_base64_decode(encoded.c_str(), &n);
      if (n <= N + M)
        throw runtime_error("Invalid login");
      vector<unsigned char> raw(n - N - M);
      if (crypto_secretbox_open_easy(raw.data(), payload + N, n - N, payload,
                                     key.bytes))
        throw runtime_error("Invalid login");
      auto priv = J::parse(raw);
      for (auto k : fields)
        if (priv.contains(k))
          config[k] = priv[k];
    } catch (const exception &) {
      fail("Could not unlock NeuralDeck credentials. Sign in again.");
      return;
    }
  }
  if (legacy)
    save();
}

#include <future>
#include <mutex>
#include <optional>
namespace {
std::mutex lockPrefs;
std::optional<string> pending;
std::future<void> worker;
bool writing = false;
void drain() {
  for (;;) {
    string data;
    {
      lock_guard guard(lockPrefs);
      if (!pending) {
        writing = false;
        return;
      }
      data = move(*pending);
      pending.reset();
    }
    try {
      writeConfig(data);
    } catch (const exception &e) {
      fail(e.what());
      g_idle_add(
          [](gpointer) -> gboolean {
            status("Could not save preferences");
            return G_SOURCE_REMOVE;
          },
          nullptr);
    }
  }
}
} // namespace
void flushPreferences() {
  if (worker.valid())
    worker.get();
}
void savePreferences() {
  lock_guard guard(lockPrefs);
  pending = sealedConfig();
  if (!writing) {
    writing = true;
    worker = async(launch::async, drain);
  }
}
