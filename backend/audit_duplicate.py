"""Reproduce the May 13 daily duplicate and scan later DB history for reductions."""
import argparse
import csv
import pathlib
import sqlite3
import subprocess
import tempfile

PRE = "eefadd6193ff30d87d5a5327ff89804ba564b5f1"
FIRST = "4f888ac043769f01490989c0ead69cc3dac86b2c"
SECOND = "b10db78860b380122896d0009aae19a3173adc2f"
ROOT = pathlib.Path(__file__).resolve().parents[1]
FIELDS = ("score", "killcount", "entries")

def git(*args):
    return subprocess.check_output(["git", "-C", str(ROOT), *args])

def snapshot(commit, path):
    path.write_bytes(git("show", f"{commit}:backend/players.db"))

def rows(path):
    with sqlite3.connect(path) as db:
        return {r[0]: tuple(r[1:]) for r in db.execute(
            "SELECT id, score, killcount, entries FROM players")}

def delta(before, after):
    return {k: tuple(x-y for x,y in zip(v,before.get(k,(0,0,0))))
            for k,v in after.items() if v != before.get(k,(0,0,0))}

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", default="HEAD")
    parser.add_argument("--csv", type=pathlib.Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as temp:
        path = pathlib.Path(temp) / "snapshot.db"
        values = []
        for commit in (PRE,FIRST,SECOND):
            snapshot(commit,path)
            values.append(rows(path))
        a,b = delta(values[0],values[1]),delta(values[1],values[2])
        assert a == b and len(b) == 564
        assert tuple(map(sum, zip(*b.values()))) == (296182,241809,565)
        print("Duplicate confirmed:", len(b), "players, totals:", tuple(map(sum, zip(*b.values()))), flush=True)
        if args.csv:
            with args.csv.open("w", newline="") as output:
                writer = csv.writer(output, lineterminator="\n")
                writer.writerow(("id", *FIELDS)); writer.writerows((k,*b[k]) for k in sorted(b))
        commits = git("rev-list","--reverse","--first-parent",f"{SECOND}..{args.target}","--","backend/players.db").decode().splitlines()
        previous = values[2]
        reductions = []
        for i,commit in enumerate(commits,1):
            snapshot(commit,path)
            current = rows(path)
            decreases = [k for k,v in previous.items()
                         if k not in current or any(x<y for x,y in zip(current[k],v))]
            if decreases:
                affected = len(set(decreases).intersection(b))
                reductions.append((commit,len(decreases),affected))
                print("REDUCTION", reductions[-1], flush=True)
            previous = current
            if i % 50 == 0: print(f"Checked {i}/{len(commits)} later snapshots",flush=True)
        assert all(k in previous and all(x>=y for x,y in zip(previous[k],v)) for k,v in b.items())
        print(f"Checked {len(commits)} later snapshots; {len(reductions)} commits with reductions", flush=True)
        if reductions:
            raise SystemExit("Review reductions before applying the repair.")

if __name__ == "__main__":
    main()
