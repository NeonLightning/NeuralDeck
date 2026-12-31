#pragma once
#include "hermes.hpp"
namespace hermes {
struct Owned {
  HANDLE h = nullptr;
  Owned() = default;
  Owned(const Owned &) = delete;
  void reset() {
    if (h)
      CloseHandle(exchange(h, nullptr));
  }
  ~Owned() { reset(); }
};
struct Console;
inline shared_ptr<Console> consoles[providers::Count];
inline auto &running(providers::Id id = providers::current) {
  return consoles[id];
}
inline bool any() {
  return consoles[providers::Claude] || consoles[providers::Hermes] || consoles[providers::Freebuff] || consoles[providers::Copilot];
}
void receive(providers::Id, string);
struct Console {
  string sessionId;
  Owned input, output, process;
  HANDLE pc = nullptr;
  HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
  using Create = HRESULT(WINAPI *)(COORD, HANDLE, HANDLE, DWORD, HANDLE *);
  using Close = void(WINAPI *)(HANDLE);
  using Resize = HRESULT(WINAPI *)(HANDLE, COORD);
  Close close = symbol<Close>(kernel, "ClosePseudoConsole");
  Resize resize = symbol<Resize>(kernel, "ResizePseudoConsole");
  mutex lock;
  condition_variable ready;
  deque<string> queue;
  atomic_bool stopped = false;

  void send(string data) {
    lock_guard guard(lock);
    if (!stopped) {
      queue.push_back(move(data));
      ready.notify_one();
    }
  }
  void stop() {
    {
      lock_guard guard(lock);
      if (stopped.exchange(true))
        return;
    }
    ready.notify_all();
    if (pc) {
      auto handle = exchange(pc, nullptr);
      thread(close, handle).detach();
    }
  }
  ~Console() {
    if (pc)
      close(pc);
  }
  void launch(COORD size, string id, bool setup) {
    bool github = providers::copilot();
    bool freebuffAgent = providers::freebuff();
    auto exe = providers::claude() ? claudeExe() : github ? copilotExe() : freebuffAgent ? freebuffExe() : executable();
    check(!exe.empty(), "Local CLI executable not found");
    Owned in, out;
    check(CreatePipe(&in.h, &input.h, nullptr, 0) &&
              CreatePipe(&output.h, &out.h, nullptr, 0),
          "Cannot create terminal pipes");
    auto create = symbol<Create>(kernel, "CreatePseudoConsole");
    check(SUCCEEDED(create(size, in.h, out.h, 0, &pc)),
          "Windows could not open ConPTY");
    in.reset();
    out.reset();
    SIZE_T bytes = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
    vector<unsigned char> buffer(bytes);
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof(si);
    si.lpAttributeList =
        reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(buffer.data());
    check(InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &bytes),
          "Cannot create terminal attributes");
    unique_ptr<remove_pointer_t<LPPROC_THREAD_ATTRIBUTE_LIST>,
               decltype(&DeleteProcThreadAttributeList)>
        attrs(si.lpAttributeList, DeleteProcThreadAttributeList);
    check(UpdateProcThreadAttribute(
              si.lpAttributeList, 0,
              ProcThreadAttributeValue(22, FALSE, TRUE, FALSE), pc, sizeof(pc),
              nullptr, nullptr),
          "Cannot attach ConPTY");
    auto line = L"\"" + exe.wstring() + L"\"";
    if (providers::current == providers::Hermes)
      line += L" --profile " + wide(profile);
    if (setup)
      line += providers::claude() ? L" auth login" : freebuffAgent ? L" login"
            : github ? (providers::deviceCode ? L" login --device-code" : L" login --web-flow")
                     : L" model";
    else if (!id.empty()) {
      check(id.find_first_of("\"\\\r\n") == string::npos, "Invalid session ID");
      line += (freebuffAgent ? L" --continue \"" : L" --resume \"") + wide(id) + L"\"";
    }
    PROCESS_INFORMATION pi{};
    auto dir = env(L"USERPROFILE");
    if ((providers::claude() || freebuffAgent) && !id.empty()) {
      auto project = providers::claude() ? claudeData::project(claudeRoot(), id) : freebuffProject(id);
      if (!project.empty())
        dir = fs::path(wide(project));
    }
    check(CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE,
                         EXTENDED_STARTUPINFO_PRESENT, nullptr, dir.c_str(),
                         &si.StartupInfo, &pi),
          "Could not start local CLI");
    process.h = pi.hProcess;
    CloseHandle(pi.hThread);
  }
};
inline void start(int cols, int rows, string id, bool setup) {
  auto c = make_shared<Console>();
  c->sessionId = id;
  c->launch({SHORT(cols), SHORT(rows)}, id, setup);
  auto provider = providers::current;
  running() = c;
  thread([c, provider] {
    char buf[16384];
    DWORD n;
    while (ReadFile(c->output.h, buf, sizeof(buf), &n, nullptr) && n) {
      if (!c->stopped)
        post([c, provider, s = string(buf, n)] {
          if (running(provider) == c)
            receive(provider, s);
        });
    }
  }).detach();
  thread([c, provider] {
    for (;;) {
      unique_lock guard(c->lock);
      c->ready.wait(guard, [&] { return c->stopped || !c->queue.empty(); });
      if (c->stopped)
        return;
      auto data = move(c->queue.front());
      c->queue.pop_front();
      guard.unlock();
      DWORD n;
      for (size_t i = 0; i < data.size(); i += n)
        if (!WriteFile(c->input.h, data.data() + i, DWORD(data.size() - i), &n,
                       nullptr) ||
            !n)
          return;
    }
  }).detach();
  thread([c, provider] {
    WaitForSingleObject(c->process.h, INFINITE);
    post([c, provider] {
      if (running(provider) == c) {
        c->stop();
        running(provider).reset();
        if (providers::current == provider)
          status("Terminal exited · start a new session");
      }
    });
  }).detach();
}
} // namespace hermes
