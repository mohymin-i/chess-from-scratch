# Bots

Six built-in computer opponents, from `src/bot.h`. All of them run the same engine: an alpha-beta search with
quiescence search, a transposition table and the usual pruning (see `src/search.h`), plus a hand-tuned evaluation
(`src/eval.h`). None of them is a "grab the biggest capture" greedy player. Even the weakest looks three moves ahead
and resolves every capture sequence, so it won't leave pieces hanging and will punish yours.

What makes the lower levels beatable is that they deliberately settle for a *good* move instead of the *best* one,
and they don't search as deep.

| Level | Name    | Style                                      | Thinking                                 | Elo        |
|-------|---------|--------------------------------------------|------------------------------------------|------------|
| 1     | Pebble  | Solid and practical; punishes loose pieces | 3 plies, picks within ~70 cp of best     | 1100       |
| 2     | Juniper | Sensible development, small inaccuracies   | 4 plies, within ~35 cp                   | 1550       |
| 3     | Corvid  | Tactical, values active pieces             | 6 plies, within ~25 cp                   | 2000       |
| 4     | Bastion | Positional: pawn structure and king safety | 9 plies, within ~10 cp                   | 2400       |
| 5     | Tempest | Aggressive: attacks the king, avoids draws | 300,000 positions a move, best move only | 2800       |
| 6     | Zenith  | Full strength                              | 3 s a move on several threads, best move only | ~3250 (provisional) |

Each level is about 400 Elo stronger than the one below it, so it wins roughly nine games in ten against it. Levels
1-5 think a fixed amount (a depth, or a number of positions) on one thread, so they play the same, and keep their
rating, on any computer; Tempest takes about 0.1 s a move on a 2020 laptop. Zenith thinks for a fixed time on half of
what the computer can run at once (up to 8 threads), so its strength depends on the computer: faster cores and more of
them both make it stronger.

> **Re-measured 2026-12-06,** after the evaluation rewrite and the static-exchange pruning: Pebble 1100, Juniper
> 1534, Corvid 1954, Bastion 2378, Tempest 2770 (Zenith not re-run; 95% intervals about ±70 to ±120). Every level
> got stronger by about the same amount, so with Pebble pinned the numbers barely moved, except Bastion: its
> boosted king safety and pawn structure weights cost it more after the rewrite, and at 8 plies it measured 2287
> (2186 to 2401). It now searches 9 plies. The earlier measurement is below.

## How the ratings were measured

The ratings come from games between computer players, not against people. They show how the levels compare with
each other; how they compare with a human rating is an estimate (see below).

- **The games.** `chess_ratings` (`tests/bot_ratings.cpp`) plays each pairing from 44 common openings, every one
  with both colors. A game is adjudicated once the side to move has reported at least ten pawns' advantage for the
  same side for 8 plies in a row, and drawn after 400 plies.
- **Reference players.** Neighboring levels are too far apart to measure precisely from their games alone: when one
  side wins 99%, a game or two either way moves the estimate by hundreds of points. So the ladder is filled in with
  reference players: the same engine with no randomness, searching 1 to 8 plies or 150,000, 600,000 and 2,400,000
  positions a move. Neighboring references score about 70 to 85% against each other, which is where results are
  most informative, and every bot played the two or three references nearest to it.
- **The fit.** The ratings are the ones that make all the results most likely under the Elo model (Bradley-Terry,
  solved with minorization-maximization), with 95% intervals from refitting resampled games (`src/rating.h`).
- **The anchor.** Results only fix the differences between ratings, so one number has to be chosen. Pebble is pinned
  at 1100, the rating it was designed for. Everything else is measured relative to it.

Measured, rounded in the table above (95% intervals are about ±50 to ±110 points): Pebble 1100, Juniper 1541,
Corvid 1991, Bastion 2376, Tempest 2763, so the steps are 441, 450, 385 and 387 points. Zenith's number is
provisional: in 8 games against the earlier 1.2-second Tempest it scored 69%, which puts it near 3250, but its full
measurement (88 games against N2400k, about 80 minutes with the computer otherwise idle) is still to be run.

