// The board area of the editor: player strips with clocks, the board itself, the evaluation bar, the promotion
// picker and the game-over card.
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <span>

#include "app.h"
#include "contrast.h"
#include "type_scale.h"
#include "widgets.h"
#include "wording.h"
#include "movegen.h"
#include "pieces.h"
#include "san.h"

namespace {

// "4:59", or "0:12.3" in the last 20 seconds, or "1:02:03" for long clocks.
std::string formatClockTime(int ms) {
    char buf[32];
    if (ms < 20'000) {
        std::snprintf(buf, sizeof buf, "0:%02d.%d", ms / 1000, (ms % 1000) / 100);
    } else {
        const int s = (ms + 999) / 1000; // round up, so 4:59.4 shows as 5:00 and the clock never reads 0 early
        if (s >= 3600) std::snprintf(buf, sizeof buf, "%d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60);
        else std::snprintf(buf, sizeof buf, "%d:%02d", s / 60, s % 60);
    }
    return buf;
}

ImVec2 lerp(ImVec2 a, ImVec2 b, float t) { return ImVec2(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t); }

} // namespace

std::string App::fitText(const std::string& text, float maxWidth) {
    if (ImGui::CalcTextSize(text.c_str()).x <= maxWidth) return text;
    const float ellipsis = ImGui::CalcTextSize("...").x;
    // Binary search for the longest prefix that fits with the ellipsis.
    std::size_t lo = 0;
    std::size_t hi = text.size();
    while (lo < hi) {
        const std::size_t mid = (lo + hi + 1) / 2;
        if (ImGui::CalcTextSize(text.data(), text.data() + mid).x + ellipsis <= maxWidth) lo = mid;
        else hi = mid - 1;
    }
    // Don't split a UTF-8 character, and don't leave a dangling space before the ellipsis.
    while (lo > 0 && (static_cast<unsigned char>(text[lo]) & 0xC0) == 0x80) --lo;
    while (lo > 0 && text[lo - 1] == ' ') --lo;
    return text.substr(0, lo) + "...";
}

void App::drawBoardArea(ImVec2 pos, ImVec2 size) {
    if (setup_) {
        drawSetupArea(pos, size);
        return;
    }
    if (s_.tamerlane) {
        drawTamerlaneArea(pos, size);
        return;
    }
    lastTamerlane_.reset();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float margin = px(10);
    const float stripH = std::round(px(50));
    const float evalW = evalBarShown() ? std::round(px(26)) : 0;
    const float evalGap = evalBarShown() ? px(10) : 0;
    const float availW = size.x - 2 * margin - evalW - evalGap;
    const float availH = size.y - 2 * margin - 2 * stripH;
    float boardSize = std::floor(std::max(px(160), std::min(availW, availH)) / 8) * 8;

    BoardGeometry g;
    g.size = boardSize;
    g.x = std::round(pos.x + (size.x - boardSize + evalW + evalGap) / 2);
    g.y = std::round(pos.y + (size.y - boardSize) / 2);
    g.flipped = s_.flipped;

    const Color top = s_.flipped ? Color::White : Color::Black;
    drawPlayerStrip(draw, ImVec2(g.x, g.y - stripH), boardSize, stripH, top);
    drawPlayerStrip(draw, ImVec2(g.x, g.y + boardSize), boardSize, stripH, opposite(top));
    if (evalBarShown()) drawEvalBar(draw, ImVec2(g.x - evalGap - evalW, g.y), ImVec2(evalW, boardSize));

    drawBoard(draw, g);
    handleBoardInput(g);
    if (proposed_) {
        drawConfirmButtons(draw, confirmButtons(g, s_.game.board().landingSquare(*proposed_)),
                           toSan(s_.game.board(), *proposed_));
    }
    drawOnlineCard(ImVec2(g.x, g.y - stripH), boardSize, stripH);
    drawPromotionPicker(ImGui::GetForegroundDrawList(), g);
    drawTutorCard(g);
    drawGameOverCard(g);
}

void App::drawSquares(ImDrawList* draw, const BoardGeometry& g) {
    const Theme& t = theme();
    const float sq = g.squareSize();
    const ImVec4 light = lightSquareColor();
    const ImVec4 dark = darkSquareColor();

    // A thin frame, like a bordered box on GitHub.
    draw->AddRect(ImVec2(g.x - 1, g.y - 1), ImVec2(g.x + g.size + 1, g.y + g.size + 1), toU32(t.boardBorder),
                  0, 0, 1.0f);

    for (int s = 0; s < 64; ++s) {
        const auto square = static_cast<Square>(s);
        const ImVec2 p(g.squareX(square), g.squareY(square));
        const bool isLight = (fileOf(square) + rankOf(square)) % 2 == 1;
        draw->AddRectFilled(p, ImVec2(p.x + sq, p.y + sq), toU32(isLight ? light : dark));
    }
}

void App::drawCoordinates(ImDrawList* draw, const BoardGeometry& g) {
    const float sq = g.squareSize();
    const ImVec4 light = lightSquareColor();
    const ImVec4 dark = darkSquareColor();
    // Coordinates inside the edge squares, in black or white, whichever is easier to read on that square.
    if (!settings_.showCoordinates) return;
    const auto ink = [](const ImVec4& square) {
        const Rgba c = readableOn({square.x, square.y, square.z, 1});
        return toU32(ImVec4(c.r, c.g, c.b, 0.85f));
    };
    ImGui::PushFont(nullptr, std::max(sq / scale_ * 0.2f, std::min(type::MARK, sq / scale_ * 0.3f)));
    for (int i = 0; i < 8; ++i) {
        const int file = g.flipped ? 7 - i : i;
        const Square fileSq = makeSquare(file, g.flipped ? 7 : 0);
        const char fileChar[2] = {static_cast<char>('a' + file), 0};
        const bool fileLight = (fileOf(fileSq) + rankOf(fileSq)) % 2 == 1;
        const ImVec2 fs = ImGui::CalcTextSize(fileChar);
        draw->AddText(ImVec2(g.squareX(fileSq) + sq - fs.x - sq * 0.03f, g.y + g.size - fs.y),
                      ink(fileLight ? light : dark), fileChar);

        const int rank = g.flipped ? i : 7 - i;
        const Square rankSq = makeSquare(g.flipped ? 7 : 0, rank);
        const char rankChar[2] = {static_cast<char>('1' + rank), 0};
        const bool rankLight = (fileOf(rankSq) + rankOf(rankSq)) % 2 == 1;
        draw->AddText(ImVec2(g.x + sq * 0.04f, g.squareY(rankSq) + sq * 0.02f), ink(rankLight ? light : dark),
                      rankChar);
    }
    ImGui::PopFont();
}

void App::drawBoard(ImDrawList* draw, const BoardGeometry& g) {
    const Theme& t = theme();
    const Board& board = proposed_ ? proposedBoard_ : viewedBoard();
    const float sq = g.squareSize();
    drawSquares(draw, g); // highlights go on top
    const auto tint = [&](Square s, const ImVec4& c) {
        if (s == NO_SQUARE) return;
        const ImVec2 p(g.squareX(s), g.squareY(s));
        draw->AddRectFilled(p, ImVec2(p.x + sq, p.y + sq), toU32(c));
    };
    if (settings_.highlightLastMove && s_.viewPly > 0) {
        const Move last = s_.game.moves()[s_.viewPly - 1];
        tint(last.from(), t.lastMove);
        tint(s_.positions[s_.viewPly - 1].landingSquare(last), t.lastMove);
    }
    // Pre-moves are framed as well as tinted, so it's not the color alone that tells them from moves played.
    const auto tintPremove = [&](Square s, const ImVec4& c) {
        tint(s, c);
        const float width = std::max(2.0f, std::round(sq * 0.05f));
        const ImVec2 p(g.squareX(s) + width / 2, g.squareY(s) + width / 2);
        draw->AddRect(p, ImVec2(p.x + sq - width, p.y + sq - width), toU32(withAlpha(c, 0.9f)), 0, 0, width);
    };
    if (input_.selected() != NO_SQUARE && live()) {
        if (input_.premoving()) tintPremove(input_.selected(), t.premove);
        else tint(input_.selected(), t.selectedSquare);
    }
    if (proposed_) {
        tint(proposed_->from(), t.selectedSquare);
        tint(s_.game.board().landingSquare(*proposed_), t.selectedSquare);
    }
    if (premove_) {
        tintPremove(premove_->from, t.premove);
        tintPremove(premove_->to, withAlpha(t.premove, t.premove.w + 0.15f));
    }
    if (proposed_) {
        // A move waiting for a yes has answered any check, and hasn't given one yet.
    } else if (inCheck(board)) {
        // A soft glow under the king in check.
        const Square k = kingSquare(board, board.sideToMove());
        drawCheck(draw, ImVec2(g.squareX(k) + sq / 2, g.squareY(k) + sq / 2), sq);
    } else {
        checkRipplePly_ = -1;
    }

    // Hovered target square while dragging.
    const ImVec2 mouse = ImGui::GetMousePos();
    if (input_.dragging()) {
        const Square over = g.squareAt(mouse.x, mouse.y);
        if (over != NO_SQUARE) {
            const ImVec2 p(g.squareX(over), g.squareY(over));
            draw->AddRect(p, ImVec2(p.x + sq, p.y + sq), toU32(withAlpha(t.text, 0.55f)), 0, 0, std::max(2.0f, sq * 0.05f));
        }
    }

    drawCoordinates(draw, g);

    // The move being animated, if any.
    std::optional<Animation> anim = animation_;
    float progress = 1;
    if (anim) {
        progress = std::chrono::duration<float>(Clock::now() - anim->start).count() / motion::FAST;
        if (progress >= 1 || anim->ply != s_.viewPly) {
            animation_.reset();
            anim.reset();
        }
    }

    // Pieces.
    const bool dragging = input_.dragging() && live();
    for (int s = 0; s < 64; ++s) {
        const auto square = static_cast<Square>(s);
        const std::optional<Piece> piece = board.pieceAt(square);
        if (!piece) continue;
        if (anim && (square == anim->to || square == anim->rookTo)) continue;
        if (input_.promotionPending() && square == input_.promotionFrom()) continue;
        const float alpha = dragging && square == input_.selected() ? 0.3f : 1.0f;
        pieces_.draw(pieceSet(), draw, *piece, ImVec2(g.squareX(square), g.squareY(square)), sq, t, alpha);
    }
    if (anim) {
        const float e = motion::easeOut(progress);
        const auto slide = [&](Square from, Square to, Piece piece) {
            const ImVec2 a(g.squareX(from), g.squareY(from));
            const ImVec2 b(g.squareX(to), g.squareY(to));
            pieces_.draw(pieceSet(), draw, piece, lerp(a, b, e), sq, t);
        };
        if (anim->rookFrom != NO_SQUARE) slide(anim->rookFrom, anim->rookTo, {PieceType::Rook, anim->piece.color});
        slide(anim->from, anim->to, anim->piece);
    }

    // Legal destinations: dots on empty squares, rings around captures.
    if (settings_.showLegalMoves && live() && input_.selected() != NO_SQUARE && !input_.promotionPending()) {
        Bitboard targets =
            input_.premoving() ? input_.premoveTargetsOfSelected() : input_.targets(s_.game.legalMoves());
        while (targets) {
            const auto target = static_cast<Square>(std::countr_zero(targets));
            targets &= targets - 1;
            const ImVec2 c(g.squareX(target) + sq / 2, g.squareY(target) + sq / 2);
            const bool capture = board.pieceAt(target).has_value() ||
                                 (target == board.enPassantSquare() &&
                                  board.pieceAt(input_.selected())->type == PieceType::Pawn);
            // Pre-move targets in the pre-move color, red in most themes, as pre-moves are drawn on most sites.
            const ImVec4 mark = input_.premoving() ? withAlpha(t.premove, t.premove.w + 0.1f) : t.legalMark;
            if (capture) draw->AddCircle(c, sq * 0.46f, toU32(mark), 40, sq * 0.08f);
            else draw->AddCircleFilled(c, sq * 0.16f, toU32(mark), 24);
        }
    }

    // Arrows and circles, drawn with the right mouse button.
    for (const Arrow& a : arrows_) drawArrow(draw, g, a, toU32(t.ownArrow));
    if (arrowStart_ != NO_SQUARE && ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        const Square over = g.squareAt(mouse.x, mouse.y);
        if (over != NO_SQUARE) drawArrow(draw, g, {arrowStart_, over}, toU32(t.ownArrow, 2 / 3.0f));
    }
    // The engine's best move as a dashed arrow, when the evaluation is on (not on a finished game's final position, nor
    // next to the tutor's arrow, which is about the position before).
    const bool tutorOffer = s_.tutor.offering() && live();
    if (evalBarShown() && !proposed_ && !tutorOffer && !(live() && s_.game.status().isOver())) {
        if (const auto info = currentAnalysis(); info && !info->pv.empty()) {
            drawArrow(draw, g, {info->pv[0].from(), info->pv[0].to()}, toU32(t.engineArrow),
                      ArrowStyle::Dashed);
        }
    }

    // A hint: a ring around the piece to move, then an arrow from the ring to where it goes.
    if (const Hints::Step step = hintStep(); step != Hints::Step::None && live() && !proposed_) {
        const Move hint = hintsToMove().move(hintKey());
        const motion::Entrance in = motion::entrance(ImGui::GetTime() - hintShownAt_, motionOn());
        if (!in.done()) animatedThisFrame_ = true;
        // The ring is there already when the arrow comes, so only the new part fades in.
        const bool withMove = step == Hints::Step::Move;
        drawArrow(draw, g, {hint.from(), hint.from()}, toU32(t.hintArrow, withMove ? 1.0f : in.alpha));
        if (withMove) {
            drawArrow(draw, g, {hint.from(), hint.to()}, toU32(t.hintArrow, in.alpha), ArrowStyle::FromRing);
        }
    }

    // What the tutor would have played instead, drawn as a hint is: it's advice too.
    if (tutorOffer) {
        const motion::Entrance in = motion::entrance(ImGui::GetTime() - tutorShownAt_, motionOn());
        if (!in.done()) animatedThisFrame_ = true;
        const Move better = s_.tutor.mistake().best;
        const ImU32 color = toU32(t.hintArrow, in.alpha);
        drawArrow(draw, g, {better.from(), better.from()}, color);
        drawArrow(draw, g, {better.from(), better.to()}, color, ArrowStyle::FromRing);
    }

    // The dragged piece follows the mouse, above everything else on the board.
    if (dragging && input_.selected() != NO_SQUARE) {
        if (const std::optional<Piece> piece = board.pieceAt(input_.selected())) {
            pieces_.draw(pieceSet(), ImGui::GetForegroundDrawList(), *piece, ImVec2(mouse.x - sq / 2, mouse.y - sq / 2),
                         sq, t);
        }
    }
}

void App::drawCheck(ImDrawList* draw, ImVec2 c, float sq) {
    const Theme& t = theme();
    for (int i = 6; i >= 1; --i) {
        draw->AddCircleFilled(c, sq * 0.09f * static_cast<float>(i), toU32(t.check, 0.18f), 32);
    }
    // And once, as the check is given (when the piece lands), a ring that ripples out from it and fades.
    const double now = ImGui::GetTime();
    if (checkRipplePly_ != s_.viewPly && !animation_ && !tamerlaneAnimation_) {
        checkRipplePly_ = s_.viewPly;
        checkRippleAt_ = now;
    }
    const float p = static_cast<float>(now - checkRippleAt_) / motion::SLOW;
    if (motionOn() && p < 1) {
        draw->AddCircle(c, sq * (0.45f + 0.5f * motion::easeOut(p)), toU32(t.check, 0.7f * (1 - p)), 48,
                        std::max(1.5f, sq * 0.05f * (1 - p)));
        animatedThisFrame_ = true;
    }
}

void App::drawArrow(ImDrawList* draw, const BoardGeometry& g, const Arrow& a, ImU32 color, ArrowStyle style) {
    const float half = g.squareSize() / 2;
    drawArrow(draw, ImVec2(g.squareX(a.from) + half, g.squareY(a.from) + half),
              ImVec2(g.squareX(a.to) + half, g.squareY(a.to) + half), g.squareSize(), color, style);
}

void App::drawArrow(ImDrawList* draw, ImVec2 from, ImVec2 to, float sq, ImU32 color, ArrowStyle style) {
    const float ring = sq * 0.45f;
    const float ringWidth = sq * 0.07f;
    if (from.x == to.x && from.y == to.y) {
        draw->AddCircle(from, ring, color, 40, ringWidth);
        return;
    }
    const float dx = to.x - from.x;
    const float dy = to.y - from.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    const ImVec2 dir(dx / len, dy / len);
    const ImVec2 normal(-dir.y, dir.x);
    const float head = sq * 0.42f;
    const float width = sq * 0.17f;
    const float startAt = style == ArrowStyle::FromRing ? ring + ringWidth / 2 : sq * 0.25f;
    const ImVec2 start(from.x + dir.x * startAt, from.y + dir.y * startAt);
    const ImVec2 base(to.x - dir.x * head, to.y - dir.y * head);
    // The shaft in one piece or in dashes, and the head: convex shapes that meet without overlapping, so the
    // transparency is even. The dashes stretch to fit; even a move of one square has two.
    const float shaftLength = len - head - startAt;
    const bool dashed = style == ArrowStyle::Dashed;
    const int pieces = dashed ? std::max(2, static_cast<int>(std::lround(shaftLength / (sq * 0.3f)))) : 1;
    const float filled = dashed ? 0.6f : 1.0f; // of each piece; the rest is the gap after it
    for (int i = 0; i < pieces; ++i) {
        const ImVec2 p = lerp(start, base, static_cast<float>(i) / pieces);
        const ImVec2 q = lerp(start, base, (i + filled) / pieces);
        const ImVec2 corners[4] = {
            ImVec2(p.x + normal.x * width / 2, p.y + normal.y * width / 2),
            ImVec2(q.x + normal.x * width / 2, q.y + normal.y * width / 2),
            ImVec2(q.x - normal.x * width / 2, q.y - normal.y * width / 2),
            ImVec2(p.x - normal.x * width / 2, p.y - normal.y * width / 2),
        };
        draw->AddConvexPolyFilled(corners, 4, color);
    }
    draw->AddTriangleFilled(ImVec2(base.x + normal.x * head * 0.55f, base.y + normal.y * head * 0.55f), to,
                            ImVec2(base.x - normal.x * head * 0.55f, base.y - normal.y * head * 0.55f), color);
}

std::optional<ImVec2> App::squareCenter(const std::string& square) const {
    if (s_.tamerlane) {
        const tamerlane::Square at = tamerlane::squareFromString(square);
        if (!lastTamerlane_ || at == tamerlane::NO_SQUARE) return std::nullopt;
        const float half = lastTamerlane_->square / 2;
        return ImVec2(lastTamerlane_->squareX(at) + half, lastTamerlane_->squareY(at) + half);
    }
    const Square sq = squareFromString(square);
    if (!lastBoard_ || sq == NO_SQUARE) return std::nullopt;
    const float half = lastBoard_->squareSize() / 2;
    return ImVec2(lastBoard_->squareX(sq) + half, lastBoard_->squareY(sq) + half);
}

void App::handleBoardInput(const BoardGeometry& g) {
    lastBoard_ = g;
    ImGui::SetCursorScreenPos(ImVec2(g.x, g.y));
    ImGui::InvisibleButton("##board", ImVec2(g.size, g.size),
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 mouse = ImGui::GetMousePos();
    const Square over = g.squareAt(mouse.x, mouse.y);
    const MoveList& legal = s_.game.legalMoves();
    const bool canMove = live() && humanToMove() && !input_.promotionPending();
    std::optional<Color> premover;
    if (live()) premover = premoveSide();

    const auto finish = [&](MoveInput::Outcome outcome, bool animate) {
        if (outcome == MoveInput::Outcome::NeedsPromotion && settings_.autoQueen) {
            outcome = input_.choosePromotion(legal, PieceType::Queen);
        }
        if (outcome == MoveInput::Outcome::Move) {
            const Move m = input_.move();
            input_.reset();
            playOrPropose(m, animate);
        } else if (outcome == MoveInput::Outcome::NeedsPromotion) {
            promotionFrame_ = ImGui::GetFrameCount();
        } else if (outcome == MoveInput::Outcome::Premove) {
            premove_ = Premove{input_.premoveFrom(), input_.premoveTo()};
        }
    };

    if (input_.promotionPending()) return; // the picker takes the clicks

    if (proposed_) {
        // A move waits for a yes: its button, or the destination again. Anything else on the board takes it back, and a
        // click there then carries on as usual, so another piece can be picked up straight away. The second half of a
        // double click does nothing: its first half made the move, on the board or in the promotion picker, and a slip
        // of the mouse mustn't also answer for it.
        using Hit = ConfirmButtons::Hit;
        const Square landing = s_.game.board().landingSquare(*proposed_);
        const Hit hit = hovered ? confirmButtons(g, landing).hit(mouse.x, mouse.y) : Hit::None;
        const bool again = hovered && hit == Hit::None && (over == landing || over == proposed_->to());
        if (hit != Hit::None || again) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            cancelProposed();
            return;
        }
        if (!hovered || !ImGui::IsMouseClicked(ImGuiMouseButton_Left)) return;
        if (ImGui::GetMouseClickedCount(ImGuiMouseButton_Left) > 1) return;
        if (hit == Hit::Accept || again) {
            confirmProposed();
            return;
        }
        cancelProposed();
        if (hit == Hit::Cancel) return;
    }

    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        arrows_.clear();
        if (premover) {
            // A click while the bot thinks replaces any queued pre-move (or, off the player's pieces, cancels it).
            premove_.reset();
            finish(input_.pressPremove(viewedBoard(), *premover, over), true);
        } else if (over != NO_SQUARE && live()) {
            finish(input_.press(viewedBoard(), legal, over, canMove), true);
        }
    }
    if (input_.dragging() && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        // A drop is already where the player wants the piece, so it isn't animated.
        finish(input_.release(legal, over), false);
    }
    const std::optional<Piece> hoveredPiece = hovered && over != NO_SQUARE ? viewedBoard().pieceAt(over) : std::nullopt;
    if (input_.dragging() || (hoveredPiece && canMove && hoveredPiece->color == viewedBoard().sideToMove()) ||
        (hoveredPiece && premover && hoveredPiece->color == *premover)) {
        ImGui::SetMouseCursor(input_.dragging() ? ImGuiMouseCursor_ResizeAll : ImGuiMouseCursor_Hand);
    }

