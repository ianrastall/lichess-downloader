# What Lichess Downloader is made of

**The program** is in the public domain. See `LICENSE`. It is not made by Lichess and has no connection with it.

**Qt 6** (Core, Gui, Widgets and the Windows platform plugin) is used under the GNU Lesser General Public License, version 3: `LGPL-3.0-only.txt` and `GPL-3.0-only.txt`. It is linked dynamically: you may replace the Qt files beside the program with your own build of the same version. Its source is at <https://download.qt.io/archive/qt/>. Work of others inside Qt is listed in `Qt-third-party.txt`.

**Zstandard 1.5.6** (`libzstd.dll`), by Meta Platforms and contributors, is used under its BSD licence: `Zstandard.txt`. It is the file published at <https://github.com/facebook/zstd/releases/tag/v1.5.6>, unchanged.

**The Microsoft Visual C++ runtime** is included under the terms of Visual Studio for redistributable files.

## What it downloads

Lichess gives the [open database](https://database.lichess.org) and the [table of openings](https://github.com/lichess-org/chess-openings) to the public domain (Creative Commons CC0 1.0). Studies, and comments in broadcasts, belong to those who wrote them.
