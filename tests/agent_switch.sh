#!/usr/bin/env bash
# Run inside Xvfb and dbus-run-session with python-gobject, AT-SPI and xdotool.
set -euo pipefail
root=$PWD
app=$(realpath "${1:-build/neuraldeck}")
d=$(mktemp -d)
pid=
trap 'if [[ -n "$pid" ]]; then kill "$pid" 2>/dev/null || true; fi; rm -rf "$d"' EXIT
cd "$d"
export HOME=$d XDG_CONFIG_HOME=$d/config XDG_DATA_HOME=$d/data XDG_CACHE_HOME=$d/cache XDG_RUNTIME_DIR=$d/runtime GDK_BACKEND=x11 APPIMAGE_EXTRACT_AND_RUN=1
unset WAYLAND_DISPLAY HERMES_HOME COPILOT_HOME
export PATH=$d/.local/bin:$PATH NEURALDECK_AGY_EXE=$d/.local/bin/agy TEST_ROOT=$d
mkdir -p .local/bin config/neuraldeck runtime data/neuraldeck/profiles/{gemini,copilot}/work .hermes/profiles/work .copilot
chmod 700 runtime
ln -s "$root/themes" themes
if [[ $app != *.AppImage ]]; then export NEURALDECK_APPDIR=$d; fi
echo '{"theme":"terminal 80"}' >config.json
cp config.json config/neuraldeck/
python3 - <<'PY'
import sqlite3
for path in ('.hermes/state.db', '.hermes/profiles/work/state.db', '.copilot/session-store.db',
             'data/neuraldeck/profiles/copilot/work/session-store.db'):
    with sqlite3.connect(path) as db:
        db.execute('create table sessions(id,title,summary,cwd,pinned,source,hidden,archived,message_count,last_activity_at,started_at,updated_at)')
        for i in (1,2):
            db.execute("insert into sessions values (?,?,?,'/',0,'cli',0,0,1,1,1,1)",(str(i),'Test '+str(i),'Test '+str(i)))
PY
cat >.local/bin/agy <<'CLI'
#!/bin/bash
if [[ $1 == conversations ]]; then
  echo "ID                                    SIZE  MODIFIED          STATUS  TITLE"
  for i in 1 2; do printf '11111111-1111-4111-8111-%012d  5 B   2026-12-20 11:30  idle    Test %d\n' "$i" "$i"; done
  exit
fi
profile=Default
if [[ $HOME == */work || $COPILOT_HOME == */work || "$*" == *"--profile work"* ]]; then profile=work; fi
echo "$profile $$ $*" >>"$TEST_ROOT/launches"
while read -r line; do echo "$profile $$ $line" >>"$TEST_ROOT/inputs"; done
CLI
chmod +x .local/bin/agy
cp .local/bin/{agy,hermes}
cp .local/bin/{agy,copilot}
for agent in Hermes Gemini Copilot; do
  : >launches
  : >inputs
  "$app" "--${agent,,}" >log 2>&1 & pid=$!
  win=$(timeout 30 xdotool search --sync --onlyvisible --class neuraldeck |head -1)
  xdotool windowsize "$win" 1350 820 windowfocus "$win"
  sleep 1.5
  row() {
    xdotool mousemove 87 "$1" click 1
    sleep .45
    xdotool key x Return
    sleep .15
  }
  row 175
  row 240
  row 175
  python3 - "$agent" <<'PY'
import gi,sys,subprocess
gi.require_version('Atspi','2.0')
from gi.repository import Atspi as A
A.init()
def walk(w):
    if w.get_role()==A.Role.PUSH_BUTTON and w.get_name()==sys.argv[1]:
        r=w.get_extents(A.CoordType.SCREEN)
        subprocess.check_call(['xdotool','mousemove',str(r.x+10),str(r.y+10),'click','3'])
        sys.exit(0)
    for i in range(w.get_child_count()): walk(w.get_child_at_index(i))
walk(A.get_desktop(0))
sys.exit(1)
PY
  sleep .3
  xdotool key Home Down Return
  sleep 1
  row 175
  row 240
  xdotool key F8
  sleep .7
  row 240
  row 175
  cat launches inputs
  python3 - <<'PY'
from pathlib import Path
rows=[line.split()[:2] for line in Path('inputs').read_text().splitlines()]
assert [a for a,b in rows]==['Default']*3+['work']*2+['Default']*2,rows
assert len(set(b for a,b in rows))==4 and rows[0]==rows[2]==rows[6] and rows[1]==rows[5],rows
assert len(Path('launches').read_text().splitlines())==6
PY
  echo "$agent passed"
  kill "$(xdotool getwindowpid "$win")"
  wait "$pid" || true
  pid=
done
