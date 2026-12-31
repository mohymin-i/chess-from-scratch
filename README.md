# Chess from Scratch

[![CI](https://github.com/mohymin-i/chess-from-scratch/actions/workflows/ci.yml/badge.svg)](https://github.com/mohymin-i/chess-from-scratch/actions/workflows/ci.yml)

## Progress

The chess engine is in place, and the first version of the graphical app is playable.

- **Rules:** bitboard board representation, FEN import/export, legal move generation (verified with perft against
  published counts), make/unmake, Zobrist hashing, and every way a game can end (checkmate, stalemate, the 50-move
  rule, threefold repetition, insufficient material).
- **Engine:** alpha-beta search with quiescence, a transposition table, move ordering, and pruning and reductions
  (null move, late moves, futility, static exchange, internal iterative reduction), and a hand-tuned
  tapered evaluation: material and piece-square tables, mobility, threats and hanging pieces, king safety (attack
  units, safe checks, pawn shelter and storms), pawn structure (passed, connected, backward, isolated and doubled
  pawns, cached by pawn hash), outposts, rook files and endgame scaling.
- **In other chess programs:** the engine also comes as a program of its own that speaks UCI, for Cute Chess, En
  Croissant and the like (see below).
- **Bots:** six difficulty levels with different playing styles, from a beginner-friendly but still tricky level 1
  to full strength, about 400 Elo apart, with ratings measured in bot-vs-bot matches. Their first moves come from an
  opening book made from real games. See [docs/BOTS.md](docs/BOTS.md).
- **Saved games and review:** SAN and PGN (with per-move think times), and a post-game review with accuracy scores,
  move labels from "best" to "blunder", and your mistakes turned into practice positions.

- **Export for analysis:** games, positions and comparison tables in the formats other chess software reads (see
  below).

- **Variants:** Chess960, and Tamerlane chess, the 112-square great chess of Timur's court, both with bots to play against.
  See [docs/VARIANTS.md](docs/VARIANTS.md).

- **Playing online:** a game with a friend, app to app. See [docs/MULTIPLAYER.md](docs/MULTIPLAYER.md).

- **Desktop app:** a board in a VS Code style workbench, with GitHub and VS Code themes, light and dark (see
  below).

See [docs/ROADMAP.md](docs/ROADMAP.md) for the full plan.

## Running the app


The app needs a C++20 compiler, CMake, [SDL3](https://libsdl.org), and
[SDL3_image](https://github.com/libsdl-org/SDL_image) for the image piece sets. CMake downloads
[Dear ImGui](https://github.com/ocornut/imgui) itself, and with `-DCHESS_BUNDLE_SDL=ON` (CMake 3.24 or newer) SDL3 and
SDL3_image too.

**macOS**

```sh
brew install cmake sdl3 sdl3_image
cmake -S . -B build-gui -DCMAKE_BUILD_TYPE=Release
cmake --build build-gui --parallel
open "build-gui/Chess from Scratch.app"
```

**Windows**, with [Visual Studio](https://visualstudio.microsoft.com) and its "Desktop development with C++" workload,
which includes CMake. In the Developer PowerShell that comes with it:

```powershell
cmake -S . -B build-gui -DCHESS_BUNDLE_SDL=ON
cmake --build build-gui --config Release --parallel
.\build-gui\Release\chess-from-scratch.exe
```

**Linux** (Ubuntu, Mint or Debian; elsewhere, install the same libraries with your package manager)

```sh
sudo apt install cmake g++
scripts/install-sdl-build-deps.sh   # what SDL3 needs to build
cmake -S . -B build-gui -DCMAKE_BUILD_TYPE=Release -DCHESS_BUNDLE_SDL=ON
cmake --build build-gui --parallel
./build-gui/chess-from-scratch
```

Without SDL3 or `-DCHESS_BUNDLE_SDL=ON` the app is skipped and everything else still builds (turn it off outright with `-DCHESS_GUI=OFF`).
Without SDL3_image the app still builds, with only the Classic pieces and the font sets.

The window is laid out like a code editor: an activity bar on the left picks the side bar's view (saved games, a
new game, game review, settings), the board sits in the editor area with the moves beside it, and the bottom panel
shows the review's problems, the engine's line and the PGN. The status bar shows whose move it is and what's
running. Every action is in the command palette (`Ctrl/Cmd+Shift+P`).

- Click or drag to move; right-drag draws arrows. Arrow keys step through the game. While a bot thinks you can
  pre-move: the move's squares are framed in red (orange in the color-blind themes) and it's played the moment the
  bot has moved, if it's legal then (right-click or Escape cancels it; it can be turned off in Settings).
- To guard against slips of the mouse, turn on Confirm moves in Settings: a move then waits on the board until you
  click its tick (or press Enter), and Escape or a click elsewhere takes it back.
- Stuck? Press `H` for a hint: first which piece to move, then, if you ask again, where to. Each player gets three a
  game, and the game is marked as played with hints, in the app and in its PGN.
- To learn as you play, turn on Tutor mode in Settings: after a clear mistake against a bot (what a game review would
  call a mistake or a blunder), it shows what the move cost you and what was better, and offers to take it back. Enter
  takes it back, Escape plays on, and the bot and both clocks wait meanwhile. Games where the tutor spoke up are marked
  too.
- Play any of the six bots or a friend, with or without a clock, then review the game: accuracy, a graph of White's
  winning chances, mistakes in the Problems panel, and the engine's choice for each. Click the graph to go to a move, or
  drag along it to run through the game.
- Offer a draw: a bot takes it when it stands worse, or late in a level game. Two players on one computer agree on it
  together.
- Practice your mistakes: after a review, the positions where you went wrong come back one at a time, to find a better
  move. Any good move counts, not only the engine's favorite. Your game is set aside and comes back as it was.
- Play Chess960 or Tamerlane chess instead of standard chess: pick the game at the top of the Play view. In Chess960, castle by
  moving the king onto its rook. In Tamerlane chess, rest the mouse on a piece to see how it moves.
- Play a friend on another computer: one of you presses Invite a friend and sends the invitation, the other pastes it and
  joins. It works on the same network, over a VPN, or with a forwarded port; there's no server in between yet.
- The game in progress is saved after every move and comes back when the app reopens. Games save as PGN in the
  app's data folder and show in the Games view; PGN and FEN files can also be opened, dropped on the window, pasted or
  given on the command line. A game that another one replaces is kept in the Games view too (Settings can turn that
  off). Saving a game you opened keeps its event, date and ratings, and never writes over a file that has other games,
  comments or variations in it: you get a copy instead. If a game in a file can't be read, the others still open.
- Themes: GitHub Dark (the default), GitHub Light, VS Code Dark+ and VS Code Light+, plus GitHub Dark Colorblind and
  GitHub Light Colorblind, which don't rely on telling red from green. There's a choice of board colors, and Settings
  says so if a highlight is hard to see on the ones you pick. There's also an interface size setting. The evaluation
  bar is off by default so it never spoils a game.
- Five piece sets: Classic (drawn in code), Celtic and Chessnut (SVG), and the DejaVu and Noto chess fonts. You can
  add your own as images, a sprite sheet or a chess font; see [docs/PIECE_SETS.md](docs/PIECE_SETS.md), which also
  lists the bundled sets' authors and licenses.
- Sound effects for moves, captures, castling, checks and the end of a game, with a volume setting. They're
  synthesized when the app starts (`gui/sound_synth.cpp`), so there are no audio files to ship.

## The engine in other chess programs

`chess_uci` is the engine without the app. It speaks the
[Universal Chess Interface](https://backscattering.de/chess/uci/), so programs like
[Cute Chess](https://cutechess.com) and [En Croissant](https://encroissant.org) can play against it, analyze with it and
enter it in tournaments. It doesn't need SDL3:

```sh
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build-release --parallel --target chess_uci
```

Then add `build-release/chess_uci` (`build-release\Release\chess_uci.exe` with Visual Studio) as an engine in the other
program. It plays at full strength, without the bots' styles, and has these options:

| Option | Meaning |
|---|---|
| `Hash` | Memory for positions it has already looked at, in MB (128) |
| `Threads` | Threads to search with (1). More are stronger, up to the number of cores the computer has |
| `Clear Hash` | Forgets those positions |
| `UCI_Chess960` | Chess960 castling. The other program sets this by itself |

It shows one line of play at a time (no `MultiPV`) and doesn't think while the other side does.

## Export formats

Games can be exported for analysis in Lichess, ChessBase, En Croissant, Scid or any other chess program, and
compared side by side in a spreadsheet. Saving writes plain PGN; File > Export has the rest: the game with its review
written in, the positions you made mistakes in, and a table of all your saved games. The table has the accuracy and
mistake columns too, but they stay empty, since reviews aren't saved with the games.

| What | Format | Details |
|---|---|---|
| Games | PGN | Standard tags, `TimeControl` (`"300+3"`), `Termination` (`"normal"`, `"time forfeit"`), `Date`/`UTCDate`/`UTCTime`; `SetUp`/`FEN` for custom starts; `WhiteHints`/`BlackHints` when a player used hints and `WhiteTutorTips`/`BlackTutorTips` when the tutor spoke up; `WhiteTimeLeft`/`BlackTimeLeft` in the app's own saves of games with a clock, so they go on where they stopped; many games in one file |
| Time | PGN comments | `[%clk 0:04:58]` clock after each move and `[%emt 0:00:05]` time spent; both are read back on import, and Lichess-style files with only `[%clk]` get their move times worked out |
| Analysis | PGN | `[%eval 0.35]` / `[%eval #-3]` from white's side, `$6` `$2` `$4` for ?! ? ??, a comment like "Mistake. Nf3 was best." and the better line as a variation |
| Positions | FEN, EPD | FEN for any move; EPD sets with `bm`, `am`, `ce`, `dm`, `id`, `c0`, `hmvc`, `fmvn` (for example, just the positions before your mistakes) |
| Comparison | CSV | One row per game: players, result, how it ended, time control, length, accuracy, average centipawn loss, mistakes and seconds per move for each side |

## Running the tests

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

With Visual Studio, pick the configuration when building and testing: add `--config Release` to the second command and
`-C Release` to the third. The programs are then in `build\Release`.

To also catch memory errors and undefined behavior, build a second copy with sanitizers (GCC or Clang only):

```sh
cmake -S . -B build-asan -DCHESS_SANITIZE=ON
cmake --build build-asan
ctest --test-dir build-asan --output-on-failure
```

The search, the online games and the app's background work use several threads. A third copy, with
`-DCHESS_SANITIZE_THREADS=ON`, finds data races between them:

```sh
cmake -S . -B build-tsan -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCHESS_SANITIZE_THREADS=ON
cmake --build build-tsan --target chess_tests
for part in table_ threads_ worker_ uci_ online analysis; do ./build-tsan/chess_tests $part; done
```

If it stops with "unexpected memory mapping" on Linux, put `setarch -R` in front of the program.

To run a subset, pass part of a test name: `./build/chess_tests board_place`.

What `ctest` runs:

| Test | What it checks |
|---|---|
| `unit_tests` | Every module case by case, plus property tests (`tests/property_tests.cpp`): seeded random games where each position must satisfy rules like "legal moves equal the pseudo-legal moves that don't leave the king in check", "every move survives SAN, UCI and FEN round trips", "the evaluation is the same with colors flipped" and "a damaged PGN file reads or throws `PgnError`, nothing else" |
| `uci_program` | Starts `chess_uci` and holds a short conversation with it, as another chess program would |
| `perft_deep` (`slow`) | Move generation against published perft counts, deeper than the unit tests go |
| `property_fuzz` (`slow`) | The property tests with 20 times the random positions |
| `bot_matches` (`slow`) | Each bot level beats the one below it, and a whole bot game survives PGN and review |
| `benchmarks` (`perf`) | Runs `chess_bench --check`; in an optimized build it fails if any hot path is far below its performance floor |

Skip the slow ones with `ctest --test-dir build -LE "slow|perf"`.

## Benchmarks

`./build/chess_bench` prints the throughput of each hot path (perft, move generation, make/unmake, evaluation,
exchange evaluation, search, a bot move, SAN, PGN, FEN, game review) and a *bench signature*: the node count of a
fixed-depth search over twelve positions. Pass part of a name to run only some (`./build/chess_bench search`).
Build in Release for meaningful numbers (`cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release`).

A search with one thread is deterministic, so the signature only changes when what the search does changes. A pure
speed-up must leave it alone, which makes it a quick check that an optimization didn't change the engine's play.

Every pull request (and every push to `main`) runs the tests on macOS, Linux and Windows through GitHub Actions, on
macOS and Linux with sanitizers as well, plus Release builds on Linux and Windows where the benchmarks enforce their
floors, and a run of the threaded code under ThreadSanitizer. It also builds the app on all three and checks that it
starts (`scripts/check-app-starts.sh`).

## Bot ratings

`chess_ratings` plays the bots against each other and against reference players (the engine without randomness at
fixed depths and node counts) and fits Elo ratings with 95% intervals. Use a Release build: Zenith thinks for a fixed
time, so a slow build makes it weaker. It takes a few hours on a laptop, so it isn't part of `ctest`.
[docs/BOTS.md](docs/BOTS.md) has the results and the commands.

## Releases

1. Set the new version in `project(chess_from_scratch VERSION ...)` in `CMakeLists.txt`, and merge that.
2. Tag the merge commit with that version and push the tag: `git tag v0.1.0 && git push origin v0.1.0`.
3. The Release workflow (`.github/workflows/release.yml`) builds the three packages and creates a draft release with them
   attached, plus a SHA-256 file for each. Check it, edit the notes and publish it.

The same workflow builds the packages on any pull request that changes the build, without releasing them. To build
them yourself, run `scripts/package-macos.sh`, `scripts/package-windows.sh` (in Git Bash) or
`scripts/package-linux.sh` (on Ubuntu, run `scripts/install-sdl-build-deps.sh` first for SDL's build dependencies). The
packages end up in `build-release/packages`.

All of them build with `-DCHESS_BUNDLE_SDL=ON`, which downloads SDL3, SDL3_image and libwebp at fixed versions, checks them
against their SHA-256 and links them into the app, so it runs without them installed (it needs CMake 3.24 or newer).
The macOS script builds the app once for Apple silicon and once for Intel and joins the two with `lipo`, since
libwebp can't be built for both in one go.

## License

MIT; see [LICENSE](LICENSE). The bundled piece sets keep their own licenses, listed in
[docs/PIECE_SETS.md](docs/PIECE_SETS.md#licenses-of-the-bundled-sets).
