"""Run with python3 tests/codex_history.py. No real accounts or SSH required."""
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
import unittest

helper = Path(__file__).resolve().parents[1] / "src/codex_history.py"
a, b, c, d, e, f = [f"11111111-1111-4111-8111-{n:012d}" for n in range(6)]


class Sessions(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.home = Path(tmp.name)
        self.root = self.home / ".codex"
        self.root.mkdir()
        self.index = self.root / "session_index.jsonl"
        self.index.write_text("".join(json.dumps(dict(id=sid, thread_name=name, updated_at=date)) + "\n"
            for sid, name, date in [(a,"duplicate","2026-03-01"), (b,"duplicate","2025-04-01"),
                                    (c,"old","2026-01-01"), (c,"new","2026-02-01")]))
        self.cloud = self.home / ".cloudcli/auth.db"
        self.cloud.parent.mkdir()

    def call(self, *args, text=None, check=True):
        return subprocess.run([sys.executable, "-I", str(helper), *args],
            env={"HOME": str(self.home), "PATH": os.defpath}, input=text,
            text=True, capture_output=True, check=check)

    def rows(self):
        return [json.loads(line) for line in self.call().stdout.splitlines()]

    def database(self, path):
        db = sqlite3.connect(path)
        self.addCleanup(db.close)
        return db

    def test_archive_and_restore(self):
        folder = self.root / "archived_sessions"
        folder.mkdir()
        path = folder / ("rollout-test-" + c + ".jsonl")
        path.touch()
        self.assertEqual([r["id"] for r in self.rows()], [a, b])
        self.assertEqual(json.loads(self.call("archives").stdout)["thread_name"], "new")
        self.assertNotEqual(self.call("rename", c, text="blocked", check=False).returncode, 0)
        path.unlink()
        self.assertIn(c, [r["id"] for r in self.rows()])

    def test_index_only(self):
        self.assertEqual([r["id"] for r in self.rows()], [a,c,b])
        self.assertEqual(self.rows()[1]["thread_name"], "new")
        self.call("rename", b, text="Tést $() 'name'")
        self.assertEqual(self.rows()[2]["thread_name"], "Tést $() 'name'")
        self.assertFalse(self.cloud.exists())

    def test_cloud_mapping_and_rename(self):
        db = self.database(self.cloud)
        db.executescript("""
          CREATE TABLE sessions(session_id,provider_session_id,provider,custom_name,updated_at,project_path,jsonl_path,isArchived);
          CREATE TABLE projects(project_path,isArchived);
          CREATE TABLE superseded_provider_sessions(provider_session_id,provider);
          INSERT INTO projects VALUES ('hidden',1);
        """)
        db.execute("INSERT INTO superseded_provider_sessions VALUES (?, 'codex')", (a,))
        db.executemany("INSERT INTO sessions VALUES (?,?, 'codex',?,?,?,NULL,?)", [
            (a,b,"Renamed","2026-03-01T01:00:00+02:00","active",0),
            ("app1",c,"Archived","2027-03-01","active",1),
            ("app2",d,"Missing in index","2026-02-28T23:10:00Z","active",0),
            ("app3",e,"Project","2027-03-01","hidden",0)])
        db.commit()
        state = self.database(self.root/"state_5.sqlite")
        state.execute("CREATE TABLE threads(id,name,rollout_path,updated_at,archived)")
        state.execute("INSERT INTO threads VALUES (?, 'native',NULL,100,0)",(b,))
        state.commit()
        before = self.rows()
        self.assertEqual([r["id"] for r in before], [d,b])
        self.assertEqual(before[1]["thread_name"], "Renamed")
        for sid in (a,c,e,f,"bad"):
            self.assertNotEqual(self.call("rename",sid,text="reject", check=False).returncode,0)
        self.call("rename",b,text="New name")
        self.assertEqual(db.execute("SELECT custom_name FROM sessions WHERE session_id=?", (a,)).fetchone(),("New name",))
        self.assertEqual(state.execute("SELECT name, updated_at FROM threads").fetchone(),("New name",100))
        self.assertEqual(self.rows()[1]["updated_at"],before[1]["updated_at"])
        self.assertEqual(json.loads(self.index.read_text().splitlines()[-1])["thread_name"],"New name")

    def test_activity_and_missing_rollout(self):
        state = self.database(self.root/"state_5.sqlite")
        state.execute("CREATE TABLE threads(id,name,rollout_path,updated_at,archived)")
        state.executemany("INSERT INTO threads VALUES (?,?,?,?,0)",[
            (a,"gone",str(self.root/"missing"),500), (b,"latest",None,400),(c,"other",None,300)])
        state.commit()
        self.assertEqual([r["id"] for r in self.rows()], [b,c])


if __name__ == "__main__":
    unittest.main()
