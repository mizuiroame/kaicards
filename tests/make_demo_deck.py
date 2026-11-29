#!/usr/bin/env python3
"""A made-up Japanese deck for KaiCards' screenshots, written by the official
anki library: sentences with furigana, a highlighted word, its meaning and a
pitch-accent mark, in a note type of its own. Every sentence is written for
this deck. Usage: make_demo_deck.py <out.apkg>
"""
import os
import sys
import tempfile

from anki.collection import Collection, ExportAnkiPackageOptions

CSS = """
.card { font-family: sans-serif; font-size: 22px; text-align: center; color: #222; background-color: #fff; }
.nightMode.card { color: #e8e8ee; }
.word { font-size: 46px; margin: 18px 0 10px; }
.sentence { font-size: 34px; margin: 10px 0 18px; }
.sentence b { color: #36c8d8; }
.meaning { font-size: 26px; margin-top: 8px; }
.note { font-size: 18px; color: #999; margin-top: 6px; }
.pitch { font-size: 22px; color: #aaa; }
"""
QFMT = '<div class="word">{{furigana:Word}}</div><div class="sentence">{{kanji:Sentence}}</div>'
AFMT = ('<div class="word">{{furigana:Word}}</div><div class="sentence">{{furigana:Sentence}}</div>'
        '<hr id=answer><div class="pitch">{{Pitch}}</div><div class="meaning">{{Meaning}}</div>'
        '<div class="note">{{Note}}</div>')

NOTES = [
    ("図書館[としょかん]", "毎週[まいしゅう]<b>図書館[としょかん]</b>で 本[ほん]を 借[か]ります。", "library",
     "I borrow books at the <b>library</b> every week.", 'と<span style="text-decoration:overline">しょかん</span>'),
    ("散歩[さんぽ]", "朝[あさ]ごはんの 後[あと]で 公園[こうえん]を <b>散歩[さんぽ]</b>しました。", "a walk",
     "After breakfast I took a <b>walk</b> in the park.", 'さ<span style="text-decoration:overline">んぽ</span>'),
    ("雨[あめ]", "今日[きょう]は 一日中[いちにちじゅう]<b>雨[あめ]</b>が 降[ふ]っています。", "rain",
     "It has been <b>raining</b> all day today.", "あめ"),
    ("手紙[てがみ]", "おばあちゃんに <b>手紙[てがみ]</b>を 書[か]きました。", "letter",
     "I wrote a <b>letter</b> to my grandmother.", 'て<span style="text-decoration:overline">がみ</span>'),
    ("駅[えき]", "<b>駅[えき]</b>まで 歩[ある]いて 十分[じゅっぷん]です。", "station",
     "It's a ten-minute walk to the <b>station</b>.", 'え<span style="text-decoration:overline">き</span>'),
    ("料理[りょうり]", "父[ちち]は 週末[しゅうまつ]に <b>料理[りょうり]</b>を 作[つく]ります。", "cooking",
     "My father does the <b>cooking</b> on weekends.", 'りょ<span style="text-decoration:overline">うり</span>'),
]


def main():
    out = sys.argv[1]
    with tempfile.TemporaryDirectory() as folder:
        col = Collection(os.path.join(folder, "collection.anki2"))
        mm = col.models
        model = mm.new("Japanese sentence (demo)")
        for name in ("Word", "Sentence", "Meaning", "Pitch", "Note"):
            mm.add_field(model, mm.new_field(name))
        template = mm.new_template("Reading")
        template["qfmt"], template["afmt"] = QFMT, AFMT
        mm.add_template(model, template)
        model["css"] = CSS
        mm.add(model)
        deck = col.decks.id("Japanese::Everyday words")
        for word, sentence, meaning, english, pitch in NOTES:
            note = col.new_note(model)
            note["Word"], note["Sentence"], note["Meaning"], note["Note"] = word, sentence, meaning, english
            note["Pitch"] = pitch
            col.add_note(note, deck)
        options = ExportAnkiPackageOptions(with_scheduling=True, with_deck_configs=True, with_media=True,
                                           legacy=False)
        col.export_anki_package(out_path=out, options=options, limit=None)
        col.close()


if __name__ == "__main__":
    main()
