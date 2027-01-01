# Lichess Downloader

Downloads games, puzzles, evaluations and openings from [Lichess](https://lichess.org) for Windows, and keeps only the games you want. It has a C17 core with two routines in assembly, and a C++23 window made with Qt. It is the successor of Download Lichess 0.1.1. Not made by Lichess.

![Games of a player, with a filter](docs/player.png)

## Install

Download `LichessDownloaderSetup.exe` from the [latest release](https://github.com/ianrastall/lichess-downloader/releases/latest) and run it. It is for 64-bit Windows 10 (1809 or later) or 11, installs for the current user without administrator rights, and adds **Lichess Downloader** to the Start menu. A later installer updates the copy that is there. It is not signed, so Windows may warn about it. Remove it under Installed apps; downloads and settings stay.

## What it gets

| | |
| --- | --- |
| **Players and API** | Games of a player (opponent, colour, kind, dates, rated, number), games by ID, arena and Swiss tournaments, studies, broadcasts, and your own imported and bookmarked games |
| **Standard games** | Whole months of the [open database](https://database.lichess.org), since January 2013 |
| **Variants** | The same for antichess, atomic, chess960, crazyhouse, horde, King of the Hill, Racing Kings and three-check |
| **Broadcasts** | Months of over-the-board tournaments |
| **Puzzles** | All of them, or by rating, popularity, theme and opening, as CSV, JSON or PGN |
| **Evaluations** | Everything, the deepest of each position, or a CSV |
| **Openings** | The table of names and ECO codes, with moves and positions |

## The filter

For everything that is games: leave out **bullet** or any other speed, set the **fewest and most moves**, keep **standard chess only**, keep only games that **end in checkmate**. Also by rating of both players or their average, without bots, with computer evaluations, and played to an end.

- A move is a full one, as it is numbered: White's and Black's together.
- "Standard chess only" leaves out variants and games that began from another position.
- "Ends in checkmate" reads the moves. A game that was resigned one move before mate is left out.
- Speeds are those of Lichess: bullet is less than 3 minutes for 40 moves. A game whose speed cannot be told is kept.

For games of a player, Lichess is asked only for the speeds that the filter keeps. For a month of the open database the whole file has to come first. Keep it, and another filter needs no second download.

![Months of the open database](docs/months.png)

## Good to know

- A month of today has about 30 GB packed and seven times that unpacked. With a filter only the games that pass are unpacked. The window says how much room the folder has.
- A file of the open database that was stopped goes on where it was, also after a restart: download it again to the same folder. Each is compared with the checksum that Lichess publishes.
- A file gets its name only when it is complete.
- Lichess sends the games of a player at 20 to 60 a second, and only one export at a time. Asked to slow down, the program waits a minute and goes on.
- An access token is needed only for what is private. It goes to lichess.org and nowhere else, and is kept only if you tick the box, encrypted by Windows.
- Ctrl+1 to Ctrl+7 choose what to download, Ctrl+Enter downloads.

`lichess-cli.exe` beside the program does the same from the command line. Run it alone to see how. `lichess-cli filter FILE --mate` filters a `.pgn` or `.pgn.zst` that is here already.

## Build and test

This needs Visual Studio 2026 with C++, CMake 3.28, Ninja, PowerShell 7 and Qt 6.12 for MSVC (x64). In an x64 developer prompt, with `Qt6_ROOT` set to the folder of Qt:

    cmake --preset windows-msvc-release
    cmake --build --preset windows-msvc-release
    ctest --preset windows-msvc-release
    pwsh -File installer\build.ps1

The last one makes `LichessDownloaderSetup.exe` and also needs Inno Setup 6. See [HANDOFF.md](HANDOFF.md) for the rest.

## Licence

Public domain ([Unlicense](LICENSE)). Qt and Zstandard have their own terms: [NOTICE.md](NOTICE.md).
