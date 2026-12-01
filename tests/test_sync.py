"""Syncs KaiCards (sync_cli) against a real Anki sync server, with the official
anki library as the other device: what one changes, the other must get, and
Anki's own "check database" must find nothing wrong.

Run by "make sync", in the kaicards-host image."""
import copy
import json
import os
import shutil
import subprocess
import sys
import time
import urllib.request

from anki.collection import Collection
from anki.sync_pb2 import SyncAuth, SyncStatusResponse  # noqa: F401

ROOT = "/tmp/kaicards_sync"
PORT = 28701
URL = f"http://127.0.0.1:{PORT}/"
CLI = os.path.abspath(sys.argv[1])
# Address randomization can send AddressSanitizer into an endless loop of errors.
NO_ASLR = ["setarch", os.uname().machine, "-R"]
FULL_SYNC, FULL_DOWNLOAD, FULL_UPLOAD = 2, 3, 4

failures = checks = 0


def check(ok, what):
    global failures, checks
    checks += 1
    if not ok:
        failures += 1
        frame = sys._getframe(1)
        print(f"test_sync.py:{frame.f_lineno}: failed: {what}", file=sys.stderr)


def same(got, want, what):
    check(got == want, f"{what}: got {got!r}, want {want!r}")


class Server:
    def __init__(self):
        self.base = f"{ROOT}/server"
        os.makedirs(self.base, exist_ok=True)
        env = dict(os.environ, SYNC_USER1="kai:secret", SYNC_USER2="two:secret", SYNC_USER3="three:secret",
                   SYNC_USER4="four:secret", SYNC_USER5="five:secret", SYNC_BASE=self.base, SYNC_HOST="127.0.0.1",
                   SYNC_PORT=str(PORT))
        self.log = open(f"{ROOT}/server.log", "w")
        self.process = subprocess.Popen([sys.executable, "-m", "anki.syncserver"], env=env, stdout=self.log,
                                        stderr=self.log)
        for _ in range(100):
            try:
                urllib.request.urlopen(URL + "health", timeout=1)
                return
            except Exception:
                time.sleep(0.1)
        raise SystemExit("the sync server didn't start")

    def stop(self):
        self.process.terminate()
        self.process.wait()


class Kai:
    """KaiCards, through sync_cli."""

    def __init__(self, name, user):
        self.folder = f"{ROOT}/{name}"
        self.user = user
        os.makedirs(self.folder, exist_ok=True)

    def run(self, *args, ok=True):
        p = subprocess.run([*NO_ASLR, CLI, self.folder, *map(str, args)], capture_output=True, text=True, timeout=120)
        if ok and p.returncode:
            check(False, f"sync_cli {args}: {p.returncode} {p.stderr[-2000:]}")
        return p.stdout.strip()

    def sync(self, mode="auto", password="secret"):
        return self.run("sync", URL, self.user, password, mode)

    def synced(self, mode="auto"):
        out = self.sync(mode)
        check(out.startswith(("done", "nothing")) and out.endswith("media="), f"kai sync {mode}: {out}")
        return out.split()[0]

    def query(self, sql):
        out = self.run("query", sql)
        return [tuple(line.split("|")) for line in out.splitlines()]

    def one(self, sql):
        rows = self.query(sql)
        return rows[0][0] if rows else None


class Desktop:
    """Anki, through its library."""

    def __init__(self, name, user):
        self.path = f"{ROOT}/{name}/collection.anki2"
        os.makedirs(f"{ROOT}/{name}", exist_ok=True)
        self.col = Collection(self.path)
        self.auth = self.col.sync_login(user, "secret", URL)
        self.auth.endpoint = URL

    def sync(self, full=None):
        out = self.col.sync_collection(self.auth, False)
        if out.required in (FULL_SYNC, FULL_DOWNLOAD, FULL_UPLOAD):
            upload = full == "upload" if full else out.required == FULL_UPLOAD
            self.col.close_for_full_sync()
            self.col.full_upload_or_download(auth=self.auth, server_usn=None, upload=upload)
            self.col.reopen(after_full_sync=True)
        self.media()
        return out.required

    def media(self):
        self.col.sync_media(self.auth)
        for _ in range(200):
            if not self.col.media_sync_status().active:
                return
            time.sleep(0.05)

    def add(self, front, back, deck="Default", notetype="Basic"):
        note = self.col.new_note(self.col.models.by_name(notetype))
        note.fields[0], note.fields[1] = front, back
        self.col.add_note(note, self.col.decks.id(deck))
        return note

    def check_database(self):
        problems, ok = self.col.fix_integrity()
        check(ok and "optimized" in problems.lower() and "\n" not in problems.strip(), f"check database: {problems}")


