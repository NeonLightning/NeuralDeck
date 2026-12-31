#!/usr/bin/env bash
# Run under Xvfb with dbus-run-session and xdotool.
set -euo pipefail
app=$(realpath "$1")
d=$(mktemp -d)
pid=
trap 'if [[ -n "$pid" ]]; then kill "$pid" 2>/dev/null || true; fi; rm -rf "$d"' EXIT
ln -s "$PWD/themes" "$d/themes"
cd "$d"
export HOME=$d XDG_CONFIG_HOME=$d/config XDG_DATA_HOME=$d/data XDG_CACHE_HOME=$d/cache XDG_RUNTIME_DIR=$d/runtime GDK_BACKEND=x11 APPIMAGE_EXTRACT_AND_RUN=1
unset WAYLAND_DISPLAY CLAUDE_CONFIG_DIR ANTHROPIC_API_KEY CLAUDE_CODE_OAUTH_TOKEN
mkdir -p .local/bin config/neuraldeck runtime .claude/projects/test "project space"
chmod 700 runtime
echo '{"theme":"terminal 80"}' >config.json
cp config.json config/neuraldeck/
for i in 1 2; do
  id=11111111-1111-4111-8111-11111111111$i
  printf '{"type":"user","cwd":"%s/project space","message":{"content":"Test %s"}}\n' "$d" "$i" >".claude/projects/test/$id.jsonl"
done
cat >.local/bin/claude <<'CLI'
#!/bin/bash
echo "$$ $* $PWD" >>"$HOME/launches"
while read -r line; do echo "$$ $line" >>"$HOME/inputs"; done
CLI
chmod +x .local/bin/claude
export NEURALDECK_CLAUDE_EXE=$d/.local/bin/claude
"$app" --claude >log 2>&1 & pid=$!
win=$(timeout 30 xdotool search --sync --onlyvisible --class neuraldeck |head -1)
xdotool windowsize "$win" 1350 820 windowfocus "$win"
sleep 2
for y in 175 240 175; do
  xdotool mousemove 87 "$y" click 1
  sleep .6
  xdotool key x Return
  sleep .2
done
cat launches inputs
python3 - <<'PY'
from pathlib import Path
launches=Path("launches").read_text().splitlines()
assert len(launches)==3 and "--session-id" in launches[0]
assert all("--resume" in s and s.endswith("/project space") for s in launches[1:])
a,b,c=Path("inputs").read_text().splitlines()
assert a==c and a!=b
PY
echo "Claude session switching passed"
