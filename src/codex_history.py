"""Codex history helper sent over the existing SSH connection (Python 3.8+)."""
import contextlib
import datetime
import fcntl
import json
import os
import re
import sqlite3
import sys
from pathlib import Path

home = Path.home()
root = Path(os.environ.get("CODEX_HOME") or home / ".codex").resolve()
index = root / "session_index.jsonl"
cloud = home / ".cloudcli" / "auth.db"
uuid = re.compile(r"[a-fA-F0-9]{8}(?:-[a-fA-F0-9]{4}){3}-[a-fA-F0-9]{12}")
utc = datetime.timezone.utc


def timestamp(value):
    try:
        dt = datetime.datetime.fromisoformat(value.replace("Z", "+00:00"))
        return (dt if dt.tzinfo else dt.replace(tzinfo=utc)).timestamp()
    except (ValueError, AttributeError, OSError, OverflowError):
        return 0


def iso(seconds):
    return datetime.datetime.fromtimestamp(seconds, utc).strftime("%Y-%m-%dT%H:%M:%S.%fZ")


def connect(path, write=False):
    mode = "rw" if write else "ro"
    return sqlite3.connect(path.as_uri() + "?mode=" + mode, uri=True, timeout=1)


def read_index():
    rows = {}
    if index.is_file():
        with index.open("rb") as f:
            f.seek(max(0, os.fstat(f.fileno()).st_size - 4194304))
            for line in f:
                try:
                    item = json.loads(line)
                except (ValueError, UnicodeError):
                    continue
                if isinstance(item, dict) and uuid.fullmatch(str(item.get("id"))):
                    rows[item["id"]] = item
    return rows


def cloud_metadata():
    # CloudCLI's stable ID can refer to an old, edited-away Codex thread.
    # Only provider_session_id can be passed to "codex resume".
    current, hidden = {}, set()
    if not cloud.is_file() or root != (home / ".codex").resolve():
        return current, hidden
    with contextlib.closing(connect(cloud)) as db:
        tables = {r[0] for r in db.execute("SELECT name FROM sqlite_master WHERE type='table'")}
        if "superseded_provider_sessions" in tables:
            hidden.update(r[0] for r in db.execute(
                "SELECT provider_session_id FROM superseded_provider_sessions WHERE provider='codex'"))
        sql = """SELECT s.session_id, s.provider_session_id, s.custom_name, s.updated_at,
                        s.jsonl_path, s.isArchived OR COALESCE(p.isArchived,0)
                 FROM sessions s LEFT JOIN projects p ON s.project_path=p.project_path
                 WHERE s.provider='codex' AND s.provider_session_id IS NOT NULL
                 ORDER BY julianday(s.updated_at) DESC, s.session_id DESC"""
        for app_id, sid, name, updated, path, archived in db.execute(sql):
            if not uuid.fullmatch(sid):
                continue
            if archived:
                hidden.add(sid)
            elif sid not in current:
                current[sid] = (app_id, (name or "").strip(), timestamp(updated), path)
    return current, hidden


def state_path():
    versions = [(int(p.stem[6:]), p) for p in root.glob("state_*.sqlite")
                if p.stem[6:].isdigit()]
    return max(versions)[1] if versions else None


def thread_metadata(ids):
    path = state_path()
    result = {}
    if path and ids:
        with contextlib.closing(connect(path)) as db:
            cols = {r[1] for r in db.execute("PRAGMA table_info(threads)")}
            name = "name" if "name" in cols else "NULL"
            time = "COALESCE(updated_at_ms / 1000.0,updated_at)" if "updated_at_ms" in cols else "updated_at"
            keys = list(ids)
            for start in range(0, len(keys), 500):
                chunk = keys[start:start+500]
                slots = ",".join("?" for _ in chunk)
                sql = (f"SELECT id,{name},{time},rollout_path,archived "
                       f"FROM threads WHERE id IN ({slots})")
                for sid, title, stamp, file, archived in db.execute(sql, chunk):
                    result[sid] = (title, stamp, file, archived)
    return result


