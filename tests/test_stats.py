#!/usr/bin/env python3
"""KaiCards' stats against Anki's own: a made-up collection with two years of
random history is written with the official anki library, whose graphs must
say what stats.c says of the same collection imported.

Usage: test_stats.py <stats_cli>
"""
import json
import os
import random
import subprocess
import sys
import tempfile
import time

from anki.collection import Collection

DAY = 86400
RANGE_DAYS = (30, 90, 365, None)
RANGE_NAMES = ("one_month", "three_months", "one_year", "all_time")
KINDS = ("learn", "relearn", "young", "mature", "filtered")
PERIODS = ("today", "yesterday", "week", "month", "year", "all_time")
OUTCOMES = ("young_passed", "young_failed", "mature_passed", "mature_failed")
SLICES = 20
checks = failures = 0


def check(ok, what):
    global checks, failures
    checks += 1
    if not ok:
        failures += 1
        print("FAILED:", what)


def equal(ours, theirs, what):
    check(ours == theirs, f"{what}: ours {ours}, Anki's {theirs}")


def off_edge(secs, cutoff):
    """Not a day's very first second, which Anki's graphs count as the day before's."""
    return secs + 1 if (secs - cutoff) % DAY == 0 else secs


def card_values(rnd, index, now, today, fsrs):
    """type, queue, due, ivl, factor, data of a made-up card."""
    ivl = rnd.choice((1, 3, 9, 20, 21, 22, 45, 120, 400))
    memory = {"s": round(rnd.uniform(0.5, 200), 3), "d": round(rnd.uniform(1, 10), 3), "dr": 0.9}
    data = json.dumps(memory) if fsrs else ""
    kind = index % 10
    if kind < 2:
        return (0, 0, index, 0, 0, "")
    if kind == 2:
        return (1, 1, now + 600, 0, 0, data)
    if kind == 3:
        return (3, 3, today + 1, ivl, 2100, data)
    return (2, -1 if kind == 4 else 2, today + rnd.randint(-15, 200), ivl, rnd.randint(1300, 3300), data)


def add_reviews(col, rnd, cid, now, used):
    for _ in range(rnd.randint(1, 25)):
        at = off_edge(now - int(rnd.random() ** 2 * 700 * DAY), col.sched.day_cutoff) * 1000 + rnd.randint(0, 999)
        if at in used:
            continue
        used.add(at)
        kind = rnd.choice((0, 1, 1, 1, 1, 2, 3, 4, 5))
        ease = 0 if kind in (4, 5) else rnd.choice((1, 2, 3, 3, 3, 4))
        factor = 0 if kind in (3, 4) and rnd.random() < 0.5 else 2300
        last = rnd.choice((-600, -86400, -90000, 0, 1, 5, 20, 21, 60))
        col.db.execute("insert into revlog values (?,?,?,?,?,?,?,?,?)", at, cid, -1, ease, 10, last, factor,
                       rnd.randint(500, 60000), kind)


