# Lichess Downloader 0.1.0 – handoff

31 December 2026. Complete first version: engine, services, command line, window, installer. Installed on this computer on 31 December 2026. Published at <https://github.com/ianrastall/lichess-downloader>.

Ported from **Download Lichess 0.1.1**, which is C# with WinUI 3 over a Rust core: `D:\jupiter\boardroom`, in `apps/DownloadLichess`, `core/titania-lichess`, `-chess`, `-pgn` and `-base`, with the same again in `D:\dev\proj\titania-tools`. It was installed in `D:\Download Lichess` and was uninstalled on 31 December 2026, after the new one had been installed and checked; its settings stay in `%LOCALAPPDATA%\Titania Tools\Download Lichess`. An older one in Python is `D:\.Chess-Nerd\Lichess-Downloader.py`. None of the sources was changed.

## Layout

| Folder | Holds |
| --- | --- |
| `core/` | C17. `lichess.h` is all that others use. Games and filter (`games.c`), sieve, unpacking, puzzles, evaluations (`work.c`), chess rules, openings, catalogue, addresses of the API (`request.c`), files and checksums (`windows_files.c`). No network. |
| `core/asm/x64/` | `ld_find_byte` and `ld_find_pair` with AVX2. `kernels.c` has the C versions and chooses; `ld_use_assembly(false)` forces C. |
| `services/` | C++23. `Http` is WinHTTP, asynchronous, cancelled by a `std::stop_token`. `Downloader` runs a job. `Settings`, and `TokenStore` on the Credential Manager. |
| `viewmodels/` | Qt Core only. `DownloadModel` holds all choices, says what is wrong with them and makes the jobs; `MonthsModel` the months; `QueueModel` runs one job at a time in the background. |
| `app/` | Qt Widgets. `forms.cpp` has a page for each source and the filter. `smoke.cpp` is the test that uses the window. |
| `cli/` | `lichess-cli`, also with `bench` |
| `third_party/zstd/` | The official DLL. The build checks its checksum and makes the import library. |

## Decisions

- **SHA-256 is Windows' own** (bcrypt), not assembly: this processor has no SHA instructions, and it is faster than the line.
- **Reading and unpacking have a thread of their own**, a few blocks ahead of the filter.
- **Partly downloaded files are called `NAME.TAG.part`**, as the original called them, so it can go on with them. The tag is the version on the server.
- **WinHTTP takes a connection that closes early for the end of the answer.** `Response::next` compares with the length. Where there is none (games come in chunks) it asks first how much is there: a plain read waits for a full 256 KB and loses them all when the connection breaks.
- **Lichess rounds up.** Asked for 40 games of several speeds it sends 50. The sieve stops at the number that was asked for.

## Assembly, measured

i7-10700, one thread for the filter, MSVC 14.52 Release, 500 MB of real games (283,193, the start of `D:\.Chess-Nerd\online-db-2025-02.pgn`, from Chess.com), file in the cache, best of three: `lichess-cli bench FILE <filter>`.

| Filter | C | Assembly | |
| --- | ---: | ---: | ---: |
| No bullet, standard, mate, 10 to 60 moves | 1.49 s | 1.04 s | 1.4 × |
| No bullet, standard (tags only) | 0.41 s | 0.24 s | 1.7 × |
| With evaluations | 0.43 s | 0.26 s | 1.6 × |

The C is with the `memchr` of the runtime, which is vectorised. With a plain loop it took 1.55 s for the first. Both give the same games. Unpacking from `.zst` costs nothing on top, as it is done by the other thread. At this speed a month of 30 GB takes about seven minutes (reckoned, not measured). Filtering on several cores would gain more than further assembly.

## Tests

`build.ps1 lichess-downloader Debug` and `Release`: 8 of 8 each, in 8 and 4 seconds.

- **core.c**, **core.assembly** – the same checks with either: kernels at every length and alignment against a plain loop, filters, the sieve with pieces of many sizes, damaged files, puzzles, evaluations, move generation against known counts, openings, addresses, catalogue.
- **services.downloads** – against a server on this computer that breaks off, lies about lengths, damages data, changes the file, answers 429 and 503, and goes silent.
- **viewmodels** – queue, choices, months, token, settings, without a window.
- **app.screen**, **-150**, **-small** – the real window off screen with made-up answers, on 2560 × 1440, the same at 150 %, and 1366 × 768: nothing cut off, a name on every control, no letter used twice. Pictures go to `build\<preset>\pictures-*`.
- **cli.filter** – the command line.

Not part of `build.ps1`:

- `installer\test.ps1` – a trial installer with its own name and identity in a scratch folder: refusal while open, licences, shortcut, start without developer tools on the path, update, removal, settings kept. 19 of 19.
- `bash tests/fuzz/run.sh 30` – damaged games, lines, pages and typed text with Clang, every allocation against a page that cannot be touched, C and assembly compared. A million inputs without a find.

Checked against Lichess itself on 31 December 2026: the list of months, a player with a filter (13 of 40 games; each a standard rapid game ending in mate, by a separate script), the openings (3,865), and the headers of the file for 2013-01.

A whole month as well, January 2013 (17.8 MB), with the installed program: broken off after 7.9 MB and resumed, checksum right, 121,332 games read, which is the number Lichess gives. No bullet, standard, mate, 10 to 60 moves keeps 23,433; no bullet alone 88,346. `tools/verify_month.py`, which shares no code with the program, picks the same games in the same order. It wants a folder with the two results and the month unpacked as `all.pgn`.

## Known gaps

- The largest file downloaded from Lichess so far has 17.8 MB. A month of today, with 30 GB, has not been tried.
- Not yet seen on a real screen, nor with a screen reader or high contrast.
- Left out from the original: games without moves or without tags, phases of the game and last position in NDJSON, orientation in studies, more than one kind of game at a time (the filter does most of that), and the links to pages about themes and openings.
- The settings and token of the original are not taken over.
- What waits in the queue is not remembered after closing. The parts on the disk are.
- Evaluations and puzzles are unpacked and read with one thread each.
- The installer is not signed.