def test_download_and_study():
    """A collection of Anki's comes whole, is studied here, and goes back."""
    pc, kai = Desktop("pc1", "kai"), Kai("kai1", "kai")
    col = pc.col
    col.set_config("fsrs", True)
    for i in range(300):  # More than one chunk.
        pc.add(f"水 {i}", f"water {i}", "Japanese::Words")
    note = pc.add("{{c1::one}} and {{c2::two}}", "extra", "Japanese", "Cloze")
    note.tags = ["hard", "水色"]
    col.update_note(note)
    preset = col.decks.add_config("Words")
    preset["new"]["perDay"], preset["new"]["delays"] = 33, [2.0, 15.0]
    preset["desiredRetention"] = 0.87
    preset["easyDaysPercentages"] = [1.0, 0.5, 1.0, 1.0, 1.0, 1.0, 1.0]
    col.decks.update_config(preset)
    words = col.decks.by_name("Japanese::Words")
    words["conf"], words["desc"] = preset["id"], "my words"
    col.decks.update(words)
    col.decks.select(words["id"])
    for rating in (3, 4, 1):  # Reviewed in Anki: scheduled by it.
        card = col.sched.getCard()
        card.start_timer()
        col.sched.answerCard(card, rating)
    with open(f"{ROOT}/a.png", "wb") as f:
        f.write(b"\x89PNG fake picture")
    os.makedirs(f"{ROOT}/names", exist_ok=True)
    shutil.copy(f"{ROOT}/a.png", f"{ROOT}/names/水色.png")
    col.media.add_file(f"{ROOT}/names/水色.png")
    pc.sync("upload")

    same(kai.synced(), "done", "first sync of an empty collection")
    same(kai.one("SELECT count(*) FROM notes"), str(col.note_count()), "notes")
    same(kai.one("SELECT count(*) FROM cards"), str(col.card_count()), "cards")
    same(kai.one("SELECT count(*) FROM revlog"), "3", "reviews")
    same(kai.one("SELECT name FROM media"), "水色.png", "media")
    same(kai.one(f"SELECT new_per_day || ' ' || learn_steps || ' ' || round(desired_retention, 2) FROM presets"
                 f" WHERE id = {preset['id']}"), "33 2m 15m 0.87", "preset")
    for cid, due, stability in col.db.execute("select id, due, data from cards where type = 2 and queue = 2"):
        mine = kai.query(f"SELECT due, stability, last_review FROM cards WHERE id = {cid}")[0]
        day0 = int(kai.one("SELECT value FROM meta WHERE key = 'sync_first_day'"))
        same(int(mine[0]) - day0, due, "a review's due")
        check(abs(float(mine[1]) - json.loads(stability)["s"]) < 0.001, "its stability")
        same(int(mine[2]) - day0, col.sched.today, "its last review")
    same(kai.one(f"SELECT new_done FROM daily WHERE did = {words['id']}"), "3", "today's new cards")
    same(kai.synced(), "nothing", "again, nothing to do")

    studied = kai.run("study", words["id"], 4, 5).split()
    same(len(studied), 5, "studied here")
    added = kai.run("add", "from kai", "hello")
    kai.run("media", "kai.png", f"{ROOT}/a.png")
    same(kai.synced(), "done", "what was studied goes")
    same(pc.sync(), 0, "Anki takes it as a normal sync")
    for cid in studied:
        card = col.get_card(int(cid))
        mine = kai.query(f"SELECT type, queue, due, ivl, reps, stability FROM cards WHERE id = {cid}")[0]
        same((card.type, card.queue, card.ivl, card.reps), (2, 2, int(mine[3]), int(mine[4])), "a card studied here")
        same(card.due, col.sched.today + card.ivl, "its due in Anki")
        check(card.memory_state is not None and abs(card.memory_state.stability - float(mine[5])) < 0.01, "its memory")
        same(col.db.scalar("select count() from revlog where cid = ?", int(cid)), 1, "its review")
    same(col.get_note(int(added)).fields, ["from kai", "hello"], "a note added here")
    same(col.get_note(int(added)).tags, ["kai"], "its tags")
    check("kai" in col.tags.all(), "its tag is listed")
    check(os.path.exists(os.path.join(col.media.dir(), "kai.png")), "a picture added here")
    same(col.decks.get(words["id"])["desc"], "my words", "the deck's description stays")
    same(col.decks.get(words["id"])["newToday"][1], 8, "new cards done today, both")
    same(col.decks.get_config(preset["id"])["easyDaysPercentages"][1], 0.5, "the preset's other settings stay")
    pc.check_database()

    # Changed on both sides: the latest wins; deletions go both ways.
    note = col.get_note(int(added))
    note.fields[1] = "changed in Anki"
    col.update_note(note)
    gone = col.find_notes('"water 299"')[0] if col.find_notes('"water 299"') else col.find_notes("back:water*299")[0]
    col.remove_notes([gone])
    preset = col.decks.get_config(preset["id"])
    preset["rev"]["perDay"] = 77
    col.decks.update_config(preset)
    pc.sync()
    kai.run("renamedeck", words["id"], "Japanese::Vocabulary")
    kai.run("sql", f"UPDATE presets SET new_per_day = 44 WHERE id = {preset['id']}")
    time.sleep(1.1)
    here = kai.one("SELECT id FROM notes WHERE flds LIKE '%water 250'")
    kai.run("sql", f"DELETE FROM cards WHERE nid = {here}; DELETE FROM notes WHERE id = {here};")
    same(kai.synced(), "done", "both changed")
    same(kai.one(f"SELECT count(*) FROM notes WHERE id = {gone}"), "0", "deleted in Anki")
    same(kai.one(f"SELECT flds LIKE '%changed in Anki' FROM notes WHERE id = {added}"), "1", "edited in Anki")
    same(pc.sync(), 0, "normal sync")
    same(col.decks.get(words["id"])["name"], "Japanese::Vocabulary", "renamed here")
    same(col.db.scalar("select count() from notes where id = ?", int(here)), 0, "deleted here")
    same(col.decks.get_config(preset["id"])["new"]["perDay"], 44, "the preset changed here")
    pc.check_database()

    # A deck of the same name made on each side.
    col.decks.id("Twice")
    pc.add("twice", "pc", "Twice")
    pc.sync()
    kai.run("sql", "INSERT INTO decks(id, name, preset) VALUES(4242424242424, 'Twice', 1)")
    kai.synced()
    kai.synced()
    pc.sync()
    names = sorted(d.name for d in col.decks.all_names_and_ids())
    same(len([n for n in names if n.startswith("Twice")]), 2, f"both decks stay: {names}")
    same(sorted(r[0] for r in kai.query("SELECT name FROM decks")), names, "named alike on both sides")
    kai.run("deldeck", "4242424242424")
    kai.synced()
    pc.sync()
    same(col.decks.get(4242424242424, default=False), None, "a deck deleted here")
    pc.check_database()

    # A filtered deck in Anki: its cards are in their own deck here, and one studied here leaves it there.
    filtered = col.sched.get_or_create_filtered_deck(0)
    filtered.name = "Filtered"
    filtered.config.search_terms[0].search = "is:due or is:new"
    filtered.config.search_terms[0].limit = 10
    fid = col.sched.add_or_update_filtered_deck(filtered).id
    pc.sync()
    same(kai.synced(), "done", "with a filtered deck")
    same(kai.one(f"SELECT count(*) FROM cards WHERE did = {fid}"), "0", "its cards are at home here")
    inside = col.db.scalar("select count() from cards where did = ?", fid)
    cid = col.db.scalar("select id from cards where did = ? and type = 0 limit 1", fid)
    kai.run("sql", f"UPDATE cards SET queue = -1 WHERE id = {cid}")
    kai.synced()
    pc.sync()
    card = col.get_card(cid)
    same((card.did == fid, card.odid, card.queue), (False, 0, -1), "changed here, out of it there")
    same(col.db.scalar("select count() from cards where did = ?", fid), inside - 1, "the others stay in it")
    pc.check_database()

    # A field added in Anki: only a full sync can follow.
    model = col.models.by_name("Basic")
    col.models.add_field(model, col.models.new_field("Extra"))
    col.models.update_dict(model)
    pc.sync("upload")
    kai.run("study", words["id"], 3, 1)
    out = kai.sync()
    check(out.startswith("choose up=1 down=1"), f"a schema change asks: {out}")
    before = kai.query("SELECT * FROM cards ORDER BY id") + kai.query("SELECT * FROM revlog ORDER BY id")
    same(kai.synced("download"), "done", "the server's chosen")
    same(kai.one("SELECT count(*) FROM notes"), str(col.note_count()), "notes")
    same(copied(kai, ""), before, "a copy was kept, whole")
    same(kai.synced(), "nothing", "then nothing to do")
    same(pc.sync(), 0, "nor in Anki")
    for i in range(4):  # The last three are kept.
        kai.run("add", f"copy {i}", "x")
        same(kai.synced(), "done", "added")
        same(kai.synced("download"), "done", "downloaded again")
    same([os.path.exists(f"{kai.folder}/collection.before-sync{w}.kaicards") for w in ("", "-2", "-3", "-4")],
         [True, True, True, False], "three copies")
    check(copied(kai, "") != copied(kai, "-2"), "each copy is its own")
    check(not [f for f in os.listdir(kai.folder) if "-new" in f or "part" in f], "nothing half-made is left")
    pc.col.close()


