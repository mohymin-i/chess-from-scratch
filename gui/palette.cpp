#include "palette.h"

namespace {

// The least difference (see colorDifference) at which a highlight is still easy to find, judged by eye: lower for a
// whole tinted square than for a mark that covers only a part of one.
constexpr float TINT_VISIBLE = 5;
constexpr float MARK_VISIBLE = 6;

} // namespace

const std::vector<Palette>& palettes() {
    static const std::vector<Palette> all = {
        {
            .theme = "GitHub Dark",
            .colorBlind = false,
            .panel = rgba(0x0d1117),
            .sideBar = rgba(0x0d1117),
            .textMuted = rgba(0x9198a1),
            .selection = rgba(0x1f6feb, 0.30f),
            .success = rgba(0x3fb950),
            .warning = rgba(0xd29922),
            .danger = rgba(0xf85149),
            .info = rgba(0x2f81f7),
            .lightSquare = rgba(0xcdd9e5),
            .darkSquare = rgba(0x768390),
            .lastMove = rgba(0x539bf5, 0.42f),
            .selectedSquare = rgba(0x539bf5, 0.62f),
            .legalMark = rgba(0x0d1117, 0.30f),
            .premove = rgba(0xf85149, 0.40f),
            .check = rgba(0xf85149),
            .ownArrow = rgba(0x3fb950, 0.75f),
            .engineArrow = rgba(0x2f81f7, 0.60f),
            .hintArrow = rgba(0xd29922, 0.85f),
        },
        {
            .theme = "GitHub Light",
            .colorBlind = false,
            .panel = rgba(0xffffff),
            .sideBar = rgba(0xf6f8fa),
            .textMuted = rgba(0x59636e),
            .selection = rgba(0x0969da, 0.16f),
            .success = rgba(0x1a7f37),
            .warning = rgba(0x9a6700),
            .danger = rgba(0xcf222e),
            .info = rgba(0x0969da),
            .lightSquare = rgba(0xeaeef2),
            .darkSquare = rgba(0x8c959f),
            .lastMove = rgba(0x54aeff, 0.45f),
            .selectedSquare = rgba(0x54aeff, 0.65f),
            .legalMark = rgba(0x1f2328, 0.25f),
            .premove = rgba(0xcf222e, 0.40f),
            .check = rgba(0xcf222e),
            .ownArrow = rgba(0x1a7f37, 0.75f),
            .engineArrow = rgba(0x0969da, 0.60f),
            .hintArrow = rgba(0x9a6700, 0.85f),
        },
        {
            .theme = "VS Code Dark+",
            .colorBlind = false,
            .panel = rgba(0x1e1e1e),
            .sideBar = rgba(0x252526),
            .textMuted = rgba(0xa8a8a8),
            .selection = rgba(0x04395e),
            .success = rgba(0x89d185),
            .warning = rgba(0xcca700),
            .danger = rgba(0xf14c4c),
            .info = rgba(0x3794ff),
            .lightSquare = rgba(0xd4dce6),
            .darkSquare = rgba(0x5b7fa6),
            .lastMove = rgba(0xffd33d, 0.42f),
            .selectedSquare = rgba(0xffd33d, 0.62f),
            .legalMark = rgba(0x1e1e1e, 0.30f),
            .premove = rgba(0xf14c4c, 0.40f),
            .check = rgba(0xf14c4c),
            .ownArrow = rgba(0x89d185, 0.75f),
            .engineArrow = rgba(0x005fb8, 0.70f),
            .hintArrow = rgba(0xcca700, 0.85f),
        },
        {
            .theme = "VS Code Light+",
            .colorBlind = false,
            .panel = rgba(0xffffff),
            .sideBar = rgba(0xf3f3f3),
            .textMuted = rgba(0x595959),
            .selection = rgba(0x0060c0, 0.18f),
            .success = rgba(0x388a34),
            .warning = rgba(0xbf8803),
            .danger = rgba(0xe51400),
            .info = rgba(0x1a85ff),
            .lightSquare = rgba(0xe8edf2),
            .darkSquare = rgba(0x7d9cbf),
            .lastMove = rgba(0xffd33d, 0.45f),
            .selectedSquare = rgba(0xffd33d, 0.65f),
            .legalMark = rgba(0x3b3b3b, 0.25f),
            .premove = rgba(0xe51400, 0.40f),
            .check = rgba(0xf14c4c),
            .ownArrow = rgba(0x388a34, 0.75f),
            .engineArrow = rgba(0x005fb8, 0.60f),
            .hintArrow = rgba(0xbf8803, 0.85f),
        },
        // GitHub's themes for red-green color blindness: blue where others have green, orange where they have red, and
        // the rest told apart by how light it is. The hint is the lightest thing on the board and the player's own
        // arrows the darkest.
        {
            .theme = "GitHub Dark Colorblind",
            .colorBlind = true,
            .panel = rgba(0x0d1117),
            .sideBar = rgba(0x0d1117),
            .textMuted = rgba(0x9198a1),
            .selection = rgba(0x1f6feb, 0.30f),
            .success = rgba(0x79c0ff),
            .warning = rgba(0xf2cc60),
            .danger = rgba(0xdb6d28),
            .info = rgba(0x58a6ff),
            .lightSquare = rgba(0xcdd9e5),
            .darkSquare = rgba(0x768390),
            .lastMove = rgba(0x1f6feb, 0.48f),
            .selectedSquare = rgba(0x1f6feb, 0.66f),
            .legalMark = rgba(0x0d1117, 0.35f),
            .premove = rgba(0xbc4c00, 0.50f),
            .check = rgba(0xbc4c00),
            .ownArrow = rgba(0x0d1117, 0.72f),
            .engineArrow = rgba(0x0550ae, 0.75f),
            .hintArrow = rgba(0xffdf5d, 0.92f),
        },
        {
            .theme = "GitHub Light Colorblind",
            .colorBlind = true,
            .panel = rgba(0xffffff),
            .sideBar = rgba(0xf6f8fa),
            .textMuted = rgba(0x59636e),
            .selection = rgba(0x0969da, 0.16f),
            .success = rgba(0x0550ae),
            .warning = rgba(0x9a6700),
            .danger = rgba(0x762c00),
            .info = rgba(0x0860ca),
            .lightSquare = rgba(0xeaeef2),
            .darkSquare = rgba(0x8c959f),
            .lastMove = rgba(0x218bff, 0.48f),
            .selectedSquare = rgba(0x218bff, 0.66f),
            .legalMark = rgba(0x1f2328, 0.40f),
            .premove = rgba(0xbc4c00, 0.50f),
            .check = rgba(0xbc4c00),
            .ownArrow = rgba(0x0d1117, 0.72f),
            .engineArrow = rgba(0x0550ae, 0.75f),
            .hintArrow = rgba(0xffd33d, 0.95f),
        },
    };
    return all;
}