def archived_ids():
    return {p.stem[-36:] for p in (root / "archived_sessions").glob("rollout-*.jsonl")
            if uuid.fullmatch(p.stem[-36:])}


def archives():
    entries = read_index()
    for sid in sorted(archived_ids(), reverse=True):
        yield entries.get(sid, {"id": sid, "thread_name": sid})


def history(strict=False):
    entries = read_index()
    try:
        current, hidden = cloud_metadata()
    except sqlite3.OperationalError as exc:
        if strict or "no such" not in str(exc):
            raise
        current, hidden = {}, set()
    ids = (entries.keys() | current.keys()) - hidden - archived_ids()
    try:
        threads = thread_metadata(ids)
    except sqlite3.OperationalError as exc:
        if strict or "no such" not in str(exc):
            raise
        threads = {}
    result = []
    for sid in ids:
        row = entries.get(sid, {})
        app_id, saved, cloud_time, file = current.get(sid, (sid, "", 0, None))
        title, updated, rollout, archived = threads.get(sid, (None, 0, None, False))
        if archived:
            continue
        # A stale index line may point at a deleted rollout. Never open messages.
        path = file or rollout
        if path:
            try:
                modified = Path(path).stat().st_mtime
            except FileNotFoundError:
                continue
        else:
            modified = 0
        if saved == "Untitled Codex Session":
            saved = ""
        name = saved or title or row.get("thread_name") or sid
        activity = cloud_time or updated or modified or timestamp(row.get("updated_at"))
        result.append((activity, app_id, {"id": sid, "thread_name": name, "updated_at": iso(activity)}))
    result.sort(key=lambda r: (r[0], r[1]), reverse=True)
    return [r[2] for r in result]


def rename(sid, name):
    # No command line interpolation of names. Only update a still-live thread.
    if not uuid.fullmatch(sid) or not name or len(name) > 120 or any(ord(c) < 32 for c in name):
        raise ValueError("Invalid name or ID")
    row = next((r for r in history(strict=True) if r["id"] == sid), None)
    if not row:
        raise ValueError("Session unavailable")
    current, hidden = cloud_metadata()
    if sid in hidden:
        raise ValueError("Archived session")
    threads = thread_metadata([sid])
    state = state_path()
    with contextlib.ExitStack() as stack:
        lock = stack.enter_context(index.with_suffix(".jsonl.lock").open("a"))
        fcntl.flock(lock, fcntl.LOCK_EX)
        if index.is_symlink():
            raise ValueError("Unexpected index symlink")
        def writer(path):
            db = stack.enter_context(contextlib.closing(connect(path, True)))
            stack.enter_context(db)
            db.execute("BEGIN IMMEDIATE")
            return db

        if sid in current:
            db = writer(cloud)
            query = """UPDATE sessions SET custom_name=? WHERE provider='codex'
                       AND session_id=? AND provider_session_id=? AND isArchived=0"""
            if db.execute(query, (name, current[sid][0], sid)).rowcount != 1:
                raise ValueError("Session changed")
        if state and sid in threads:
            db = writer(state)
            if any(r[1] == "name" for r in db.execute("PRAGMA table_info(threads)")):
                if db.execute("UPDATE threads SET name=? WHERE id=? AND archived=0",
                              (name, sid)).rowcount != 1:
                    raise ValueError("Session changed")
        # The index is append-only. Preserve activity time when only renaming.
        row["thread_name"] = name
        line = json.dumps(row).encode() + b"\n"
        with index.open("ab+") as f:
            if f.tell():
                f.seek(-1, 2)
                if f.read() != b"\n":
                    line = b"\n" + line
            f.write(line)


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "rename":
        rename(sys.argv[2], sys.stdin.buffer.read(1024).decode().strip())
        print("renamed")
    elif sys.argv[1:] == ["archives"]:
        for row in archives():
            print(json.dumps(row))
    else:
        for row in history()[:1000]:
            print(json.dumps(row))