    // Right button: drag for an arrow, click for a circle. Doing it again removes it.
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        arrowStart_ = over;
        if (input_.selected() != NO_SQUARE) input_.reset();
        if (premove_) {
            premove_.reset(); // a right click cancels the pre-move rather than drawing
            arrowStart_ = NO_SQUARE;
        }
    }
    if (arrowStart_ != NO_SQUARE && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
        if (over != NO_SQUARE) {
            const Arrow a{arrowStart_, over};
            const auto it = std::find(arrows_.begin(), arrows_.end(), a);
            if (it != arrows_.end()) arrows_.erase(it);
            else arrows_.push_back(a);
        }
        arrowStart_ = NO_SQUARE;
    }
}

void App::drawConfirmButtons(ImDrawList* draw, const ConfirmButtons& b, const std::string& move) {
    const Theme& t = theme();
    const motion::Pop pop = motion::pop(ImGui::GetTime() - proposedAt_, motionOn());
    if (!pop.done()) animatedThisFrame_ = true;
    const ImVec2 mouse = ImGui::GetMousePos();
    const ConfirmButtons::Hit hit =
        ImGui::IsWindowHovered() ? b.hit(mouse.x, mouse.y) : ConfirmButtons::Hit::None;
    const float r = b.radius * pop.scale;
    const float thick = std::max(2.0f, r * 0.16f);
    const auto circle = [&](float x, const ImVec4& fill, const ImVec4& edge) {
        const ImVec2 c(x, b.y);
        draw->AddCircleFilled(ImVec2(c.x, c.y + px(1.5f)), r + px(1), IM_COL32(0, 0, 0, static_cast<int>(70 * pop.alpha)), 40);
        draw->AddCircleFilled(c, r, toU32(fill, pop.alpha), 40);
        draw->AddCircle(c, r, toU32(edge, pop.alpha), 40, px(1));
    };
    // Yes: the primary button's color and a tick.
    circle(b.acceptX, hit == ConfirmButtons::Hit::Accept ? t.buttonHover : t.button, t.border);
    const ImVec2 tick[] = {ImVec2(b.acceptX - r * 0.42f, b.y + r * 0.02f), ImVec2(b.acceptX - r * 0.12f, b.y + r * 0.34f),
                           ImVec2(b.acceptX + r * 0.44f, b.y - r * 0.32f)};
    draw->AddPolyline(tick, 3, toU32(t.buttonText, pop.alpha), 0, thick);
    // No: a plain button and a cross.
    ImVec4 plain = ImGui::GetStyle().Colors[ImGuiCol_PopupBg];
    if (hit == ConfirmButtons::Hit::Cancel) plain = t.secondaryButtonHover;
    plain.w = 1; // the board must not show through
    circle(b.cancelX, plain, t.border);
    const float k = r * 0.32f;
    const ImU32 cross = toU32(t.text, pop.alpha);
    draw->AddLine(ImVec2(b.cancelX - k, b.y - k), ImVec2(b.cancelX + k, b.y + k), cross, thick);
    draw->AddLine(ImVec2(b.cancelX - k, b.y + k), ImVec2(b.cancelX + k, b.y - k), cross, thick);
    if (hit == ConfirmButtons::Hit::Accept) {
        ImGui::SetTooltip("Play %s (Enter)", move.c_str());
    } else if (hit == ConfirmButtons::Hit::Cancel) {
        ImGui::SetTooltip("Take it back (Esc)");
    }
}