const std::vector<SquareColors>& squareColors() {
    static const std::vector<SquareColors> all = {
        {"Theme", {}, {}},
        {"Green", rgba(0xeeeed2), rgba(0x769656)},
        {"Brown", rgba(0xf0d9b5), rgba(0xb58863)},
        {"Blue", rgba(0xdee3e6), rgba(0x8ca2ad)},
        {"Slate", rgba(0xc9d1d9), rgba(0x484f58)},
    };
    return all;
}

const Palette& findPalette(std::string_view theme) {
    for (const Palette& p : palettes())
        if (theme == p.theme) return p;
    return palettes().front();
}

SquareColors squaresOf(const Palette& palette, const std::string& boardStyle) {
    for (std::size_t i = 1; i < squareColors().size(); ++i)
        if (boardStyle == squareColors()[i].name) return squareColors()[i];
    return {squareColors().front().name, palette.lightSquare, palette.darkSquare};
}

std::vector<FaintHighlight> faintHighlights(const Palette& p, const SquareColors& squares, Vision vision) {
    // The check glow is see-through: a little under half covers the square around the king.
    const Rgba glow = {p.check.r, p.check.g, p.check.b, 0.45f};
    const struct {
        Highlight highlight;
        Rgba color;
        float visible;
    } drawn[] = {
        {Highlight::LastMove, p.lastMove, TINT_VISIBLE},
        {Highlight::SelectedSquare, p.selectedSquare, TINT_VISIBLE},
        {Highlight::LegalMoves, p.legalMark, MARK_VISIBLE},
        {Highlight::Premove, p.premove, TINT_VISIBLE},
        {Highlight::Check, glow, TINT_VISIBLE},
        {Highlight::OwnArrow, p.ownArrow, MARK_VISIBLE},
        {Highlight::EngineArrow, p.engineArrow, MARK_VISIBLE},
        {Highlight::Hint, p.hintArrow, MARK_VISIBLE},
    };
    std::vector<FaintHighlight> faint;
    for (const auto& d : drawn) {
        const auto hard = [&](const Rgba& square) {
            return colorDifference(simulate(blend(d.color, square), vision), simulate(square, vision)) < d.visible;
        };
        const FaintHighlight f = {d.highlight, hard(squares.light), hard(squares.dark)};
        if (f.onLight || f.onDark) faint.push_back(f);
    }
    return faint;
}

