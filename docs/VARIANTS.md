# Variants

Besides standard chess the app plays **Chess960** and **Tamerlane chess**. Choose one under Game in the Play view, or with
"Game: New ... Game" in the command palette. All three can be played by two people on one computer, against the bots, or
[online](MULTIPLAYER.md), and are saved, reopened, copied and pasted the same way.

| | Standard | Chess960 | Tamerlane |
|---|---|---|---|
| Bots | six, with measured ratings | the same six | six levels, no ratings |
| Hints, tutor mode, evaluation bar, engine line, game review | yes | yes | no |
| Pre-moves | yes | yes | no |
| Files | PGN, FEN | PGN with `[Variant "Chess960"]`, FEN | PGN with `[Variant "Tamerlane"]` |

## Chess960

The pieces behind the pawns start in one of 960 orders: the bishops on squares of opposite colors, the king between the
rooks, and Black's pieces mirroring White's. Leave "Random start position" on for a different one every game, or turn it
off and give a number from 0 to 959. The numbers are the usual ones, so 518 is the standard start position.

Everything else is standard chess, castling included: wherever they started, king and rook end up where they would in
standard chess (king on c1 and rook on d1, or king on g1 and rook on f1). All squares between where each of them stands and
where it goes must be empty except for the two themselves, and the king may not start on, cross or land on an attacked
square. **To castle, move the king onto its own rook**, or straight to c1 or g1 if that's at least two squares away.

Castling rights are read from FEN as either `KQkq` or the rooks' files (`HAha`, Shredder-FEN).

## Tamerlane chess

Timur's great chess (*shatranj al-kabir*), from Persia in the late 1300s, is what "Timurid chess" and "Tamerlane chess" refer
to. "Great chess" is also used for several other old games on bigger boards, which are not this one.

### The board

11 files (a to k) and 10 ranks, plus two **citadels**: single squares sticking out to the right of k2 (White's, written `l2`)
and to the left of a9 (Black's, `z9`). There are three starting arrangements, called masculine, feminine and third.

### The pieces

| Piece | Letter | Moves |
|---|---|---|
| King (shah) | K | One square in any direction |
| Prince | S | Like the king. Only from promotion |
| Adventitious king | A | Like the king. Only from promotion |
| General (ferz) | G | One square diagonally |
| Vizier (wazir) | V | One square straight |
| Giraffe (zurafa) | Z | One square diagonally, then three or more straight on, away from where it started. Everything on the way must be empty |
| Picket (tali'a) | T | Diagonally, at least two squares. Everything on the way must be empty |
| Knight | N | As in standard chess |
| Rook | R | As in standard chess |
| Elephant (pil) | E | Jumps exactly two squares diagonally |
| Camel | C | Jumps three squares straight and one to the side |
| War engine (dabbaba) | W | Jumps exactly two squares straight |

Rest the mouse on a piece to see what it is and how it moves. "How the pieces move" in the Play view lists all of them.

### Pawns

There are eleven different pawns a side, one for each kind of piece, shown by the emblem on it. All move one square forward
(never two, so there's no en passant) and take one square diagonally forward. On the last rank a pawn becomes the piece on
its emblem, without a choice. Two are special:

- The **pawn of kings** becomes a **prince**, a second royal piece.
- The **pawn of pawns** (dots for an emblem) makes the trip three times:
  1. On the last rank it stays where it is. It can't move or be taken there. On a later turn it can be put down on any square
     where it attacks two enemy pieces at once, or one that can't get away. Whatever stood on that square, of either side, is
     removed, unless it's royal.
  2. The second time it reaches the last rank it goes back to where its side's pawn of kings started. It can't take that last
     step while something stands there.
  3. The third time it becomes an **adventitious king**, a third royal piece.

### Winning, losing and drawing

- A side with one royal piece left must keep it out of check, and loses if it's **mated**. With two or three it may leave
  them attacked, and they can be taken like other pieces, down to the last one.
- **Stalemate loses** for the side that can't move.
- **The king can change places** with one of its own pieces, once a game, when it's the only royal piece and is in check or
  its side has no other move. Move the king onto that piece.
- **The citadels.** When a side's highest royal piece (king, then prince, then adventitious king) enters the *enemy* citadel,
  the game is a draw. Instead of entering, a king next to it can send its prince or adventitious king in and take that
  piece's place, once a game, and play on. A side's *own* citadel is only for its adventitious king, who keeps the enemy out
  from there. Pieces in a citadel can't be taken.

### Where the sources leave a choice

The old manuscripts are incomplete, and modern descriptions of them disagree. This version follows the points most of them
share. The choices that matter most:

- The waiting pawn of pawns removes whatever stands where it's put down, and "can't get away" means that the attacked piece has
  no legal move.
- A pawn that the king's change of places puts on the last rank promotes there, as if it had walked.

Two things are this app's own, because a computer would otherwise play on forever: the game is drawn after 200 half-moves
(100 by each side) without a capture or a pawn move, and repeating a position is allowed.

### Files

Tamerlane games are saved as PGN with `[Variant "Tamerlane"]` and `[Arrangement "Masculine"]`. The moves are written like
standard ones, with the letters above, plus `P@f4` for putting the waiting pawn down and `K~c2` for the king changing places
with the piece on c2. Other chess programs don't know this game, and won't open these files.

### The bots

The six bots play it with an engine of their own (`src/tamerlane_search.cpp`): alpha-beta search with a hash table and a
simple evaluation. They have no ratings here: in short test matches levels 2 to 5 each did clearly better than the level
below, and that's all that was measured.

### Sources

- [Tamerlane chess](https://en.wikipedia.org/wiki/Tamerlane_chess), Wikipedia
- [Tamerlane chess](http://history.chess.free.fr/tamerlane.htm), Jean-Louis Cazaux
- [Tamerlane chess](https://www.chessvariants.com/historic.dir/tamerlane.html), The Chess Variant Pages
- [Tamerlane chess](http://filer.case.edu/org/cwrums/games/tamerlane.html), Case Western Reserve University Medieval Society