void App::drawPromotionPicker(ImDrawList* draw, const BoardGeometry& g) {
    if (!input_.promotionPending()) return;
    const Theme& t = theme();
    const float sq = g.squareSize();
    const Square to = input_.promotionTo();
    const Color mover = viewedBoard().sideToMove();
    // Dim the board, then show the four choices in a column running from the promotion square into the board.
    draw->AddRectFilled(ImVec2(g.x, g.y), ImVec2(g.x + g.size, g.y + g.size), IM_COL32(0, 0, 0, 110));
    const PieceType choices[] = {PieceType::Queen, PieceType::Knight, PieceType::Rook, PieceType::Bishop};
    const float x = g.squareX(to);
    const float y0 = g.squareY(to);
    const bool down = y0 < g.y + g.size / 2;
    // The click (or release) that opened the picker mustn't also choose a piece or close it, nor may one meant for a
    // menu, a dialog or the command palette on top of it.
    const bool covered = paletteOpen_ || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
    const bool acceptClicks = ImGui::GetFrameCount() > promotionFrame_ && !covered;
    std::optional<PieceType> picked;
    for (int i = 0; i < 4; ++i) {
        const float y = down ? y0 + i * sq : y0 - i * sq;
        const ImVec2 p0(x, y);
        const ImVec2 p1(x + sq, y + sq);
        const bool hover = ImGui::IsMouseHoveringRect(p0, p1, false);
        const ImVec2 c(x + sq / 2, y + sq / 2);
        draw->AddCircleFilled(c, sq * 0.48f, toU32(hover ? t.accent : ImGui::GetStyle().Colors[ImGuiCol_PopupBg]), 40);
        draw->AddCircle(c, sq * 0.48f, toU32(t.border), 40, 1.0f);
        pieces_.draw(pieceSet(), draw, {choices[i], mover}, ImVec2(x + sq * 0.08f, y + sq * 0.08f), sq * 0.84f, t);
        if (acceptClicks && hover && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) picked = choices[i];
    }
    if (picked) {
        if (input_.choosePromotion(s_.game.legalMoves(), *picked) == MoveInput::Outcome::Move) {
            const Move m = input_.move();
            input_.reset();
            playOrPropose(m, false);
        }
    } else if (acceptClicks && (ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
                                ImGui::IsMouseClicked(ImGuiMouseButton_Right) || ImGui::IsKeyPressed(ImGuiKey_Escape))) {
        input_.cancelPromotion();
    }
}

