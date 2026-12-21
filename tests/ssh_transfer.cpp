#include "../src/ssh_transfer.hpp"
#include <cassert>
using namespace files;
// By default run the remote Python helper locally. Pass a private master
// socket and a disposable remote folder to exercise a live OpenSSH connection.
int main(int argc, char **argv) {
  if (argc != 1 && argc != 3)
    return 2;
  g_autofree auto root = g_dir_make_tmp("nd-transfer-XXXXXX", nullptr);
  if (!root)
    return 1;
  fs::path dir(root);
  auto link = make_shared<direct::Connection>("ndtest", "46837");
  Location l{false, argc == 3 ? argv[2] : root, "/", link->socket};
  if (argc == 3) {
    if (symlink(argv[1], link->socket.c_str()))
      return 1;
  } else {
    ofstream(link->socket).close();
    ofstream(dir / "ssh")
        << "#!/bin/sh\nfor arg do :; done\nexec /bin/sh -c \"$arg\"\n";
    fs::permissions(dir / "ssh", fs::perms::owner_all);
    setenv("PATH", (dir.string() + ":/usr/bin:/bin").c_str(), 1);
    if (direct::executable(true) != dir / "ssh")
      return 1;
  }
  auto source = (dir / "source").string(), dest = (dir / "download").string();
  auto rejects = [](Transfer &t) {
    try {
      t.run();
    } catch (const runtime_error &) {
      return;
    }
    assert(false);
  };
  for (auto n : {0, 2097155}) {
    string bytes(n, '\0');
    for (int i = 0; i < n; i++)
      bytes[i] = char(i % 251);
    ofstream(source, ios::binary) << bytes;
    Entry e{"test ' $(echo hi) #.bin", false, uintmax_t(n)};
    Transfer up{link, l, e, source, true};
    Transfer aborted{link, l, e, source, true};
    g_cancellable_cancel(aborted.cancel);
    rejects(aborted);
    up.run();
    Transfer again{link, l, e, source, true};
    rejects(again);
    Transfer cancelled{link, l, e, dest, false};
    g_cancellable_cancel(cancelled.cancel);
    rejects(cancelled);
    assert(!fs::exists(dest));
    Transfer down{link, l, e, dest, false};
    down.run();

    ifstream in(dest, ios::binary);
    assert(in && string(istreambuf_iterator<char>(in), {}) == bytes);
    rejects(down);
    string replacement = "new content";
    ofstream(source, ios::binary) << replacement;
    Transfer replaceUp{link, l, e, source, true, true};
    replaceUp.run();
    e.size = replacement.size();
    Transfer failedReplace{link, l, e, dest, false, true};
    ++failedReplace.remote.size;
    rejects(failedReplace);
    ifstream unchanged(dest, ios::binary);
    assert(unchanged &&
           string(istreambuf_iterator<char>(unchanged), {}) == bytes);
    Transfer replaceDown{link, l, e, dest, false, true};
    replaceDown.run();
    ifstream after(dest, ios::binary);
    assert(after &&
           string(istreambuf_iterator<char>(after), {}) == replacement);
    fs::remove(dest);
    fs::create_symlink(source, dest);
    Transfer symlinked{link, l, e, dest, false, true};
    rejects(symlinked);
    assert(fs::is_symlink(dest));
    fs::remove(dest);
    Transfer changed{link, l, e, dest, false};
    changed.remote.size++;
    rejects(changed);
    assert(!fs::exists(dest));
    runSSH(link, l, Op::Delete, e, "");
  }
  fs::remove_all(dir);
  cout << "SSH transfers passed" << endl;
}
