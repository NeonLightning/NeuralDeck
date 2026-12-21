#pragma once
#include "ssh_files.hpp"
#include <array>
#include <atomic>
#include <cstdio>
#include <pthread.h>
#include <signal.h>

namespace files {
// A size check at each end catches interrupted transfers. Publish the
// completed temporary file only after checking the overwrite policy.
inline constexpr char transferScript[] = R"py(
import base64, json, os, stat, sys, tempfile
mode, path, size, overwrite = json.loads(base64.b64decode(sys.argv[1]))
try:
    if mode == "upload":
        original = os.lstat(path) if os.path.lexists(path) else None
        if original and not overwrite:
            raise FileExistsError()
        if original and not stat.S_ISREG(original.st_mode):
            raise ValueError()
        f = tempfile.NamedTemporaryFile(dir=os.path.dirname(path),delete=False)
        tmp = f.name
        try:
            with f:
                left = size
                while left:
                    chunk = sys.stdin.buffer.read(min(left, 131072))
                    if not chunk:
                        raise EOFError()
                    f.write(chunk)
                    left -= len(chunk)
                if sys.stdin.buffer.read(2) != b"!":
                    raise ValueError()
                f.flush()
                os.fsync(f.fileno())
            if original:
                current = os.lstat(path)
                if not os.path.samestat(current, original) or current.st_ctime_ns != original.st_ctime_ns:
                    raise ValueError()
                os.chmod(tmp, stat.S_IMODE(original.st_mode) & 0o777)
                os.replace(tmp, path)
                tmp = None
            else:
                os.link(tmp, path)
        finally:
            if tmp:
                os.unlink(tmp)
    else:
        fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
        with os.fdopen(fd, "rb") as f:
            info = os.fstat(fd)
            if not stat.S_ISREG(info.st_mode) or info.st_size != size:
                raise ValueError()
            while True:
                data = f.read(131072)
                if not data:
                    break
                sys.stdout.buffer.write(data)
except FileExistsError:
    sys.exit(41)
except Exception:
    sys.exit(42)
)py";