def set_last_review(col, cid, now):
    """As Anki does on each answer."""
    data = json.loads(col.db.scalar("select data from cards where id = ?", cid) or "{}")
    last = col.db.scalar("select max(id) from revlog where cid = ? and ease > 0", cid) or (now - 30 * DAY) * 1000
    if data:
        col.db.execute("update cards set data = ? where id = ?", json.dumps({**data, "lrt": last // 1000}), cid)


def build(folder, fsrs):
    rnd = random.Random(11)
    col = Collection(os.path.join(folder, "collection.anki2"))
    col.set_config("fsrs", fsrs)
    basic = col.models.by_name("Basic")
    decks = [col.decks.id("Zentari"), col.decks.id("Zentari::Verbs"), col.decks.id("Taravia")]
    for i in range(300):
        note = col.new_note(basic)
        note["Front"] = f"made-up {i}"
        note["Back"] = "x"
        col.add_note(note, decks[i % 3])
    now = int(time.time())
    used = set()
    on_edge = 0
    for index, cid in enumerate(col.db.list("select id from cards order by id")):
        added = now - rnd.randint(0, 700) * DAY - rnd.randint(0, 3600)
        on_edge += (added - col.sched.day_cutoff) % DAY == 0
        new_id = off_edge(added, col.sched.day_cutoff) * 1000 + index
        values = card_values(rnd, index, now, col.sched.today, fsrs)
        col.db.execute("update cards set id=?, type=?, queue=?, due=?, ivl=?, factor=?, data=?, reps=3 where id=?",
                       new_id, *values, cid)
        if values[0]:
            add_reviews(col, rnd, new_id, now, used)
            set_last_review(col, new_id, now)
    if on_edge:
        print(f"{on_edge} cards moved off a day's first second")
    return col, now


def until_today(values, bars, per):
    """A {day: count}, days up to 0 (today), as bars of per days, the last one ending today."""
    out = [0] * bars
    for day, n in values.items():
        i = bars - 1 - (-day) // per
        if day <= 0 and i >= 0:
            out[i] += n
    return out


def capped(values, bars, per, start=0):
    """A {value: count} as bars of per from start; what's over in the last."""
    out = [0] * bars
    for value, n in values.items():
        out[max(0, min(bars - 1, (value - start) // per))] += n
    return out


def compare_reviews(ours, theirs, label, number):
    days = RANGE_DAYS[number]
    within = {d: r for d, r in theirs.reviews.count.items() if days is None or d > -days}
    for kind in KINDS:
        counts = {d: getattr(r, kind) for d, r in within.items()}
        equal(ours[kind], until_today(counts, len(ours[kind]), ours[kind + "_per"]), f"{label} reviews, {kind}")
    equal(ours["review_total"], sum(getattr(r, k) for r in within.values() for k in KINDS), f"{label} review total")
    equal(ours["studied_days"], sum(any(getattr(r, k) for k in KINDS) for r in within.values()), f"{label} studied days")
    seconds = sum(getattr(theirs.reviews.time[d], k) for d in within for k in KINDS) / 1000
    check(abs(ours["review_seconds"] - seconds) <= 1, f"{label} time: ours {ours['review_seconds']}, Anki's {seconds}")
    hours = getattr(theirs.hours, RANGE_NAMES[number])
    equal(ours["hours"], [h.total for h in hours], f"{label} hours")
    equal(ours["hours_correct"], [h.correct for h in hours], f"{label} hours, correct")
    buttons = getattr(theirs.buttons, RANGE_NAMES[number])
    equal(ours["buttons"], [*buttons.learning, *buttons.young, *buttons.mature], f"{label} buttons")


def compare_days(ours, theirs, label, days):
    added = {d: n for d, n in theirs.added.added.items() if days is None or d > -days}
    equal(ours["added"], until_today(added, len(ours["added"]), ours["added_per"]), f"{label} added")
    equal(ours["added_total"], sum(added.values()), f"{label} added total")
    due = {d: n for d, n in theirs.future_due.future_due.items() if days is None or d < days}
    equal(ours["due"], capped(due, len(ours["due"]), ours["due_per"]), f"{label} due")
    equal(ours["due_total"], sum(due.values()), f"{label} due total")
    equal(ours["due_tomorrow"], due.get(1, 0), f"{label} due tomorrow")


def compare_today(ours, theirs, label):
    today = theirs.today
    equal(ours["today"], [today.answer_count, today.answer_millis // 1000, today.answer_count - today.correct_count],
          f"{label} today")
    kinds = ours["today_kinds"]
    equal([kinds[0], kinds[1], kinds[2] + kinds[3], kinds[4]],
          [today.learn_count, today.relearn_count, today.review_count, today.early_review_count], f"{label} today's kinds")
    expected = [getattr(getattr(theirs.true_retention, p), o) for p in PERIODS for o in OUTCOMES]
    equal(ours["retention"], expected, f"{label} true retention")


def compare_cards(ours, theirs, label, fsrs):
    intervals = theirs.intervals.intervals
    equal(ours["intervals"], capped(intervals, len(ours["intervals"]), ours["intervals_per"]), f"{label} intervals")
    if not fsrs:
        equal(ours["ease"], capped(theirs.eases.eases, len(ours["ease"]), ours["ease_per"], 130), f"{label} ease")
        check(abs(ours["median_ease"] - theirs.eases.average) < 1,
              f"{label} median ease {ours['median_ease']}, Anki's {theirs.eases.average}")
        return
    stability = theirs.stability.intervals
    equal(ours["stability"], capped(stability, len(ours["stability"]), ours["stability_per"]), f"{label} stability")
    equal(ours["memory_cards"], sum(theirs.difficulty.eases.values()), f"{label} cards with a memory")
    equal(ours["difficulty"], capped(theirs.difficulty.eases, SLICES, 5), f"{label} difficulty")
    check(abs(ours["median_difficulty"] - theirs.difficulty.average) < 1,
          f"{label} median difficulty {ours['median_difficulty']}, Anki's {theirs.difficulty.average}")
    # Anki counts the seconds since the last review, KaiCards the days.
    r = theirs.retrievability
    check(abs(ours["average_retrievability"] - r.average) <= 2,
          f"{label} average retrievability {ours['average_retrievability']}, Anki's {r.average}")
    check(abs(ours["remembered"] - r.sum_by_card) <= 0.02 * sum(r.retrievability.values()) + 1,
          f"{label} remembered {ours['remembered']}, Anki's {r.sum_by_card}")


def compare_calendar(ours, theirs, label, now):
    first = -(time.gmtime(now - 4 * 3600).tm_yday - 1)  # January 1, in days from today.
    by_day = {d: sum(getattr(r, k) for k in KINDS) for d, r in theirs.reviews.count.items()}
    equal(ours["calendar"], [by_day.get(first + i, 0) for i in range(len(ours["calendar"]))], f"{label} calendar")
    best = run = 0
    for d in range(min(by_day), 1):
        run = run + 1 if by_day.get(d) else 0
        best = max(best, run)
    equal(ours["best_streak"], best, f"{label} best streak")


def compare(cli, folder, package, now, fsrs, graphs):
    for deck, theirs in graphs.items():
        for number, days in enumerate(RANGE_DAYS):
            home = os.path.join(folder, f"home-{deck}-{number}")
            os.makedirs(home)
            run = subprocess.run(["setarch", os.uname().machine, "-R", cli, home, package, str(now), str(int(fsrs)), str(number), deck],
                                 capture_output=True, text=True)
            if run.returncode:
                check(False, f"stats_cli failed: {run.stderr}")
                continue
            ours = json.loads(run.stdout)
            label = f"{'FSRS' if fsrs else 'SM-2'}, deck {deck}, {days or 'all'} days:"
            compare_reviews(ours, theirs, label, number)
            compare_days(ours, theirs, label, days)
            compare_today(ours, theirs, label)
            compare_cards(ours, theirs, label, fsrs)
            compare_calendar(ours, theirs, label, now)


def main():
    cli = os.path.abspath(sys.argv[1])
    os.environ["TZ"] = "UTC"
    for fsrs in (True, False):
        with tempfile.TemporaryDirectory() as folder:
            col, now = build(folder, fsrs)
            graphs = {"-": col._backend.graphs(search="", days=0),
                      "Zentari": col._backend.graphs(search="deck:Zentari", days=0)}
            package = os.path.join(folder, "made-up.colpkg")
            col.export_collection_package(package, include_media=False, legacy=False)
            compare(cli, folder, package, now, fsrs, graphs)
    print(f"{checks} checks, {failures} failures")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