void App::drawPlayerStrip(ImDrawList* draw, ImVec2 pos, float width, float height, Color color) {
    const Theme& t = theme();
    const Side& side = s_.sides[static_cast<int>(color)];
    const Board& board = viewedBoard();
    // Small black pieces drawn straight on a dark background vanish: give them a light outline there.
    Theme icons = t;
    if (t.dark) icons.blackPieceLine = t.textMuted;
    const float avatar = std::round(height * 0.62f);
    const float cy = pos.y + height / 2;

    // Avatar: a rounded square like a GitHub identicon. Bots get a knight, people get their initial.
    const ImVec2 a0(pos.x, cy - avatar / 2);
    const ImVec2 a1(pos.x + avatar, cy + avatar / 2);
    const ImVec4 avatarBg = side.isBot() ? withAlpha(t.text, 0.10f) : withAlpha(t.accent, 0.25f);
    draw->AddRectFilled(a0, a1, toU32(avatarBg), t.rounding);
    if (!side.isBot()) {
        // The whole first character: a name can come from another player, in any script.
        const std::string name = playerName(color);
        std::size_t end = name.empty() ? 0 : 1;
        while (end < name.size() && (static_cast<unsigned char>(name[end]) & 0xC0) == 0x80) ++end;
        std::string initial = end ? name.substr(0, end) : "?";
        if (initial.size() == 1) initial[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(initial[0])));
        ImGui::PushFont(nullptr, avatar / scale_ * 0.5f);
        const ImVec2 ts = ImGui::CalcTextSize(initial.c_str());
        draw->AddText(ImVec2(pos.x + (avatar - ts.x) / 2, cy - ts.y / 2), toU32(t.accent), initial.c_str());
        ImGui::PopFont();
    } else {
        drawPiece(draw, {PieceType::Knight, color}, ImVec2(pos.x + avatar * 0.1f, cy - avatar * 0.4f), avatar * 0.8f,
                  icons);
    }

    // Name, a badge (a bot's rating, or how much help a player has had), and a thinking indicator.
    float x = pos.x + avatar + px(10);
    const std::string name = playerName(color);
    const float lineH = ImGui::GetTextLineHeight();
    const bool toMove = sideToMove() == color && !status().isOver() && live();
    draw->AddText(ImVec2(x, cy - lineH + px(1)), toU32(t.text), name.c_str());
    float nameEnd = x + ImGui::CalcTextSize(name.c_str()).x;
    const auto badge = [&](const std::string& text) {
        ImGui::PushFont(nullptr, type::SMALL);
        const ImVec2 bs = ImGui::CalcTextSize(text.c_str());
        const ImVec2 b0(nameEnd + px(8), cy - lineH + px(1) + (lineH - bs.y) / 2 - px(1));
        draw->AddRect(b0, ImVec2(b0.x + bs.x + px(12), b0.y + bs.y + px(2)), toU32(t.textMuted), px(20), ImDrawFlags_None, 1.0f);
        draw->AddText(ImVec2(b0.x + px(6), b0.y + px(1)), toU32(t.textMuted), text.c_str());
        nameEnd = b0.x + bs.x + px(12);
        ImGui::PopFont();
    };
    if (const int used = s_.hints[static_cast<int>(color)].used(); used > 0) {
        badge(helpText(used, 0));
    }
    if (const int tips = s_.tutor.tips(color); tips > 0) badge(helpText(0, tips));
    if (onlineMatch() && side.remote && !online_->session.peerPresent()) badge("away");
    if (side.isBot()) {
        // The ratings are for standard chess.
        const BotSettings& bot = builtInBots()[side.bot];
        badge(s_.tamerlane ? "Level " + std::to_string(bot.level) : std::to_string(bot.approxRating));
        if (toMove && botThinking()) {
            // Three dots pulsing in turn while the bot thinks.
            const float time = static_cast<float>(ImGui::GetTime());
            for (int i = 0; i < 3; ++i) {
                const float phase = 0.5f + 0.5f * std::sin(time * 6 - i * 0.9f);
                draw->AddCircleFilled(ImVec2(nameEnd + px(14) + i * px(9), cy - lineH / 2 + px(1)), px(2.6f),
                                      toU32(t.textMuted, 0.35f + 0.65f * phase), 12);
            }
        }
    }

    // Captured pieces (the opponent's) and the material lead, on the second line, or who this is until there are any.
    const float icon = std::round(lineH * 1.05f);
    const auto drawLabel = [&] {
        ImGui::PushFont(nullptr, type::SMALL);
        const std::string label = side.isBot()            ? builtInBots()[side.bot].tagline
                                  : color == Color::White ? "Playing white"
                                                          : "Playing black";
        const float right = s_.timeControl ? px(120) : toMove ? px(95) : 0; // the clock, or whose turn it is
        const float room = width - avatar - px(10) - right;
        const std::string shown = ImGui::CalcTextSize(label.c_str()).x <= room ? label : ""; // whole, or not at all
        draw->AddText(ImVec2(x, cy + px(1) + (icon - ImGui::GetTextLineHeight()) / 2), toU32(t.textMuted), shown.c_str());
        ImGui::PopFont();
    };
    if (s_.tamerlane) {
        const ImVec2 at(x - icon * 0.15f, cy + px(1));
        if (!drawTamerlaneCaptures(draw, at, icon, pos.x + width - x - px(130), color, icons)) drawLabel();
    } else {
        const Color them = opposite(color);
        const std::array<int, 5> captured =
            capturedPieces(std::span(s_.positions).first(static_cast<std::size_t>(s_.viewPly) + 1), them);
        float cx = x - icon * 0.15f;
        const float iy = cy + px(1);
        for (int type = 0; type < 5; ++type) {
            const auto pt = static_cast<PieceType>(type);
            const int missing = captured[static_cast<std::size_t>(type)];
            for (int i = 0; i < missing; ++i) {
                drawPiece(draw, {pt, them}, ImVec2(cx, iy), icon, icons, 0.9f);
                cx += icon * 0.55f;
            }
            if (missing) cx += icon * 0.3f;
        }
        const int lead = materialBalance(board) * (color == Color::White ? 1 : -1);
        if (lead > 0) {
            const std::string text = "+" + std::to_string(lead);
            ImGui::PushFont(nullptr, type::SMALL);
            draw->AddText(ImVec2(cx + icon * 0.4f, iy + (icon - ImGui::GetTextLineHeight()) / 2), toU32(t.textMuted),
                          text.c_str());
            ImGui::PopFont();
        } else if (cx == x - icon * 0.15f) {
            drawLabel();
        }
    }

    // The clock on the right: a monospace box, highlighted while it runs and red when time is short.
    if (s_.timeControl) {
        const int ms = clockRemaining(color);
        const std::string text = formatClockTime(ms);
        ImGui::PushFont(monoFont_, type::CLOCK);
        const ImVec2 ts = ImGui::CalcTextSize("00:00.0");
        const float boxW = ts.x + px(20);
        const float boxH = ts.y + px(10);
        const ImVec2 c0(pos.x + width - boxW, cy - boxH / 2);
        const ImVec2 c1(pos.x + width, cy + boxH / 2);
        const bool running = clockRunning() && sideToMove() == color;
        const bool low = ms < 20'000;
        ImVec4 bg = withAlpha(t.text, 0.06f);
        ImVec4 fg = t.textMuted;
        if (running) {
            bg = low ? withAlpha(t.danger, 0.85f) : withAlpha(t.accent, 0.9f);
            fg = t.buttonText;
        } else if (low && ms > 0) {
            fg = t.danger;
        } else if (ms == 0) {
            bg = withAlpha(t.danger, 0.2f);
            fg = t.danger;
        }
        draw->AddRectFilled(c0, c1, toU32(bg), t.rounding);
        if (!running) draw->AddRect(c0, c1, toU32(t.border), t.rounding);
        const float tw = ImGui::CalcTextSize(text.c_str()).x;
        draw->AddText(ImVec2(c1.x - tw - px(10), cy - ts.y / 2), toU32(fg), text.c_str());
        ImGui::PopFont();
    } else if (toMove) {
        // Without a clock, this says whose turn it is.
        const bool alone = !s_.sides[1 - static_cast<int>(color)].human(); // nobody else plays on this computer
        const std::string turn = side.human() && alone ? "Your turn" : "To move";
        const ImVec2 ts = ImGui::CalcTextSize(turn.c_str());
        draw->AddText(ImVec2(pos.x + width - ts.x, cy - ts.y / 2), toU32(t.text), turn.c_str());
        draw->AddCircleFilled(ImVec2(pos.x + width - ts.x - px(12), cy), px(4), toU32(t.success), 16);
    }
}

