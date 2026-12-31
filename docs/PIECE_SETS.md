# Piece sets

The app ships with five sets: Classic (drawn in code), Celtic, Chessnut, DejaVu and Noto. Choose one in
Settings › Appearance › Pieces, or with "Preferences: Pieces: …" in the command palette.

## Adding your own

Put each set in its own folder inside the pieces folder, then press **Reload** under the set list (or run
"Preferences: Reload Piece Sets"). **Add Your Own...** opens the folder:

| System | Folder |
|---|---|
| macOS | `~/Library/Application Support/Chess from Scratch/pieces` |
| Linux | `$XDG_DATA_HOME/chess-from-scratch/pieces` (usually `~/.local/share/chess-from-scratch/pieces`) |
| Windows | `%APPDATA%\Chess from Scratch\pieces` |

The folder's name is the set's id. A user set with the same id as a bundled one is ignored. A set with a problem
is marked with a red "!"; hover over it to see the problem. Choosing a broken set shows the problem and keeps
the current set, and the board never stops drawing: if a set fails while loading, its pieces fall back to Classic.

A set is one of three kinds.

### Images (the default)

Twelve files named `wK wQ wR wB wN wP bK bQ bR bB bN bP`, each `.svg`, `.png`, `.webp`, `.jpg` or `.bmp`. That's
all a set needs; a manifest is optional. If both an SVG and another format are present, the SVG is used.

SVGs are drawn at exactly the size of the square, so they stay sharp. Other images are scaled down smoothly, so
use at least 128 × 128 pixels. Images should be square, with a transparent background. The app accepts other
images but warns about them, keeps each image's proportions, and centers it on its square.

### Pieces for Tamerlane chess

[Tamerlane chess](VARIANTS.md#tamerlane-chess) has pieces that standard chess doesn't. Every set works with it: the king, rook,
knight and pawns are the set's own, the picket looks like the set's bishop, and the rest are drawn like the Classic ones. A set can
bring its own, any or all of them, with a `w` or `b` in front of these letters:

| Letter | Piece | Letter | Piece | Letter | Piece |
|---|---|---|---|---|---|
| `S` | Prince | `V` | Vizier | `E` | Elephant |
| `A` | Adventitious king | `Z` | Giraffe | `C` | Camel |
| `G` | General | `T` | Picket | `W` | War engine |

Image sets add files with these names (`wZ.svg`), sprite-sheet sets add them next to the sheet, and fonts list characters
(`glyph.wZ`, `fill.wZ`).

### Sprite sheet

One image holding all twelve pieces in a 6 × 2 grid:

```ini
type = sprite
file = sheet.png
columns = K Q R B N P   # the order of the columns (this is the default)
white = top             # which row holds the white pieces: top (default) or bottom
```

### Chess font

A TrueType or OpenType font whose characters are pieces:

```ini
type = font
file = MyChess.ttf
```

Each piece is drawn in two layers: a **fill**, drawn in the piece's colour, and then an optional **glyph**, the
outline, drawn on top in the outline colour. The fill stops the square showing through a hollow white piece. By default the
font's Unicode chess symbols are used:

- **White pieces:** the solid symbol ♚ as the fill, with the outline symbol ♔ on top.
- **Black pieces:** just the solid symbol ♚.

A font that maps the pieces to letters instead can list them, as one character or a `U+` code point:

```ini
glyph.wK = k        # outline for the white king
fill.wK = U+00E0    # its fill
glyph.bK = l
fill.bK =           # empty: no fill layer
```

The font must contain every character the set uses, or the app says which ones are missing. TrueType and OpenType files
work (`.ttf`, `.otf`). Older chess fonts do too, the "symbol" ones for Windows and those made for old Macs: give their pieces
as the letters you'd type for them.

## The manifest

`pieces.ini` is optional. Lines are `key = value`, and `#` starts a comment, at the start of a line or
between spaces (so `file = set#2.png` is just a name).

| Key | Meaning |
|---|---|
| `name` | The name shown in the picker (default: the folder name) |
| `author`, `license`, `source` | Shown in the picker's tooltip and in About; please fill them in for sets you share |
| `type` | `images` (default), `sprite` or `font` |
| `scale` | How much of the square a piece fills, 0.5 to 1.5 (default 1) |
| `file.wK` … `file.bP` | Image sets: a different file name for that piece. In image and sprite sets, `file.wZ` and so on for the Tamerlane ones |
| `file` | Sprite and font sets: the image or font file |
| `columns`, `white` | Sprite sets: see above |
| `glyph.wK` …, `fill.wK` … | Font sets: see above |

File names must be in the set's own folder. Unknown keys and bad values are reported with their line numbers.

## Licenses of the bundled sets

| Set | Author | License | Source |
|---|---|---|---|
| Celtic | Maurizio Monge | MIT | [maurimo/chess-art](https://github.com/maurimo/chess-art) |
| Chessnut | Alexis Luengas | Apache-2.0 | [LexLuengas/chessnut-pieces](https://github.com/LexLuengas/chessnut-pieces) |
| DejaVu | DejaVu fonts team, Bitstream | Bitstream Vera license | [dejavu-fonts.github.io](https://dejavu-fonts.github.io) |
| Noto | The Noto Project Authors | SIL Open Font License 1.1 | [notofonts/symbols](https://github.com/notofonts/symbols) |

The license texts are in each set's folder. The two fonts are cut down to their chess symbols (U+2654–U+265F), as
both licenses allow.