struct Transfer {
  shared_ptr<direct::Connection> link;
  Location location;
  Entry remote;
  string local;
  bool upload;
  bool overwrite = false;
  atomic<uintmax_t> total{0}, done{0};
  GCancellable *cancel = g_cancellable_new();
  ~Transfer() { g_object_unref(cancel); }
  void run() {
    if (!link || location.local || location.id != link->socket ||
        access(link->socket.c_str(), F_OK) || !location.path.starts_with('/') ||
        remote.directory || !valid(remote.name) ||
        !fs::path(local).is_absolute())
      throw runtime_error("Choose a regular file on a connected SSH session.");
    auto closeFile = [](FILE *f) { fclose(f); };
    unique_ptr<FILE, decltype(closeFile)> file;
    struct Temp {
      string path;
      ~Temp() {
        if (!path.empty())
          unlink(path.c_str());
      }
    } tmp;
    struct stat original{};
    bool replacing = false;
    uintmax_t size = remote.size;
    if (upload) {
      int fd =
          open(local.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
      if (fd < 0)
        throw runtime_error("Cannot open the local file.");
      file.reset(fdopen(fd, "rb"));
      if (!file) {
        close(fd);
        throw runtime_error("Cannot read the local file.");
      }
      struct stat st{};
      if (fstat(fd, &st) || !S_ISREG(st.st_mode))
        throw runtime_error("Select a regular file.");
      size = st.st_size;
    } else {
      replacing = lstat(local.c_str(), &original) == 0;
      if (replacing && (!overwrite || !S_ISREG(original.st_mode)))
        throw runtime_error("Cannot replace this local item.");
      string pattern =
          (fs::path(local).parent_path() / ".neuraldeck-XXXXXX").string();
      int fd = mkostemp(pattern.data(), O_CLOEXEC);
      if (fd < 0)
        throw runtime_error("Cannot write to this folder.");
      tmp.path = pattern;
      file.reset(fdopen(fd, "wb"));
      if (!file) {
        close(fd);
        throw runtime_error("Cannot open the temporary file.");
      }
    }
    if (g_cancellable_is_cancelled(cancel))
      throw runtime_error("Transfer cancelled.");
    total = size;
    auto data = Json::array({upload ? "upload" : "download",
                             join(location, remote.name), size, overwrite})
                    .dump();
    g_autofree char *encoded = g_base64_encode(
        reinterpret_cast<const guchar *>(data.data()), data.size());
    string command = string("python3 -c '") + transferScript + "' " + encoded;
    vector<string> args{direct::executable(true)};
    auto options = link->args(true);
    args.insert(args.end(), options.begin(), options.end());
    args.push_back(command);
    vector<const char *> argv;
    for (auto &arg : args)
      argv.push_back(arg.c_str());
    argv.push_back(nullptr);
    auto flags =
        GSubprocessFlags(G_SUBPROCESS_FLAGS_STDERR_SILENCE |
                         (upload ? G_SUBPROCESS_FLAGS_STDIN_PIPE |
                                       G_SUBPROCESS_FLAGS_STDOUT_SILENCE
                                 : G_SUBPROCESS_FLAGS_STDOUT_PIPE));
    g_autoptr(GSubprocess) process =
        g_subprocess_newv(argv.data(), flags, nullptr);
    if (!process)
      throw runtime_error("Could not start SSH.");
    try {
      array<unsigned char, 131072> buffer;
      if (upload) {
        // This worker exits after the transfer. A broken SSH pipe must not kill
        // the GUI.
        sigset_t signals;
        sigemptyset(&signals);
        sigaddset(&signals, SIGPIPE);
        pthread_sigmask(SIG_BLOCK, &signals, nullptr);
        auto stream = g_subprocess_get_stdin_pipe(process);
        while (auto n = fread(buffer.data(), 1, buffer.size(), file.get())) {
          if (done + n > size ||
              !g_output_stream_write_all(stream, buffer.data(), n, nullptr,
                                         cancel, nullptr))
            throw runtime_error("Upload failed. Check permissions and whether "
                                "the file exists.");
          done += n;
        }
        // An SSH disconnect can look like EOF. Commit only after a final
        // marker.
        if (ferror(file.get()) || done != size ||
            !g_output_stream_write_all(stream, "!", 1, nullptr, cancel,
                                       nullptr) ||
            !g_output_stream_close(stream, cancel, nullptr))
          throw runtime_error("Upload interrupted or source changed.");
      } else {
        auto stream = g_subprocess_get_stdout_pipe(process);
        for (;;) {
          auto n = g_input_stream_read(stream, buffer.data(), buffer.size(),
                                       cancel, nullptr);
          if (!n)
            break;
          if (n < 0 || done + n > size ||
              fwrite(buffer.data(), 1, n, file.get()) != size_t(n))
            throw runtime_error("Download interrupted or source changed.");
          done += n;
        }
      }
      if (!g_subprocess_wait(process, cancel, nullptr))
        throw runtime_error("Transfer interrupted.");
      if (g_subprocess_get_if_exited(process) &&
          g_subprocess_get_exit_status(process) == 41)
        throw runtime_error("Remote file already exists.");
      if (!g_subprocess_get_successful(process) || done != size)
        throw runtime_error(
            "Transfer failed. Refresh the folder and check permissions.");
      if (!upload) {
        if (fflush(file.get()) || fsync(fileno(file.get())))
          throw runtime_error("Failed to write download.");
        if (g_cancellable_is_cancelled(cancel))
          throw runtime_error("Transfer cancelled.");
        if (replacing) {
          struct stat current{};
          if (lstat(local.c_str(), &current) ||
              original.st_dev != current.st_dev ||
              original.st_ino != current.st_ino ||
              original.st_ctim.tv_sec != current.st_ctim.tv_sec ||
              original.st_ctim.tv_nsec != current.st_ctim.tv_nsec)
            throw runtime_error("Destination changed during download.");
          if (fchmod(fileno(file.get()), original.st_mode & 0777))
            throw runtime_error("Cannot restore destination permissions.");
        }
        if (renameat2(AT_FDCWD, tmp.path.c_str(), AT_FDCWD, local.c_str(),
                      replacing ? 0 : RENAME_NOREPLACE))
          throw runtime_error("Cannot save download. Check permissions or "
                              "choose another name.");
        tmp.path.clear();
      }
    } catch (...) {
      g_subprocess_force_exit(process);
      g_subprocess_wait(process, nullptr, nullptr);
      if (g_cancellable_is_cancelled(cancel))
        throw runtime_error("Transfer cancelled.");
      throw;
    }
  }
};
} // namespace files