void App::drawEvalBar(ImDrawList* draw, ImVec2 pos, ImVec2 size) {
    const Theme& t = theme();
    const std::optional<AnalysisWorker::Info> info = currentAnalysis();
    static float shown = 50; // white's share, eased toward the target so the bar glides
    float target = 50;
    int score = 0;
    bool known = false;
    if (info) {
        score = info->whiteScore;
        known = true;
        if (search::isMateScore(score)) target = score > 0 ? 100.0f : 0.0f;
        else target = static_cast<float>(analysis::winChance(score));
    }
    if (s_.game.status().isOver() && live()) {
        const GameResult r = s_.game.status().result;
        target = r == GameResult::WhiteWins ? 100.0f : r == GameResult::BlackWins ? 0.0f : 50.0f;
    }
    shown = motionOn() ? shown + (target - shown) * std::min(1.0f, ImGui::GetIO().DeltaTime * 8) : target;
    const float whiteShare = std::clamp(shown, 2.0f, 98.0f) / 100;
    const float whiteH = size.y * whiteShare;
    const ImVec2 p1(pos.x + size.x, pos.y + size.y);
    const ImU32 blackCol = toU32(BLACK_SHARE);
    const ImU32 whiteCol = toU32(WHITE_SHARE);
    draw->AddRectFilled(pos, p1, blackCol, px(3));
    if (s_.flipped) draw->AddRectFilled(pos, ImVec2(p1.x, pos.y + whiteH), whiteCol, px(3), ImDrawFlags_RoundCornersTop);
    else draw->AddRectFilled(ImVec2(pos.x, p1.y - whiteH), p1, whiteCol, px(3), ImDrawFlags_RoundCornersBottom);
    draw->AddLine(ImVec2(pos.x, pos.y + size.y / 2), ImVec2(p1.x, pos.y + size.y / 2), toU32(t.accent, 0.6f), 1);
    draw->AddRect(pos, p1, toU32(t.border), px(3));

    if (known) {
        char buf[16];
        if (search::isMateScore(score)) std::snprintf(buf, sizeof buf, "M%d", std::abs(search::mateInMoves(score)));
        else std::snprintf(buf, sizeof buf, std::abs(score) < 995 ? "%.1f" : "%.0f", std::abs(score) / 100.0);
        ImGui::PushFont(monoFont_, type::MARK);
        const ImVec2 ts = ImGui::CalcTextSize(buf);
        const bool whiteAhead = score >= 0;
        // The number sits at the end of the leading side's color.
        const bool atBottom = whiteAhead != s_.flipped;
        const float y = atBottom ? p1.y - ts.y - px(4) : pos.y + px(4);
        draw->AddText(ImVec2(pos.x + (size.x - ts.x) / 2, y), whiteAhead ? blackCol : whiteCol, buf);
        ImGui::PopFont();
    }
    if (ImGui::IsMouseHoveringRect(pos, p1)) {
        if (known) {
            ImGui::SetTooltip("%s", verdictText(score).c_str());
        } else {
            ImGui::SetTooltip("Analyzing...");
        }
    }
}