**Comparing with human ratings.** Rating lists made only of computer players spread out more than human ones:
programs exploit each other's consistent weaknesses in a way people don't, and a little search depth is worth more
against another program than against a person. So treat the gaps as "how much stronger" and the upper numbers as
generous. Ratings that match human play can only come from games against people; an app could collect those
results and adjust the numbers over time.

To reproduce or update the measurements after changing a bot (each game is appended to the file as it finishes,
so a run can be stopped and resumed):

```sh
# The reference ladder, each with the next two up:
./build-release/chess_ratings play ratings.csv --players D1,D2,D3,D4,D5,D6,D7,D8,N150k,N600k,N2400k
# Each bot against the references nearest to it:
./build-release/chess_ratings play ratings.csv --pairs Pebble:D1,Pebble:D2,Pebble:D3,Juniper:D3,Juniper:D4,Juniper:D5,Corvid:D5,Corvid:D6,Corvid:D7,Bastion:D8,Bastion:N150k,Bastion:N600k,Bastion:Tempest,Tempest:N150k,Tempest:N600k
./build-release/chess_ratings play ratings.csv --pairs Zenith:N2400k,Zenith:Tempest
./build-release/chess_ratings fit ratings.csv
```

Use a Release build. Zenith's games need the machine otherwise idle, since a busy or throttled computer makes a timed
bot weaker. They're played one at a time, because Zenith already uses half the computer by itself (`--threads` says how
many games to play at once). `--set NAME.FIELD=VALUE` tries a changed setting without rebuilding.

## Why the weakest bot still gives new players a game

- **It searches, it doesn't guess.** Three plies plus quiescence means it sees "if I take, you take back", forks,
  pins, back-rank mates and most two-move tactics.
- **It never blunders material on purpose.** Its randomness only chooses among moves within about 70 centipawns of
  the best, occasionally (7% of moves) up to 180. That's at most "a bit worse", never "hangs a piece", which costs
  300 or more.
- **It always plays a forced mate** when it finds one, and always takes a free piece.
- **Its imperfect moves look human.** Research on human-like engines found that a strong engine weakened with
  random noise doesn't play like a weaker person, and players complain about bots that "blunder out of nothing".
  So when Pebble, Juniper and Corvid pick a near-best move, they favor natural ones. Measured over 30 seeded
  Pebble openings, this halves king walks and edge-pawn pushes and adds more development and castling, with no
  change in strength (10/20 against the plain version).

`tests/engine_tests.cpp` (`bot_weakest_level_is_still_a_challenge`) checks this across ten random seeds: Pebble
always takes a free queen, always mates in one, finds a quiet knight fork, never grabs a pawn that loses its queen,
and saves its own attacked queen.

## Settings

Every bot is just a `BotSettings` struct, so a custom bot is a built-in one with a few fields changed:

```cpp
BotSettings mine = *findBot("Corvid");
mine.name = "Corvid (no randomness)";
mine.randomMargin = 0;
mine.search.weights.kingSafety = 150;
Bot bot(mine);
Move m = bot.chooseMove(game);
```

