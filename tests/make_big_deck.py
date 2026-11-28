#!/usr/bin/env python3
"""A big made-up deck for timing KaiCards (not part of the normal tests):
NOTES notes of "Basic (and reversed card)" (two cards each) in a few subdecks,
one short sound per note for SOUNDS of them, some history. Written by the
official anki library, in Anki's current format.

Usage: make_big_deck.py <out.apkg> [notes] [sounds]
"""
import os
import random
import struct
import sys
import tempfile

from anki.collection import Collection, ExportAnkiPackageOptions


def wav(seed):
    rate, frames = 8000, 800
    samples = b"".join(struct.pack("<h", ((i * (seed % 7 + 3)) % 200 - 100) * 50) for i in range(frames))
    return (b"RIFF" + struct.pack("<I", 36 + len(samples)) + b"WAVEfmt " +
            struct.pack("<IHHIIHH", 16, 1, 1, rate, rate * 2, 2, 16) + b"data" + struct.pack("<I", len(samples)) +
            samples)


def main():
    out = sys.argv[1]
    notes = int(sys.argv[2]) if len(sys.argv) > 2 else 10000
    sounds = int(sys.argv[3]) if len(sys.argv) > 3 else 2000
    rnd = random.Random(7)
    syllables = ["ka", "ze", "lo", "mi", "tor", "va", "shen", "ru", "pel", "dax", "o", "ni"]
    with tempfile.TemporaryDirectory() as folder:
        col = Collection(os.path.join(folder, "collection.anki2"))
        model = col.models.by_name("Basic (and reversed card)")
        decks = [col.decks.id(f"Big Made-up::Part {i + 1}") for i in range(5)]
        for i in range(notes):
            note = col.new_note(model)
            word = "".join(rnd.choice(syllables) for _ in range(rnd.randint(2, 4)))
            note["Front"] = f"meaning {i}"
            back = f"{word} <b>{i}</b>"
            if i < sounds:
                name = f"sound_{i}.wav"
                col.media.write_data(name, wav(i))
                back += f" [sound:{name}]"
            note["Back"] = back
            col.add_note(note, decks[i % len(decks)])
        col.decks.select(decks[0])
        for rating in [3, 3, 4, 1, 3] * 40:
            card = col.sched.getCard()
            if not card:
                break
            col.sched.answerCard(card, rating)
        options = ExportAnkiPackageOptions(with_scheduling=True, with_deck_configs=True, with_media=True, legacy=False)
        col.export_anki_package(out_path=out, options=options, limit=None)
        col.close()
    print(out, os.path.getsize(out))


if __name__ == "__main__":
    main()
