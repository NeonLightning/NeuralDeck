"""Linux GUI regression test. Requires aiohttp, Xvfb, xdotool and dbus-run-session.

Run python3 tests/cloud_switch.py [path/to/NeuralDeck.AppImage] from the repository.
"""
import asyncio
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

from aiohttp import web


async def check(home, executable):
    fetches, starts, inputs = [], [], []
    sizes = {}
    rows = [dict(sessionId=str(i), sessionTitle=f"Test {i}", provider="codex",
                 projectDisplayName="Example") for i in range(8)]

    async def serve(request):
        name = request.path.split("/")[-1]
        if name == "shell":
            ws = web.WebSocketResponse()
            await ws.prepare(request)
            session = None
            async for message in ws:
                frame = message.json()
                if frame["type"] == "init":
                    session = frame["sessionId"]
                    if not frame["isPlainShell"]:
                        starts.append((session, frame["forceRestart"]))
                        sizes[session] = []
                        banner = "\033[36m[Reconnected to existing session]\033[0m\r\n"
                        await ws.send_json(dict(type="output", data=banner))
                        await ws.send_json(dict(type="output", data="\033[?1049hstatus line"))
                elif frame["type"] == "resize" and session in sizes:
                    sizes[session].append((frame["cols"], frame["rows"]))
                elif frame["type"] == "input":
                    inputs.append((session, frame["data"]))
            return ws
        if name == "recent":
            data = dict(conversations=rows, hasMore=False)
        elif name == "pinned":
            data = dict(sessions=[])
        elif name.isdigit():
            fetches.append(name)
            data = dict(project=dict(path="/demo"))
        else:
            data = dict(skills=[])
        return web.json_response(dict(success=True, token="demo", data=data))

    app = web.Application()
    app.router.add_route("*", "/{path:.*}", serve)
    runner = web.AppRunner(app)
    await runner.setup()
    await web.TCPSite(runner, "127.0.0.1", 0).start()
    url = f"http://127.0.0.1:{runner.addresses[0][1]}"
    config = json.dumps(dict(theme="terminal 80", url=url, username="fixture", auth_token="demo"))
    (home / "config/neuraldeck").mkdir(parents=True)
    (home / "runtime").mkdir(mode=0o700)
    (home / "themes").symlink_to(Path("themes").resolve())
    for file in ("config.json", "config/neuraldeck/config.json"):
        (home / file).write_text(config)
    env = dict(os.environ, HOME=str(home), XDG_CONFIG_HOME=str(home/"config"),
               XDG_RUNTIME_DIR=str(home/"runtime"), XDG_DATA_HOME=str(home/"data"),
               XDG_CACHE_HOME=str(home/"cache"), GDK_BACKEND="x11", APPIMAGE_EXTRACT_AND_RUN="1")
    env.pop("WAYLAND_DISPLAY", None)
    if executable.suffix != ".AppImage":
        env["NEURALDECK_APPDIR"] = str(home)
    script = """
        set -eu
        "$1" & pid=$!
        trap 'kill "$pid" 2>/dev/null || true' EXIT
        win=$(timeout 30 xdotool search --sync --onlyvisible --class neuraldeck | head -1)
        xdotool windowsize "$win" 1350 820 windowfocus "$win"
        sleep 2
        for y in 175 240 303 366 429 492 555 618 175 618; do
            xdotool mousemove 87 "$y" click 1
            sleep .5
            xdotool key x
            if [ "$y" = 175 ]; then
                xdotool mousemove 600 430 click 4
                sleep .2
                xdotool mousemove 600 430 click 5
            fi
        done
        sleep 1
        xdotool key F5
        sleep 1
    """
    try:
        await asyncio.to_thread(subprocess.run, [
            "xvfb-run", "-a", "-s", "-screen 0 1500x950x24", "dbus-run-session", "--",
            "bash", "-c", script, "cloud-switch", executable
        ], env=env, cwd=home, check=True, timeout=50)
        assert fetches == list("01234567"), fetches
        assert starts == [(sid, False) for sid in fetches], starts
        expected = []
        for sid in "0123456707":
            expected.append((sid, "x"))
            if sid == "0":
                expected.extend([(sid, "\033[5~"), (sid, "\033[6~")])
        assert inputs == expected, inputs
        for sid, frames in sizes.items():
            # F5 redraws only the last active session, without sending input.
            pairs = 2 if sid == "7" else 1
            cols, rows = frames[-1]
            redraw = [(cols - 1, rows - 1), (cols, rows)]
            assert frames[-2*pairs:] == redraw * pairs, (sid, frames)
            assert frames.count(redraw[0]) == pairs, (sid, frames)
        print("CloudCLI opened eight sessions once each and routed input correctly on return.")
    finally:
        await runner.cleanup()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as temp:
        asyncio.run(check(Path(temp), Path(sys.argv[1] if len(sys.argv) > 1 else "build/neuraldeck").resolve()))