def copied(kai, which):
    """The cards and reviews of one of the copies made before a full sync, as Kai.query gives them."""
    path = f"{kai.folder}/collection.before-sync{which}.kaicards"
    if not os.path.exists(path):
        return None
    other = copy.copy(kai)
    other.folder = f"{kai.folder}-copy"
    shutil.rmtree(other.folder, ignore_errors=True)
    os.makedirs(other.folder)
    shutil.copy(path, f"{other.folder}/collection.kaicards")
    same(other.one("PRAGMA integrity_check"), "ok", "the copy is sound")
    return other.query("SELECT * FROM cards ORDER BY id") + other.query("SELECT * FROM revlog ORDER BY id")


def test_upload(fixtures):
    """A collection of KaiCards' (imported decks) becomes the server's."""
    kai, pc = Kai("kai2", "two"), Desktop("pc2", "two")
    kai.run("import", f"{fixtures}/latest.apkg")
    decks = kai.query("SELECT id FROM decks WHERE id != 1")
    kai.run("study", decks[0][0], 4, 2)
    cards = kai.query("SELECT id, nid, did, ord, type, queue, due, ivl, reps, lapses, stability FROM cards ORDER BY id")
    out = kai.sync()
    check(out.startswith("choose up=1 down=0"), f"an empty server: only upload: {out}")
    same(kai.synced("upload"), "done", "uploaded")
    same(kai.synced(), "nothing", "then nothing to do")
    check(not os.path.exists(f"{kai.folder}/upload.anki2"), "the file sent isn't left behind")
    pc.sync("download")
    col = pc.col
    same(col.card_count(), len(cards), "cards in Anki")
    same(sorted(d.name for d in col.decks.all_names_and_ids()),
         sorted(r[0] for r in kai.query("SELECT name FROM decks")), "decks")
    day0 = int(kai.one("SELECT value FROM meta WHERE key = 'sync_first_day'"))
    for c in cards:
        card = col.get_card(int(c[0]))
        due = int(c[6]) - (day0 if c[4] != "0" and int(c[6]) < 10**9 else 0)
        same((card.nid, card.did, card.ord, card.type, card.queue, card.due, card.ivl, card.reps, card.lapses),
             (int(c[1]), int(c[2]), int(c[3]), int(c[4]), int(c[5]), due, int(c[7]), int(c[8]), int(c[9])), "a card")
        check((card.memory_state is not None) == bool(c[10]), "its memory")
    same(str(col.db.scalar("select count() from revlog")), kai.one("SELECT count(*) FROM revlog"), "reviews")
    same(len(os.listdir(col.media.dir())), int(kai.one("SELECT count(*) FROM media")), "media files")
    same(col.sched.today, int(time.time() / 86400 - 4 / 24) - day0, "Anki's day count")
    pc.check_database()
    pc.add("after", "the upload")
    pc.sync()
    same(kai.synced(), "done", "a normal sync after it")
    same(kai.one("SELECT count(*) FROM notes WHERE flds LIKE 'after%'"), "1", "Anki's new note")
    col.close()


