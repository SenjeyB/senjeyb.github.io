"""Migration and importer integration test; never writes the tracked database."""
import csv
import pathlib
import sqlite3
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]))
from repair_duplicate import repair, HERE

def create_legacy(db):
    db.execute("CREATE TABLE players(id TEXT PRIMARY KEY,name TEXT,score INTEGER,killcount INTEGER,entries INTEGER)")
    with (HERE/"may13_duplicate.csv").open() as file:
        db.executemany("INSERT INTO players VALUES(?,?,?,?,?)",
                       [(r["id"],"Current name",2*int(r["score"])+10,2*int(r["killcount"])+20,2*int(r["entries"])+1)
                        for r in csv.DictReader(file)])
    db.execute("INSERT INTO players VALUES('1','Unaffected player',10,20,1)")
    db.commit()

class RepairTest(unittest.TestCase):
    def test_exact_delta_and_idempotency(self):
        with sqlite3.connect(":memory:") as db:
            create_legacy(db)
            def totals():
                return db.execute("SELECT count(*),sum(score),sum(killcount),sum(entries) FROM players").fetchone()
            original=totals()
            self.assertTrue(repair(db,29999))
            self.assertEqual(totals(),original)
            self.assertTrue(repair(db,29999,True))
            expected=(original[0],original[1]-296182,original[2]-241809,original[3]-565)
            self.assertEqual(totals(),expected)
            self.assertFalse(repair(db,29999,True))
            self.assertEqual(totals(),expected)

    def test_missing_player_rolls_back(self):
        with sqlite3.connect(":memory:") as db:
            create_legacy(db)
            with (HERE/"may13_duplicate.csv").open() as f:
                last=list(csv.DictReader(f))[-1]["id"]
            db.execute("DELETE FROM players WHERE id=?",(last,))
            db.commit()
            before=db.execute("SELECT sum(score),sum(entries) FROM players").fetchone()
            with self.assertRaises(RuntimeError): repair(db,29999,True)
            self.assertEqual(db.execute("SELECT sum(score),sum(entries) FROM players").fetchone(),before)
            self.assertIsNone(db.execute("SELECT 1 FROM sqlite_master WHERE name='import_metadata'").fetchone())

def importer_test(binary):
    with tempfile.TemporaryDirectory() as temp:
        path=pathlib.Path(temp)/"fixture.db"
        with sqlite3.connect(path) as db:
            db.executescript("""
            CREATE TABLE players(id TEXT PRIMARY KEY,name TEXT,score INTEGER,killcount INTEGER,entries INTEGER);
            CREATE TABLE import_metadata(key TEXT PRIMARY KEY,value INTEGER);
            INSERT INTO import_metadata VALUES('legacy_through',29999);
            CREATE TABLE imported_days(day INTEGER PRIMARY KEY);
            CREATE TRIGGER forced_failure BEFORE INSERT ON players WHEN NEW.id='999'
              BEGIN SELECT RAISE(ABORT,'test failure'); END;
            """)
        subprocess.run([binary,str(path)],check=True)
        with sqlite3.connect(path) as db:
            assert db.execute("SELECT id,name,score,killcount,entries FROM players ORDER BY id").fetchall()==[
                ("123","A",1000,100,1),("124","B",667,50,1)]
            assert db.execute("SELECT day FROM imported_days").fetchall()==[(30000,)]

if __name__=="__main__":
    if len(sys.argv)>1:
        importer_test(sys.argv.pop(1))
    unittest.main()
