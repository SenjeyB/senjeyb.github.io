"""One-time transactional repair. Dry run by default; use --apply only after history audit."""
import argparse
import csv
import datetime as dt
import pathlib
import sqlite3

HERE=pathlib.Path(__file__).resolve().parent
MARKER="may13_2026_duplicate_v1"
EXPECTED=(296182,241809,565)
EPOCH=dt.date(1970,1,1)

def repair(db, legacy_through, apply=False, csv_path=HERE/"may13_duplicate.csv"):
    with csv_path.open(newline="") as file:
        data=[(r["id"],int(r["score"]),int(r["killcount"]),int(r["entries"]))
              for r in csv.DictReader(file)]
    if (len(data)!=564 or len({r[0] for r in data})!=564 or
            tuple(sum(r[i] for r in data) for i in range(1,4))!=EXPECTED or
            any(not r[0].isdigit() or min(r[1:])<0 or r[3]<1 for r in data)):
        raise ValueError("Unexpected repair delta; aborting")
    db.execute("BEGIN IMMEDIATE")
    try:
        db.execute("CREATE TABLE IF NOT EXISTS import_metadata (key TEXT PRIMARY KEY, value INTEGER NOT NULL)")
        db.execute("CREATE TABLE IF NOT EXISTS imported_days (day INTEGER PRIMARY KEY)")
        marker=db.execute("SELECT value FROM import_metadata WHERE key=?",(MARKER,)).fetchone()
        if marker:
            if marker!=(1,) or db.execute("SELECT value FROM import_metadata WHERE key='legacy_through'").fetchone() is None:
                raise RuntimeError("Incomplete migration state")
            db.rollback()
            return False
        if db.execute("SELECT 1 FROM import_metadata WHERE key='legacy_through'").fetchone() or db.execute("SELECT 1 FROM imported_days LIMIT 1").fetchone():
            raise RuntimeError("Unexpected existing import metadata")
        if legacy_through < (dt.date(2026,5,13)-EPOCH).days:
            raise ValueError("Legacy cutoff predates verified duplicate")
        for player,score,kills,entries in data:
            # First import remains; all later totals and current name remain.
            updated=db.execute("""UPDATE players SET score=score-?, killcount=killcount-?, entries=entries-?
                                  WHERE id=? AND score>=? AND killcount>=? AND entries>?""",
                               (score,kills,entries,player,score,kills,entries))
            if updated.rowcount!=1:
                raise RuntimeError(f"Cannot safely repair player {player}")
        db.executemany("INSERT INTO import_metadata(key,value) VALUES(?,?)",
                       [(MARKER,1),("legacy_through",legacy_through)])
        if apply: db.commit()
        else: db.rollback()
        return True
    except BaseException:
        db.rollback()
        raise

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--db",type=pathlib.Path,default=HERE/"players.db")
    parser.add_argument("--legacy-through",type=dt.date.fromisoformat,required=True,
                        help="Last UTC daily date already represented by the old updater")
    parser.add_argument("--apply",action="store_true")
    args=parser.parse_args()
    with sqlite3.connect(args.db.resolve().as_uri()+"?mode=rw",uri=True) as db:
        changed=repair(db,(args.legacy_through-EPOCH).days,args.apply)
    print(("Applied" if args.apply else "Dry run passed:")+
          " 564 players; subtract 296182 rating, 241809 kills, 565 entries" if changed
          else "Repair already applied; nothing changed")

if __name__=="__main__":
    main()
