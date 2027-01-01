"""Writes the samples each target starts from."""
import pathlib, sys
to = pathlib.Path(sys.argv[1]); data = pathlib.Path('tests/data')
def put(target, all_):
    folder = to / f'samples-{target}'; folder.mkdir(parents=True, exist_ok=True)
    for i, b in enumerate(all_): (folder / f'{i:03}').write_bytes(b)
games = (data / 'games.pgn').read_bytes()
put('games', [bytes([f, 10, s]) + part for f, s in ((0, 0), (255, 0), (60, 3), (32, 64), (16, 2)) for part in [games] + [b'[Event ' + g for g in games.split(b'[Event ')[1:]]])
lines = [(1, l) for l in (data / 'puzzles.csv').read_bytes().splitlines()] + [(0, l) for l in (data / 'evals.jsonl').read_bytes().splitlines()]
put('lines', [bytes([kind + 2 * f, o]) + l for kind, l in lines for f in range(3) for o in (0, 255)])
name = b'lichess_db_standard_rated_2013-01.pgn.zst'
page = b'<table><tr><td>2013 - January</td><td>17.8 MB</td><td>121,332</td><td><a href="standard/' + name + b'">.zst</a></td></tr></table><strong>6,217,718</strong> chess puzzles'
typed = [b'thibault\1@other', b'https://lichess.org/@/Some-One?x=1\1', b'https://lichess.org/abcdefgh/white#3 ijklmnop1234\1', b'https://lichess.org/tournament/abcdefgh\1me', b'https://lichess.org/swiss/abcdefgh\1',
         b'https://lichess.org/study/abcdefgh/ijklmnop\1', b'https://lichess.org/broadcast/a/b/abcdefgh\1']
boards = [b'rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1\1e4 e5 Nf3 Nc6 Bb5 a6 O-O', b'r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1\1e1g1 O-O-O',
          b'8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1\1e4 fxe3', b'8/P7/8/8/8/8/8/K1k5 w - - 0 1\1a8=Q+']
put('texts', [b'\0\0' + page, b'\0\1' + page + b'\1' + page, b'\1\0https://x/standard/' + name + b'\n\1' + name + b' 121332\n', b'\1\0' + b'a' * 64 + b'  ' + name + b'\n\1' + name]
    + [bytes([2, k]) + t for k in range(12) for t in typed] + [bytes([3, 1]) + b for b in boards])
