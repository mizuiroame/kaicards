# Security policy

## Supported versions

Only the [latest release](https://github.com/mizuiroame/kaicards/releases/latest)
gets security fixes. Please check that a problem still happens with it before
reporting.

## Reporting a vulnerability

Please don't open a public issue for a security problem. Report it privately
instead: on this repository's **Security** tab, choose **Report a
vulnerability**. Say which version you used, what you did and what happened,
and, if you can, attach the deck (`.apkg` or `.colpkg`) that shows it.

KaiCards is a hobby project kept by one person. Reports are read and answered
as time allows; once a fix is released, the report can be made public, and
you're credited in the release notes unless you'd rather not be.

## Scope

In scope: KaiCards' own code and how it uses its libraries. For instance, a
deck that can crash KaiCards or make it run code, or read or write files
outside its own folders.

Out of scope: kaiHEN, the console's system software, Anki itself, and bugs that
belong to a bundled library alone (please report those upstream too; KaiCards
updates them when there's a fix).

## How KaiCards handles your data

Under kaiHEN, homebrew runs with broad system access, so a bug in an app that
reads untrusted files could affect the whole console. KaiCards keeps what it
touches small:

- **No network.** KaiCards connects to nothing: no sync, no update check, no
  statistics. Links to web pages in a card are dropped, and a card's HTML can't
  load anything from the web.
- **What it reads:** the decks you put in `sdmc:/kaicards/`, only when you
  choose one to import.
- **What it writes**, in the `config` folder next to its NRO: the collection
  (`collection.kaicards`, an SQLite file), the decks' pictures and sounds under
  `media/`, the settings, and `kaicards.log`, which lists failures to find
  problems (file names and error messages, not your cards). Nothing there is
  encrypted: whoever has the card can read your notes and your study history.
- **Media names come from KaiCards, not from the deck.** A deck's pictures and
  sounds are saved under names KaiCards makes (a hash, in 256 subfolders), and
  a card finds them by looking the deck's name up in the collection, so a name
  like `../../hbmenu.nro` in a deck can't reach any other file.

## Untrusted input

A deck is a zip file holding an SQLite database, JSON or protobuf settings, and
media; Anki's newest format compresses each of them with zstd.

- **The package** is opened by MuPDF's zip reader and zstd. The deck's
  database is copied to a temporary file and read with SQLite (built without
  extension loading), only with KaiCards' own queries; its JSON settings by
  Jansson and its protobuf ones by KaiCards' own bounds-checked reader.
- **Cards** are HTML and CSS drawn by MuPDF, with limits on how long a card's
  HTML can grow (4 MB), on how deep its template sections go and on a CSS
  `@import` (2 MB). No JavaScript runs.
- **Pictures** are decoded by MuPDF, and WebP by libwebp (32 MB and 16
  megapixels at most); **sounds** by dr_mp3, dr_wav and stb_vorbis.
- **Hardening.** The `.nro` is built with `-fstack-protector-strong` and
  `-fwrapv`. The host tests import real decks written by the official `anki`
  library and run under AddressSanitizer and UndefinedBehaviorSanitizer.
- **Libraries.** MuPDF, SQLite, zstd, libwebp and the others are listed with
  their licenses in [docs/legal.md](docs/legal.md).

The main remaining risk is in the libraries that parse a deck: MuPDF (HTML,
CSS and pictures), SQLite and the sound decoders. Only import decks from
sources you trust.
