"""Run with xvfb-run -a dbus-run-session -- python3 tests/auth_refresh.py dist/*.AppImage."""
import asyncio,base64,json,os,sys,time,tempfile
from pathlib import Path
from aiohttp import web

async def test(home):
    tokens=["fixture"]
    sockets=[]
    active=[]
    async def handler(req):
        if req.path=="/api/auth/refresh":
            assert req.method=="POST" and req.headers["Authorization"]=="Bearer "+tokens[-1]
            exp=int(time.time())+(13 if len(tokens)==1 else 600000)
            payload=base64.urlsafe_b64encode(json.dumps({"exp":exp}).encode()).decode().rstrip("=")
            tokens.append("fixture."+payload+".test")
            return web.json_response({"token":tokens[-1]})
        if req.path=="/shell":
            sockets.append(req.headers["Authorization"])
            ws=web.WebSocketResponse()
            await ws.prepare(req)
            active.append(ws)
            async for msg in ws:
                pass
            return ws
        return web.json_response({"data":{"conversations":[],"skills":[],"sessions":[]}})
    app=web.Application()
    app.router.add_route("*","/{path:.*}",handler)
    runner=web.AppRunner(app)
    await runner.setup()
    await web.TCPSite(runner,"127.0.0.1",0).start()
    url=f"http://127.0.0.1:{runner.addresses[0][1]}"
    file=home/"config/neuraldeck/config.json"
    file.parent.mkdir(parents=True)
    file.write_text(json.dumps(dict(url=url,username="sample",auth_token=tokens[0],show_sessions=False)))
    (home/"runtime").mkdir(mode=0o700)
    env=dict(os.environ, HOME=str(home), XDG_CONFIG_HOME=str(home/"config"),XDG_RUNTIME_DIR=str(home/"runtime"),
        XDG_DATA_HOME=str(home/"data"),XDG_CACHE_HOME=str(home/"cache"),GDK_BACKEND="x11",APPIMAGE_EXTRACT_AND_RUN="1")
    for run in range(2):
        proc=await asyncio.create_subprocess_exec(str(Path(sys.argv[1]).resolve()),env=env,cwd=home,start_new_session=True)
        try:
            for i in range(120):
                if len(tokens)==3 and len(sockets)>2*run: break
                await asyncio.sleep(.25)
            await asyncio.sleep(.6)
            assert len(tokens)==3 and len(sockets)==2*run+1,(len(tokens),len(sockets))
            assert sockets[-1]=="Bearer "+tokens[run+1]
            if run==0:
                await active[0].close()
                await asyncio.sleep(.8)
                cmd=await asyncio.create_subprocess_exec("bash","-ec",
                    'win=$(xdotool search --onlyvisible --class neuraldeck | head -1); xdotool windowfocus "$win" key r')
                assert await cmd.wait()==0
                for _ in range(30):
                    if len(sockets)==2: break
                    await asyncio.sleep(.2)
                assert len(sockets)==2 and sockets[-1]=="Bearer "+tokens[-1]
            assert "credentials_v1" in json.loads(file.read_text()) and tokens[-1] not in file.read_text()
        finally:
            if proc.returncode is None: os.killpg(proc.pid,15)
            await proc.wait()
    await runner.cleanup()
    print("Hidden sidebar renewal, encrypted persistence, reconnect and restart passed")
with tempfile.TemporaryDirectory() as d:
    asyncio.run(test(Path(d)))
