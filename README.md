# KaiCards

Flashcards for Switch 2 homebrew under [kaiHEN](https://github.com/ouncebrew/kaihen),
a sibling of KaiPlayer, KaiRadio, KaiVideo and KaiReader. KaiCards studies the
decks you make in Anki: copy an `.apkg` or `.colpkg` to the SD card, import it,
and review with the same buttons and the same scheduling (FSRS or SM-2).

KaiCards is not Anki and isn't made by Anki's makers. It reads the files Anki
exports.

![The reviewer: a card's answer with furigana, and the four buttons with their next intervals](docs/screenshots/review.png)

| Decks | Stats |
|---|---|
| ![The deck list with its New, Learn and Due columns](docs/screenshots/decks.png) | ![The stats: today, the cards by state and a year of study in the calendar](docs/screenshots/stats.png) |

## What it does

- **Imports Anki decks**: `.apkg` (one deck) and `.colpkg` (a whole collection),
  in all three of Anki's formats (current, "support older Anki versions", and the
  oldest). Notes come with their note types, their cards' scheduling and review
  history, FSRS memory, and their pictures and sounds. Importing the same deck
  again keeps what's already there.
- **Studies like Anki on the desktop**: the deck list with its New / Learn / Due
  columns and subdecks, a deck's overview with *Study now*, and the reviewer:
  *Show answer*, then **Again, Hard, Good, Easy** with each one's next interval
  over its button. Daily limits per deck (subdecks count toward their parent),
  learning and relearning steps, burying, leeches, undo.
- **FSRS-6 and SM-2**: FSRS (the default) with its desired retention, or Anki's
  older SM-2 with ease, easy bonus, interval modifier and the rest. Both are ports
  of Anki's own scheduler, with its interval spread ("fuzz").
- **Cards as the deck draws them**: each note type's templates and CSS, cloze
  deletions (with hints), furigana, `{{type:}}` answers typed with the console's
  keyboard, pictures, and `[sound:]` files (MP3, Ogg Vorbis, WAV). Night mode, or
  each deck's own colors. Japanese, Chinese and Korean use the console's fonts.
- **Add and edit notes**, with any note type and deck. Create, rename and delete
  decks; share options between decks with presets.
- **Syncs with your own Anki sync server** (the one inside Anki), so Anki,
  AnkiDroid, AnkiMobile and KaiCards share your progress: cards, reviews, decks,
  options, pictures and sounds. See [Sync](#sync). Not with AnkiWeb, whose terms
  only allow Anki's own apps.
- **Browse** cards with Anki-style searches (`deck:`, `tag:`, `is:due`,
  `is:new`, `is:suspended`, `card:`, `note:`, words, `-not`), preview, edit,
  suspend.
- **Stats**, counted as Anki counts them, for all decks or one, over a month, three
  months, a year or everything: today, the cards by state, a calendar of each year
  with the days in a row, what's due and added, reviews by kind, true retention,
  answer buttons, hours, intervals, ease, and FSRS's stability, difficulty and
  retrievability.
- English and Spanish; the Kai apps' + menu, Settings, accent colors and
  backgrounds; touch and buttons everywhere. Drawn at 1080p on the console's
  screen, sharper on a 4K TV.

## What it doesn't do (yet)

- **Sync with AnkiWeb**: its terms only allow Anki's own apps.
- **Export** back to Anki.
- **Add-ons**: they're Python programs for Anki on the desktop, and can't run here.
- **JavaScript** in card templates: cards that need it show without it.
- **MathJax and LaTeX**, image occlusion, and the FSRS optimizer (KaiCards uses
  FSRS-6's default parameters, or the ones your deck brought).

## Install

1. A Switch 2 with **kaiHEN** running.
2. Copy `KaiCards.nro` to `sdmc:/switch/kaicards/`.
3. In Anki on your computer, **File > Export**, choose *Anki Deck Package*
   (`.apkg`) or *Anki Collection Package* (`.colpkg`), and copy the file to
   **`sdmc:/kaicards/`**. KaiDrop does it over Wi-Fi.
4. Open KaiCards, press **−** (Import), and choose the file.

> **Don't take the microSD card out while kaiHEN is running**, and especially
> not during an import.

KaiCards keeps its collection (`collection.kaicards`, an SQLite file), its media
and its settings in a `config` folder next to its NRO.

## Sync

1. Run Anki's [sync server](https://docs.ankiweb.net/sync-server.html) on a PC or
   NAS on your network, with a user and a password of your choice. For instance,
   with Python: `pip install anki`, then
   `SYNC_USER1=user:password python -m anki.syncserver` (port 8080).
2. In Anki, **Preferences > Syncing > Self-hosted sync server** (AnkiDroid and
   AnkiMobile have it too): type `http://<your PC>:8080/` and sync.
3. In KaiCards, **+ > Settings > Sync**: the same **Server**, then **Account**.
4. The first time, choose which collection to keep: the server's or this
   console's. From then on **+ > Sync** (or **Sync at start**) joins both sides.

When both sides can't be joined (a note type's fields changed, for instance),
KaiCards asks again which to keep, as Anki does. The password isn't kept. Filtered
decks' cards are shown in their own decks. KaiCards never deletes media from the
server.

## Controls

| Screen | Buttons |
|---|---|
| Decks | **A** open the deck · **X** options · **Y** add a note · **−** import · **←/→** hide or show subdecks · **ZL/ZR** tabs · **+** menu |
| Overview | **A** study now · **X** options · **Y** add · **B** back |
| Question | **A** show answer · **X** type the answer (`{{type:}}` cards) · **Y** replay the sound · **−** undo · **B** back |
| Answer | **ZL** Again · **L** Hard · **R** Good · **ZR** Easy, or **←/→** and **A** · **↑/↓** or the right stick scroll a long card |
| Browse | **Y** search · **A** preview · **X** edit · **−** suspend |

Everything can be touched too: rows, buttons, the card (a tap shows the answer),
and long cards scroll with a finger.

## Building

KaiCards builds with Docker:

```powershell
docker build -t kaicards-devkit mupdf                    # MuPDF for Switch 2, with KaiCards' patch
docker build -t kaicards-host -f tests/Dockerfile.host .
.\build.ps1           # KaiCards.nro
.\build.ps1 test      # host tests, with real decks written by the anki library
.\build.ps1 preview   # the screens, rendered to tests\preview\build\shots
```

## License

KaiCards is free software under the **GNU Affero General Public License 3.0 or
later** (`LICENSE`): it links MuPDF (AGPL) and ports Anki's scheduler (AGPL).
Copyright (c) 2026 Mizuiro. See [docs/legal.md](docs/legal.md) for every
component and its license.