namespace {
// ImGui can't scale a window, so this scales what one drew, about `center`, for a card that pops up. Only the drawing
// grows: the buttons answer where they'll settle, which is never more than a few pixels away.
void scaleDrawing(ImDrawList* drawn, ImVec2 center, float scale) {
    if (scale == 1) return;
    for (ImDrawVert& v : drawn->VtxBuffer) {
        v.pos = ImVec2(center.x + (v.pos.x - center.x) * scale, center.y + (v.pos.y - center.y) * scale);
    }
}
} // namespace

void App::drawTutorCard(const BoardGeometry& g) {
    if (!s_.tutor.offering() || !live()) return;
    const Theme& t = theme();
    const motion::Pop pop = motion::pop(ImGui::GetTime() - tutorShownAt_, motionOn());
    if (!pop.done()) animatedThisFrame_ = true;

    const MoveAnalysis& mistake = s_.tutor.mistake();
    const bool blunder = mistake.quality == MoveQuality::Blunder;
    const std::string headline = s_.san.back() + " was a " + toString(mistake.quality);
    const std::string advice = tutorAdvice(s_.positions[s_.positions.size() - 2], mistake);

    // Measured before it's drawn, so that it can keep off the squares it's about.
    const ImVec2 pad(px(16), px(12));
    const float w = std::clamp(g.size - px(16), px(280), px(380)); // it may stick out past a very small board
    const float gap = px(4);
    const float buttonH = px(34);
    ImGui::PushFont(nullptr, type::HEADING);
    const float headH = ImGui::GetTextLineHeight();
    ImGui::PopFont();
    const float adviceH = ImGui::CalcTextSize(advice.c_str(), nullptr, false, w - 2 * pad.x).y;
    const float h = std::ceil(2 * pad.y + headH + gap + adviceH + 2.5f * gap + buttonH);
    const ImVec2 at(std::round(g.x + (g.size - w) / 2), std::round(tutorCardY(g, h, px(8), mistake)));

    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, pop.alpha);
    ImGui::SetNextWindowPos(at);
    ImGui::SetNextWindowSize(ImVec2(w, h));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyle().Colors[ImGuiCol_PopupBg]);
    ImGui::PushStyleColor(ImGuiCol_Border, t.border);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, t.rounding + 4);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, pad);
    ImGui::Begin("##tutor", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, gap));
    ImGui::PushFont(nullptr, type::HEADING);
    ImGui::TextColored(blunder ? t.danger : t.warning, "%s", headline.c_str());
    ImGui::PopFont();
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(advice.c_str());
    ImGui::PopTextWrapPos();
    ImGui::SetCursorPosY(h - pad.y - buttonH);
    const float bw = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2;
    const bool back = primaryButton("Take back", ImVec2(bw, buttonH));
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) ImGui::SetTooltip("Have another go at this move (Enter)");
    ImGui::SameLine();
    const bool on = ImGui::Button("Play on", ImVec2(bw, buttonH));
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) ImGui::SetTooltip("Keep the move and carry on (Esc)");
    ImGui::PopStyleVar(); // ItemSpacing
    ImDrawList* drawn = ImGui::GetWindowDrawList();
    ImGui::End();
    ImGui::PopStyleVar(); // Alpha
    scaleDrawing(drawn, ImVec2(at.x + w / 2, at.y + h / 2), pop.scale);
    if (back) takeback();
    else if (on) playOn();
}