std::string contrastWarning(const AppSettings& settings) {
    return contrastWarning(findPalette(settings.theme), settings);
}

std::string contrastWarning(const Palette& palette, const AppSettings& settings) {
    const SquareColors squares = squaresOf(palette, settings.boardStyle);

    // Named as the settings name them. The order is how much each matters in a game.
    struct Named {
        Highlight highlight;
        const char* name;
        bool plural;
        bool shown;
    };
    const Named all[] = {
        {Highlight::Check, "check", false, true},
        {Highlight::SelectedSquare, "the selected square", false, true},
        {Highlight::LegalMoves, "legal move dots", true, settings.showLegalMoves},
        {Highlight::LastMove, "the last move", false, settings.highlightLastMove},
        {Highlight::Premove, "pre-moves", true, settings.premoves},
        {Highlight::Hint, "hints", true, true},
        {Highlight::EngineArrow, "the engine's arrow", false, settings.showEvalBar},
        {Highlight::OwnArrow, "the arrows you draw", true, true},
    };
    std::vector<FaintHighlight> faint;
    for (const Vision vision : ALL_VISIONS) {
        if (vision != Vision::Typical && !palette.colorBlind) continue;
        for (const FaintHighlight& f : faintHighlights(palette, squares, vision)) faint.push_back(f);
    }
    // Sorted by where they're hard to see: on the light squares, the dark ones or both.
    std::vector<Named> onLight, onDark, onBoth;
    for (const Named& n : all) {
        bool light = false;
        bool dark = false;
        for (const FaintHighlight& f : faint) {
            light = light || (f.highlight == n.highlight && f.onLight);
            dark = dark || (f.highlight == n.highlight && f.onDark);
        }
        if (n.shown && (light || dark)) (light && dark ? onBoth : light ? onLight : onDark).push_back(n);
    }

    std::string warning;
    const auto say = [&](const std::vector<Named>& names, const char* where) { // "X, Y and Z are hard to see on ..."
        if (names.empty()) return;
        std::string sentence;
        for (std::size_t i = 0; i < names.size(); ++i) {
            sentence += i == 0 ? "" : i + 1 == names.size() ? " and " : ", ";
            sentence += names[i].name;
        }
        sentence[0] = static_cast<char>(sentence[0] - 'a' + 'A');
        const bool plural = names.size() > 1 || names[0].plural;
        if (!warning.empty()) warning += " ";
        warning += sentence + (plural ? " are" : " is") + " hard to see on " + where + ".";
    };
    say(onBoth, "all squares");
    say(onLight, "the light squares");
    say(onDark, "the dark squares");
    return warning;
}