| Field | Meaning |
|---|---|
| `maxDepth`, `maxNodes`, `moveTimeMs` | Search limits. Whichever is hit first stops the search; `0` means no limit for nodes and time. |
| `randomMargin`, `temperature` | Candidate moves are those within `randomMargin` centipawns of the best. Each is picked with weight `exp(-(best - score) / temperature)`, so better moves are still more likely. `0` always plays the best move. |
| `mistakeChance`, `mistakeMargin` | With this probability the margin widens for one move, like a human lapse. |
| `candidateDepth` | Search depth used when choosing among candidates (defaults to `maxDepth`). It caps the whole search for those moves, so a time limit only matters if the bot reaches this depth in less time. |
| `humanLikeChoice` | When settling for a less-than-best move, prefer natural ones (recaptures, development, castling, checks) over aimless king walks, early edge-pawn pushes, early queen trips and moving a piece twice. On for levels 1-3. |
| `openingVarietyPlies`, `openingVarietyMargin` | Lets even full-strength bots vary their first few moves so games don't repeat. |
| `bookPlies` | How many plies (both sides' moves) the bot plays from the opening book, if it's given one. |
| `search.weights` | Percent scales for evaluation terms: `material`, `pieceSquare`, `mobility`, `kingSafety`, `pawnStructure`, `passedPawns`. This is where the personalities come from. |
| `search.contempt` | How many centipawns worse than equal a draw is for the bot. Positive values make it avoid repetitions. |
| `search.nullMovePruning`, `lateMoveReductions`, `futilityPruning` | Search features. They're on by default and only worth turning off for testing. |
| `hashMegabytes` | Transposition table size. |
| `threads` | Threads to search with (1 by default). `0` means half of what the computer can run at once, up to 8. With more than one, the same position can get different moves from one time to the next. |

`BotSettings::validated()` clamps every field into a working range, so a hand-edited bot can't break the engine.
A bot with no limits at all gets a 1-second time limit.

## Opening book

The bots play their first moves from a book: the moves people chose in real games, each as likely as it was common. So
their games open like real ones, and not always the same way. Pebble knows 4 plies, Juniper 6, Corvid 8, Bastion 10,
Tempest 12 and Zenith 16; after that, or as soon as you play something the book doesn't have, they think for themselves.

The book is `assets/openings.txt`, a text file with a move and its number of games on each line (`src/book.h` explains
it). Without the file the bots simply think from the first move. It comes from the games played on Lichess in December
2014, which Lichess has [put in the public domain](https://database.lichess.org). Of 1,350,176 games it uses 18,607:
those where both players were rated 2000 or higher and had at least 3 minutes, except 220 where they played on after a
threefold repetition, which ends a game here. `chess_book` made it, and makes one
from any other collection of games in PGN:

```sh
zstd -dc lichess_db_standard_rated_2014-12.pgn.zst | ./build-release/chess_book assets/openings.txt \
    --min-rating 2000 --min-seconds 180 --min-games 5 --min-share 3 --max-loss 150
```

It leaves out games against programs, variants and abandoned games, and rare moves: here, those in fewer than 5 games
or in less than 3% of the games that reached the position. With `--max-loss` it also asks this project's own engine
about every move and leaves out clear mistakes. Don't set that too low. The engine only takes a quick look, and it
underrates openings that give something up for later: at 60 centipawns it threw out the Open Sicilian and the King's
Indian, and at 100 the King's Gambit.

`Bot::setBook(&book)` gives a bot its book. `chess_ratings` doesn't, so the measured ratings are for the bots' own play.

## Playing with a clock

`bot.chooseMove(game, remainingMs, incrementMs)` keeps the bot within a sensible share of its clock
(`timeForMove`: about 1/30 of the remaining time plus most of the increment, never more than a quarter of what's
left). A bot never thinks longer than its own `moveTimeMs`.

The lower levels answer almost instantly. A GUI should add a short artificial delay so they feel natural.

## Using it from a GUI

- `Bot::setStopFlag(&flag)` lets another thread end a search early. The bot then plays the best move found so far.
  The first search iteration always finishes, so there is always a legal move to play.
- `Bot::lastSearch()` gives the score, depth, node count and expected line, for an evaluation bar or hint display.
- `takesDraw(score, moveNumber)` answers a draw offer from the score of the bot's last search: yes when it's about a pawn
  or more behind, yes from move 40 when the game is level, and never before move 10.
- `Bot::newGame()` clears what the bot learned from the previous game.