def test_choice():
    """Cards on both sides, never joined: one is chosen."""
    pc, kai = Desktop("pc3", "three"), Kai("kai3", "three")
    pc.add("pc", "pc")
    pc.sync("upload")
    kai.run("add", "kai", "kai")
    out = kai.sync()
    check(out.startswith("choose up=1 down=1"), f"asks: {out}")
    same(kai.one("SELECT count(*) FROM notes"), "1", "nothing changed yet")
    same(kai.synced("download"), "done", "the server's")
    same(kai.one("SELECT flds LIKE 'pc%' FROM notes"), "1", "Anki's note")
    pc.col.close()


def test_failures():
    """Wrong passwords, other servers, AnkiWeb, and failures halfway."""
    kai = Kai("kai4", "four")
    kai.run("add", "kai", "kai")
    check(kai.sync(password="wrong").startswith("sign-in"), "a wrong password")
    out = kai.run("sync", "http://127.0.0.1:9/", "four", "secret", "auto")
    check(out.startswith("failed") and "Nothing answers" in out, f"nothing there: {out}")
    for address in ("https://sync.ankiweb.net/", "ankiweb.net", "HTTPS://Sync5.AnkiWeb.net./", "ftp://x/"):
        same(kai.run("sync", address, "a", "b", "auto", ok=False), "bad address", address)
    kai.synced("upload")
    kai.run("add", "more", "more")
    # The card fills up (a trigger refuses the marks): nothing here changes, and the next sync goes well.
    kai.run("sql", "CREATE TRIGGER full BEFORE INSERT ON meta WHEN new.key = 'sync_usn'"
                   " BEGIN SELECT RAISE(ABORT, 'full'); END")
    out = kai.sync()
    check(out.startswith("failed"), f"a card that can't be written: {out}")
    same(kai.one("SELECT count(*) > 0 FROM sync_dirty"), "1", "what's to send is still to send")
    kai.run("sql", "DROP TRIGGER full")
    same(kai.synced(), "done", "again, it goes")
    pc = Desktop("pc4", "four")
    pc.sync("download")
    same(pc.col.note_count(), 2, "both notes, once")
    pc.check_database()
    pc.col.close()


