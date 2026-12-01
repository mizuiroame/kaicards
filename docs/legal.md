# Legal

KaiCards is free software: you can redistribute it and/or modify it under the
terms of the **GNU Affero General Public License** as published by the Free
Software Foundation, version 3 or (at your option) any later version. See
`LICENSE`. Copyright (c) 2026 Mizuiro.

## Not affiliated

KaiCards is not made by, endorsed by, or affiliated with the makers of Anki,
nor with Nintendo. "Anki" is the name of their software; KaiCards only reads the
deck files Anki exports, and syncs with an Anki sync server of your own, and says so. "Nintendo Switch" is Nintendo's trademark.

## AnkiWeb

AnkiWeb's [terms](https://ankiweb.net/account/terms) only allow Anki's own apps
(Anki, AnkiMobile, AnkiDroid), so KaiCards never connects to it: any address of
ankiweb.net is refused. It syncs with the [sync server](https://docs.ankiweb.net/sync-server.html)
that comes inside Anki, run by you.

## What KaiCards contains, and their licenses

The license texts are in `third_party/`.

| Component | Use | License |
|---|---|---|
| Anki (scheduler logic, file formats) | `source/sched.c` ports `rslib/src/scheduler/states`; the importer follows Anki's `.proto` formats; `source/sync*.c` port the client half of `rslib/src/sync` | AGPL-3.0-or-later (`third_party/Anki-NOTICE.txt`) |
| fsrs-rs (Open Spaced Repetition) | FSRS-6 formulas and default parameters (`source/fsrs.c`) | BSD 3-Clause (`fsrs-rs-BSD-3-Clause.txt`) |
| MuPDF (Artifex) | Drawing cards' HTML and CSS, reading `.apkg` zips | AGPL-3.0 (`MuPDF-AGPL-3.0.txt`) |
| FreeType, HarfBuzz, Gumbo, libjpeg, OpenJPEG, jbig2dec, lcms2, brotli, zlib | Inside MuPDF | Their own (`third_party/`) |
| libarchive, Expat, XZ (liblzma), LZ4, bzip2 | Linked with MuPDF on the console | Their own (`third_party/`) |
| SQLite 3.54.1 | The collection | Public domain (`SQLite-public-domain.txt`) |
| Zstandard | Anki's compressed files | BSD (`zstd-BSD.txt`) |
| libwebp 1.6.0's decoder (Google) | WebP pictures in cards | BSD 3-Clause (`libwebp-BSD-3-Clause.txt`) |
| curl | Syncing, the update check | curl (`curl-LICENSE.txt`) |
| Jansson | Anki's older JSON, syncing, GitHub's answers | MIT (`Jansson-MIT.txt`) |
| dr_mp3, dr_wav, stb_vorbis, stb_image, stb_truetype | Sounds, pictures, fonts | Public domain / MIT-0 (in the files) |
| Noto Sans | The app's text | SIL OFL 1.1 (`NotoSans-OFL.txt`) |
| libnx, libounce | The console | ISC |
| Mesa | GPU drawing | MIT (`Mesa-MIT.txt`, `Mesa-license.rst`) |

The test decks in `tests/` are written by the official `anki` Python library
(AGPL-3.0) when the tests run; every word in them is made up.
