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

- **Network: two things only.** The sync server you choose in Settings > Sync
  (none until you do), and, once a day unless you turn it off in Settings >
  About, GitHub's API, to ask for KaiCards' latest version (and, if you install
  it, GitHub's download hosts). No statistics. Links
  to web pages in a card are dropped, and a card's HTML can't load anything from
  the web.
- **The sync password isn't kept**, only the key the server gives for it, in
  `config/sync.txt`, unencrypted: whoever has the card can sync as you. Signing
  out, or changing the address, deletes it. The key and the password are sent
  only to that address, and never to where it redirects.
- **http or https.** With `http://` your password, key and cards travel
  unencrypted: use it only on your own network. With `https://` the certificate
  is checked against the console's root certificates; **Certificate check** off
  accepts any (for a certificate of your own), which lets someone in between
  read and change everything.
- **A full sync replaces one side**, and only after you choose which (a console
  with no cards, notes, reviews or decks yet takes the server's). Before a
  download replaces this console's collection, the old one is copied to
  `collection.before-sync.kaicards` (the last three are kept). If it fails or is cancelled, the cards
  here go back to how they were; pictures and sounds sync after them, and what
  already came stays.
- **Updates** install only when you ask, from this repository's releases, over
  `KaiCards.nro` in `sdmc:/switch/` (never another file), after checking the size and the SHA-256 GitHub gives. The releases aren't signed.
- **What it reads:** the decks you put in `sdmc:/kaicards/`, only when you
  choose one to import.
- **What it writes**, in the `config` folder next to its NRO: the collection
  (`collection.kaicards`, an SQLite file), the decks' pictures and sounds under
  `media/`, the settings, `sync.txt`, a copy of the collection while it's uploaded
  (`upload.anki2`), and `kaicards.log`, which lists failures to find problems
  (file names, error messages and counts, not your cards). Nothing there is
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
- **Pictures** are decoded by MuPDF, and WebP by libwebp 1.6.0 (32 MB and 16
  megapixels at most, checked before decoding; up to KaiCards 1.2.0 it was
  devkitPro's 1.0.2, from before CVE-2023-4863's fix); **sounds** by dr_mp3, dr_wav and stb_vorbis.
- **The sync server is trusted like a deck, and more**: what it sends is drawn
  and played like an imported deck, and a normal sync adds, changes and deletes
  cards and media as it says. Only sync with a server of yours.
- **Its answers**: zstd with limits on the decompressed size (64 MB, 128 MB for
  media), JSON, and zips of media read by libarchive (25 files, 100 MB each, 160
  MB in all).
  Media keep KaiCards' own file names, as an import's do.
- **libcurl** is devkitPro's (7.69.1, from 2020): vulnerabilities have been fixed
  in curl since. KaiCards only lets it use http and https.
- **Hardening.** The `.nro` is built with `-fstack-protector-strong` and
  `-fwrapv`. The host tests import real decks written by the official `anki`
  library and run under AddressSanitizer and UndefinedBehaviorSanitizer.
- **Libraries.** MuPDF, SQLite, zstd, libwebp and the others are listed with
  their licenses in [docs/legal.md](docs/legal.md).

The main remaining risks are the old libcurl and the libraries that parse a
deck: MuPDF (HTML, CSS and pictures), SQLite and the sound decoders. Only import decks from
sources you trust.