void App::drawGameOverCard(const BoardGeometry& g) {
    const GameStatus status = this->status();
    if (!status.isOver() || s_.gameOverDismissed || !live() || animation_ || tamerlaneAnimation_ ||
        s_.tutor.waiting() || aside_) {
        gameOverCardShown_ = false;
        return;
    }
    const Theme& t = theme();
    // It pops up over the board: fading in, growing a little past full size and settling.
    const double now = ImGui::GetTime();
    if (!gameOverCardShown_) gameOverShownAt_ = now;
    gameOverCardShown_ = true;
    const motion::Pop pop = motion::pop(now - gameOverShownAt_, motionOn());
    if (!pop.done()) animatedThisFrame_ = true;
    const ImVec2 center(g.x + g.size / 2, g.y + g.size / 2);
    const float w = std::min(px(300), g.size * 0.8f);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, pop.alpha);
    ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(w, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::GetStyle().Colors[ImGuiCol_PopupBg]);
    ImGui::PushStyleColor(ImGuiCol_Border, t.border);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, t.rounding + 4);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(20), px(18)));
    ImGui::Begin("##gameover", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);

    // Headline from the player's point of view when they played a bot, or somebody online.
    std::string headline;
    const bool vsBot = s_.sides[0].human() != s_.sides[1].human();
    const Color human = s_.sides[0].human() ? Color::White : Color::Black;
    if (status.result == GameResult::Draw) {
        headline = "Draw";
    } else if (vsBot) {
        const bool won = (status.result == GameResult::WhiteWins) == (human == Color::White);
        headline = won ? "You won!" : "You lost";
    } else {
        headline = status.result == GameResult::WhiteWins ? "White wins" : "Black wins";
    }
    ImGui::PushFont(nullptr, type::HEADING);
    ImGui::TextUnformatted(headline.c_str());
    ImGui::PopFont();
    ImGui::SameLine(ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - ImGui::GetFrameHeight() + px(4));
    // Close button.
    {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float s = ImGui::GetFrameHeight();
        if (ImGui::InvisibleButton("##dismiss", ImVec2(s, s))) s_.gameOverDismissed = true;
        ImDrawList* d = ImGui::GetWindowDrawList();
        const ImVec2 c(p.x + s / 2, p.y + s / 2);
        if (ImGui::IsItemHovered()) d->AddRectFilled(p, ImVec2(p.x + s, p.y + s), ImGui::GetColorU32(t.hover), px(4));
        const float k = s * 0.2f;
        d->AddLine(ImVec2(c.x - k, c.y - k), ImVec2(c.x + k, c.y + k), ImGui::GetColorU32(t.textMuted), px(1.5f));
        d->AddLine(ImVec2(c.x - k, c.y + k), ImVec2(c.x + k, c.y - k), ImGui::GetColorU32(t.textMuted), px(1.5f));
    }
    ImGui::TextColored(t.textMuted, "%s", statusText().c_str());
    if (const std::string help = assistanceText(); !help.empty()) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(t.textMuted, "%s", help.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::Spacing();
    ImGui::Spacing();
    const bool reviewable = !s_.tamerlane;
    const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2;
    const ImVec2 button(reviewable ? half : -1, px(36));
    const bool asked = onlineMatch() && online_->session.rematchAsked(true);
    ImGui::BeginDisabled(asked);
    if (primaryButton(asked ? "Waiting for an answer###rematch" : "Rematch###rematch", button)) rematch();
    ImGui::EndDisabled();
    if (reviewable) {
        ImGui::SameLine();
        if (ImGui::Button("Review", button)) {
            s_.gameOverDismissed = true;
            startReview();
        }
    }
    if (ImGui::Button("New game...", ImVec2(-1, px(34)))) {
        s_.gameOverDismissed = true;
        view_ = View::Play;
        settings_.showSideBar = true;
    }
    ImDrawList* drawn = ImGui::GetWindowDrawList();
    ImGui::End();
    ImGui::PopStyleVar(); // Alpha
    scaleDrawing(drawn, center, pop.scale);
}