def test_media():
    """Many files, both ways, replaced and deleted."""
    pc, kai = Desktop("pc5", "five"), Kai("kai5", "five")
    for i in range(60):  # More than two zips.
        pc.col.media.write_data(f"pc{i}.bin", os.urandom(1000 + i))
    pc.add("media", "media")
    pc.sync("upload")
    kai.synced()
    same(kai.one("SELECT count(*) FROM media"), "60", "files that came")
    for i in range(30):
        path = f"{ROOT}/k{i}.bin"
        with open(path, "wb") as f:
            f.write(os.urandom(500))
        kai.run("media", f"音 {i}.bin", path)
    with open(f"{ROOT}/empty.bin", "wb"):
        pass
    kai.run("media", "empty.bin", f"{ROOT}/empty.bin")
    kai.run("media", "é.bin", f"{ROOT}/k0.bin")  # Not composed: the server would refuse the zip.
    same(kai.synced(), "done", "files that go")
    pc.col.media.trash_files(["pc5.bin"])
    pc.media()
    time.sleep(0.2)
    os.remove(os.path.join(pc.col.media.dir(), "pc6.bin"))  # Anki looks again when its folder changes.
    with open(os.path.join(pc.col.media.dir(), "pc6.bin"), "wb") as f:
        f.write(b"changed")
    pc.media()
    time.sleep(0.3)
    pc.sync()
    same(len([n for n in os.listdir(pc.col.media.dir()) if n.startswith("音")]), 30, "files in Anki")
    kai.synced()
    same(kai.one("SELECT count(*) FROM media WHERE name = 'pc5.bin'"), "0", "deleted in Anki")
    file = kai.one("SELECT file FROM media WHERE name = 'pc6.bin'")
    with open(f"{kai.folder}/media/{file}", "rb") as f:
        same(f.read(), b"changed", "replaced in Anki")
    pc.col.close()


def main():
    shutil.rmtree(ROOT, ignore_errors=True)
    os.makedirs(ROOT)
    server = Server()
    try:
        test_download_and_study()
        test_upload(os.path.abspath(sys.argv[2]))
        test_choice()
        test_failures()
        test_media()
    finally:
        server.stop()
    print(f"sync: {checks} checks, {failures} failures")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
