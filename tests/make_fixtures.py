#!/usr/bin/env python3
"""Made-up decks for KaiCards' tests and previews, written by the official
anki library (in the kaicards-host image) so they are real Anki files:

  latest.apkg   Anki's current format (collection.anki21b, zstd, MediaEntries)
  legacy.apkg   "Support older Anki versions" (collection.anki21, JSON media list)
  full.colpkg   a whole collection, current format

Every word in them is invented for the tests. Usage: make_fixtures.py <out folder>
"""
import os
import struct
import sys
import tempfile
import zlib

from anki.collection import Collection, ExportAnkiPackageOptions


def png(width, height, rgb):
    """A plain-colored PNG."""
    raw = b"".join(b"\x00" + bytes(rgb) * width for _ in range(height))

    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)

    header = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")


def wav(seconds=0.3, rate=22050):
    """A short quiet tone."""
    import math

    frames = int(seconds * rate)
    samples = b"".join(struct.pack("<h", int(3000 * math.sin(i * 440 * 2 * math.pi / rate))) for i in range(frames))
    return (b"RIFF" + struct.pack("<I", 36 + len(samples)) + b"WAVEfmt " +
            struct.pack("<IHHIIHH", 16, 1, 1, rate, rate * 2, 2, 16) + b"data" + struct.pack("<I", len(samples)) +
            samples)


def build(folder):
    path = os.path.join(folder, "collection.anki2")
    col = Collection(path)
    col.media.write_data("blue square.png", png(64, 48, (40, 90, 200)))
    col.media.write_data("tone.wav", wav())
    col.media.write_data("café.png", png(32, 32, (200, 120, 40)))  # A name the Switch 2 would hide.

    basic = col.models.by_name("Basic")
    reversed_type = col.models.by_name("Basic (and reversed card)")
    cloze = col.models.by_name("Cloze")
    verbs = col.decks.id("Zentari::Verbs")
    places = col.decks.id("Made-up Places")

    words = [("to wander", "velmar"), ("to sing", "orunti"), ("to build", "kastero"), ("to rest", "dulmen")]
    for english, word in words:
        note = col.new_note(reversed_type)
        note["Front"] = english
        note["Back"] = word + " [sound:tone.wav]"
        note.tags = ["zentari", "verbs"]
        col.add_note(note, verbs)
    note = col.new_note(basic)
    note["Front"] = 'Which color is Lake Ombrel? <img src="blue square.png">'
    note["Back"] = "Deep blue"
    col.add_note(note, places)
    note = col.new_note(basic)
    note["Front"] = 'The flag of Taravia <img src="café.png">'
    note["Back"] = "Orange"
    col.add_note(note, places)
    note = col.new_note(cloze)
    note["Text"] = "The capital of {{c1::Mirelle::a city}} is on the river {{c2::Ostra}}."
    col.add_note(note, places)

    # Some history: FSRS on, a few answers, so cards carry memory states and reviews.
    config = col.decks.config_dict_for_deck_id(verbs)
    col.set_config("fsrs", True)
    col.decks.save(config)
    col.decks.select(verbs)
    for rating in (3, 3, 1, 4, 3):
        card = col.sched.getCard()
        if not card:
            break
        col.sched.answerCard(card, rating)
    return col


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    with tempfile.TemporaryDirectory() as folder:
        col = build(folder)
        for name, legacy in (("latest.apkg", False), ("legacy.apkg", True)):
            options = ExportAnkiPackageOptions(with_scheduling=True, with_deck_configs=True, with_media=True,
                                               legacy=legacy)
            col.export_anki_package(out_path=os.path.join(out, name), options=options, limit=None)
        col.export_collection_package(os.path.join(out, "full.colpkg"), include_media=True, legacy=False)
        col.close()


if __name__ == "__main__":
    main()
