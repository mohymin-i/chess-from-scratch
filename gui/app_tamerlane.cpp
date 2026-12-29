// Tamerlane chess in the app: its board, playing moves on it, and help with pieces nobody knows by heart. The rules are in
// tamerlane.h, and what needs no window in tamerlane_view.h.
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "app.h"
#include "contrast.h"
#include "type_scale.h"
#include "widgets.h"

namespace {

ImVec2 lerp(ImVec2 a, ImVec2 b, float t) { return ImVec2(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t); }

// The three moves that aren't simply going to a square: they swap two pieces, or put a pawn down on one.
bool landsOnOwnPiece(const tamerlane::Position& position, tamerlane::Move move) {
    const std::optional<tamerlane::Piece> there = position.at(move.to);
    return there && there->color == position.sideToMove();
}

} // namespace

// ---------- Playing ----------

void App::animateTamerlaneMove(tamerlane::Move move, int ply) { tamerlaneAnimation_ = {move, Clock::now(), ply}; }

void App::playTamerlaneMove(tamerlane::Move move, std::optional<int> thinkMs, bool animate) {
    if (!tamerlane_ || !tamerlane_->legalMoves().contains(move)) return;
    const auto now = Clock::now();
    const int elapsed =
        static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(now - turnStart_).count());
    const bool follow = live();
    if (!finishTurn(sideToMove(), tamerlane::toText(move), thinkMs, now)) return;
    tamerlane_->play(move, thinkMs ? thinkMs : std::optional<int>(elapsed));
    if (follow) viewPly_ = plies();
    tamerlaneAnimation_.reset();
    if (animate && animateMoves() && follow) animateTamerlaneMove(move, plies());
    afterGameChanged();
    playMoveSound(plies() - 1);
}

void App::proposeTamerlaneMove(tamerlane::Move move, bool animate) {
    // Clicking an own piece usually means picking that one up instead. Where it would be a move, which happens a few times
    // a game at most, make sure.
    if (!settings_.confirmMoves && !landsOnOwnPiece(tamerlane_->position(), move)) {
        playTamerlaneMove(move, std::nullopt, animate);
        return;
    }
    tamerlaneProposed_ = move;
    proposedAt_ = ImGui::GetTime();
    tamerlaneAnimation_.reset();
    if (animate && animateMoves()) {
        animateTamerlaneMove(move, viewPly_);
        proposedAt_ += motion::FAST; // once the piece has landed
    }
}

// ---------- The board ----------

void App::drawTamerlaneArea(ImVec2 pos, ImVec2 size) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    lastBoard_.reset();
    const float margin = px(10);
    const float stripH = std::round(px(50));
    const float availW = size.x - 2 * margin;
    const float availH = size.y - 2 * margin - 2 * stripH;
    TamerlaneGeometry g;
    g.square = std::floor(std::max(px(14), std::min(availW / TamerlaneGeometry::COLUMNS, availH / TamerlaneGeometry::ROWS)));
    g.x = std::round(pos.x + (size.x - g.width()) / 2);
    g.y = std::round(pos.y + (size.y - g.height()) / 2);
    g.flipped = flipped_;

    // The strips are as wide as the board without the citadels.
    const float left = g.x + g.square;
    const float width = g.width() - 2 * g.square;
    const Color top = flipped_ ? Color::White : Color::Black;
    drawPlayerStrip(draw, ImVec2(left, g.y - stripH), width, stripH, top);
    drawPlayerStrip(draw, ImVec2(left, g.y + g.height()), width, stripH, opposite(top));
    drawTamerlaneBoard(draw, g);
    handleTamerlaneInput(g);
    if (tamerlaneProposed_) {
        const tamerlane::Square to = tamerlaneProposed_->to;
        drawConfirmButtons(draw, confirmButtons(g.x, g.y, g.width(), g.square, g.squareX(to), g.squareY(to)),
                           tamerlane::toSan(tamerlane_->position(), *tamerlaneProposed_));
    }
    drawOnlineCard(ImVec2(left, g.y - stripH), width, stripH);
    // The card over the board wants a square one: the middle of this.
    BoardGeometry middle;
    middle.size = g.height();
    middle.x = g.x + (g.width() - middle.size) / 2;
    middle.y = g.y;
    drawGameOverCard(middle);
}

void App::drawTamerlaneBoard(ImDrawList* draw, const TamerlaneGeometry& g) {
    namespace tl = tamerlane;
    const Theme& t = theme();
    const tl::Position before = viewedTamerlane();
    const tl::Position shown = tamerlaneProposed_ ? before.after(*tamerlaneProposed_) : before;
    const float sq = g.square;
    const ImVec4 light = lightSquareColor();
    const ImVec4 dark = darkSquareColor();
    const auto corner = [&](tl::Square s) { return ImVec2(g.squareX(s), g.squareY(s)); };
    const auto center = [&](tl::Square s) { return ImVec2(g.squareX(s) + sq / 2, g.squareY(s) + sq / 2); };
    const auto isLight = [](tl::Square s) { return (tl::fileOf(s) + tl::rankOf(s)) % 2 != 0; };

    // The board, then the two squares sticking out of it.
    const ImVec2 b0(g.x + sq, g.y);
    const ImVec2 b1(b0.x + sq * tl::FILES, g.y + g.height());
    draw->AddRect(ImVec2(b0.x - 1, b0.y - 1), ImVec2(b1.x + 1, b1.y + 1), toU32(t.boardBorder), 0, 0, 1.0f);
    for (tl::Square s = 0; s < tl::NUM_SQUARES; ++s) {
        const ImVec2 p = corner(s);
        draw->AddRectFilled(p, ImVec2(p.x + sq, p.y + sq), toU32(isLight(s) ? light : dark));
    }
    for (const tl::Square s : {tl::WHITE_CITADEL, tl::BLACK_CITADEL}) {
        const ImVec2 p = corner(s);
        draw->AddRect(ImVec2(p.x - 1, p.y - 1), ImVec2(p.x + sq + 1, p.y + sq + 1), toU32(t.boardBorder), 0, 0, 1.0f);
        const float in = sq * 0.12f;
        const ImVec4 ink = isLight(s) ? dark : light;
        draw->AddRect(ImVec2(p.x + in, p.y + in), ImVec2(p.x + sq - in, p.y + sq - in), toU32(ink), 0, 0,
                      std::max(1.0f, sq * 0.04f));
    }

    const auto tint = [&](tl::Square s, const ImVec4& c) {
        const ImVec2 p = corner(s);
        draw->AddRectFilled(p, ImVec2(p.x + sq, p.y + sq), toU32(c));
    };
    if (settings_.highlightLastMove && viewPly_ > 0) {
        const tl::Move last = tamerlane_->moves()[static_cast<std::size_t>(viewPly_ - 1)];
        tint(last.from, t.lastMove);
        tint(last.to, t.lastMove);
    }
    if (tamerlaneInput_.selected() != tl::NO_SQUARE && live()) tint(tamerlaneInput_.selected(), t.selectedSquare);
    if (tamerlaneProposed_) {
        tint(tamerlaneProposed_->from, t.selectedSquare);
        tint(tamerlaneProposed_->to, t.selectedSquare);
    } else if (shown.inCheck(shown.sideToMove())) {
        drawCheck(draw, center(shown.loneRoyal(shown.sideToMove())), sq);
    } else {
        checkRipplePly_ = -1;
    }

    const ImVec2 mouse = ImGui::GetMousePos();
    if (tamerlaneInput_.dragging()) {
        if (const tl::Square over = g.squareAt(mouse.x, mouse.y); over != tl::NO_SQUARE) {
            const ImVec2 p = corner(over);
            draw->AddRect(p, ImVec2(p.x + sq, p.y + sq), toU32(withAlpha(t.text, 0.55f)), 0, 0, std::max(2.0f, sq * 0.05f));
        }
    }

    if (settings_.showCoordinates) {
        const auto ink = [&](tl::Square s) {
            const ImVec4& square = isLight(s) ? light : dark;
            const Rgba c = readableOn({square.x, square.y, square.z, 1});
            return toU32(ImVec4(c.r, c.g, c.b, 0.85f));
        };
        ImGui::PushFont(nullptr, std::max(sq / scale_ * 0.2f, std::min(type::MARK, sq / scale_ * 0.3f)));
        for (int file = 0; file < tl::FILES; ++file) {
            const tl::Square s = tl::makeSquare(file, g.flipped ? tl::RANKS - 1 : 0);
            const char text[2] = {static_cast<char>('a' + file), 0};
            const ImVec2 ts = ImGui::CalcTextSize(text);
            draw->AddText(ImVec2(corner(s).x + sq - ts.x - sq * 0.03f, corner(s).y + sq - ts.y), ink(s), text);
        }
        for (int rank = 0; rank < tl::RANKS; ++rank) {
            const tl::Square s = tl::makeSquare(g.flipped ? tl::FILES - 1 : 0, rank);
            const std::string text = std::to_string(rank + 1);
            draw->AddText(ImVec2(corner(s).x + sq * 0.04f, corner(s).y + sq * 0.02f), ink(s), text.c_str());
        }
        ImGui::PopFont();
    }

    // The move being animated: for one that swaps two pieces, both of them.
    float progress = 1;
    if (tamerlaneAnimation_) {
        progress = std::chrono::duration<float>(Clock::now() - tamerlaneAnimation_->start).count() / motion::FAST;
        if (progress >= 1 || tamerlaneAnimation_->ply != viewPly_) tamerlaneAnimation_.reset();
    }
    const auto drawAt = [&](ImDrawList* list, const tl::Piece& piece, ImVec2 at, float alpha = 1.0f) {
        pieces_.draw(pieceSet(), list, piece, at, sq, t, alpha);
    };
    const bool dragging = tamerlaneInput_.dragging() && live();
    for (tl::Square s = 0; s < tl::NUM_SQUARES; ++s) {
        const std::optional<tl::Piece> piece = shown.at(s);
        if (!piece) continue;
        if (tamerlaneAnimation_ && (s == tamerlaneAnimation_->move.to || s == tamerlaneAnimation_->move.from)) continue;
        // A pawn of pawns waiting for its chance is faded: it can't be taken there.
        const float alpha = dragging && s == tamerlaneInput_.selected() ? 0.3f : shown.isWaitingPawn(s) ? 0.6f : 1.0f;
        drawAt(draw, *piece, corner(s), alpha);
    }
    if (tamerlaneAnimation_) {
        const tl::Move m = tamerlaneAnimation_->move;
        const float e = motion::easeOut(progress);
        if (const auto back = shown.at(m.from)) drawAt(draw, *back, lerp(corner(m.to), corner(m.from), e));
        if (const auto moved = shown.at(m.to)) drawAt(draw, *moved, lerp(corner(m.from), corner(m.to), e));
    }

    // Where the selected piece can go: dots, rings around captures, and squares around own pieces it can change places with
    // or come down on.
    if (settings_.showLegalMoves && live() && !tamerlaneProposed_ && tamerlaneInput_.selected() != tl::NO_SQUARE) {
        for (const tl::Move m : tamerlane_->legalMoves()) {
            if (m.from != tamerlaneInput_.selected()) continue;
            const ImU32 mark = toU32(t.legalMark);
            const std::optional<tl::Piece> there = before.at(m.to);
            if (!there) {
                draw->AddCircleFilled(center(m.to), sq * 0.16f, mark, 24);
            } else if (there->color != before.sideToMove()) {
                draw->AddCircle(center(m.to), sq * 0.46f, mark, 40, sq * 0.08f);
            } else {
                const float in = sq * 0.07f;
                const ImVec2 p = corner(m.to);
                draw->AddRect(ImVec2(p.x + in, p.y + in), ImVec2(p.x + sq - in, p.y + sq - in), mark, sq * 0.12f, 0, sq * 0.07f);
            }
        }
    }

    for (const tl::Move a : tamerlaneArrows_) {
        drawArrow(draw, center(a.from), center(a.to), sq, toU32(t.ownArrow), ArrowStyle::Solid);
    }
    if (tamerlaneArrowStart_ != tl::NO_SQUARE && ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        if (const tl::Square over = g.squareAt(mouse.x, mouse.y); over != tl::NO_SQUARE) {
            drawArrow(draw, center(tamerlaneArrowStart_), center(over), sq, toU32(t.ownArrow, 2 / 3.0f), ArrowStyle::Solid);
        }
    }
    if (dragging && tamerlaneInput_.selected() != tl::NO_SQUARE) {
        if (const auto piece = shown.at(tamerlaneInput_.selected())) {
            drawAt(ImGui::GetForegroundDrawList(), *piece, ImVec2(mouse.x - sq / 2, mouse.y - sq / 2));
        }
    }
}

void App::handleTamerlaneInput(const TamerlaneGeometry& g) {
    namespace tl = tamerlane;
    lastTamerlane_ = g;
    ImGui::SetCursorScreenPos(ImVec2(g.x, g.y));
    ImGui::InvisibleButton("##tamerlane", ImVec2(g.width(), g.height()),
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const bool hovered = ImGui::IsItemHovered();
    const bool rested = ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip);
    const ImVec2 mouse = ImGui::GetMousePos();
    const tl::Square over = g.squareAt(mouse.x, mouse.y);
    const bool canMove = live() && humanToMove();

    if (tamerlaneProposed_) {
        // As on the standard board: the button or the destination again plays the move, anything else takes it back.
        using Hit = ConfirmButtons::Hit;
        const tl::Square to = tamerlaneProposed_->to;
        const Hit hit = hovered ? confirmButtons(g.x, g.y, g.width(), g.square, g.squareX(to), g.squareY(to)).hit(mouse.x, mouse.y)
                                : Hit::None;
        const bool again = hovered && hit == Hit::None && over == to;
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
        tamerlaneArrows_.clear();
        if (live()) {
            if (const auto m = tamerlaneInput_.press(tamerlane_->position(), tamerlane_->legalMoves(), over, canMove)) {
                proposeTamerlaneMove(*m, true);
            }
        }
    }
    if (tamerlaneInput_.dragging() && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        if (const auto m = tamerlaneInput_.release(tamerlane_->legalMoves(), over)) proposeTamerlaneMove(*m, false);
    }

    const tl::Position& position = viewedTamerlane();
    const std::optional<tl::Piece> piece = hovered && over != tl::NO_SQUARE ? position.at(over) : std::nullopt;
    if (tamerlaneInput_.dragging() || (piece && canMove && piece->color == position.sideToMove())) {
        ImGui::SetMouseCursor(tamerlaneInput_.dragging() ? ImGuiMouseCursor_ResizeAll : ImGuiMouseCursor_Hand);
    }
    // Rest the mouse on a piece to see what it is.
    if (rested && piece && !tamerlaneInput_.dragging()) tip(describePiece(position, over));
    else if (rested && !piece && over != tl::NO_SQUARE && tl::isCitadel(over)) {
        const Color owner = over == tl::citadelOf(Color::White) ? Color::White : Color::Black;
        tip(std::string(owner == Color::White ? "White" : "Black") +
            "'s citadel. The game is a draw when the other side's king gets here.");
    }

    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        tamerlaneArrowStart_ = over;
        tamerlaneInput_.reset();
    }
    if (tamerlaneArrowStart_ != tl::NO_SQUARE && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
        if (over != tl::NO_SQUARE) {
            const tl::Move a{static_cast<std::uint8_t>(tamerlaneArrowStart_), static_cast<std::uint8_t>(over)};
            const auto it = std::find(tamerlaneArrows_.begin(), tamerlaneArrows_.end(), a);
            if (it != tamerlaneArrows_.end()) tamerlaneArrows_.erase(it);
            else tamerlaneArrows_.push_back(a);
        }
        tamerlaneArrowStart_ = tl::NO_SQUARE;
    }
}

bool App::drawTamerlaneCaptures(ImDrawList* draw, ImVec2 at, float icon, float room, Color by, const Theme& icons) {
    // Followed through the moves rather than counted on the board, where a promoted pawn looks like one taken.
    std::vector<tamerlane::Piece> taken;
    for (int i = 0; i < viewPly_; ++i) {
        const tamerlane::Position& before = tamerlane_->positions()[static_cast<std::size_t>(i)];
        const auto piece = before.at(tamerlane_->moves()[static_cast<std::size_t>(i)].to);
        if (piece && piece->color != by && before.sideToMove() == by) taken.push_back(*piece);
    }
    std::stable_sort(taken.begin(), taken.end(), [](const tamerlane::Piece& a, const tamerlane::Piece& b) {
        return tamerlane::isPawn(a.kind) && !tamerlane::isPawn(b.kind); // pawns first, as on the standard board
    });
    // Closer together when there are many, so they stay clear of the clock.
    const float step = taken.empty() ? 0 : std::min(icon * 0.55f, std::max(px(2), (room - icon) / static_cast<float>(taken.size())));
    for (const tamerlane::Piece& piece : taken) {
        // Too small for a pawn's emblem: any pawn is a pawn here.
        if (tamerlane::isPawn(piece.kind)) pieces_.draw(pieceSet(), draw, Piece{PieceType::Pawn, piece.color}, at, icon, icons, 0.9f);
        else pieces_.draw(pieceSet(), draw, piece, at, icon, icons, 0.9f);
        at.x += step;
    }
    return !taken.empty();
}

void App::drawTamerlanePieceList() {
    const Theme& t = theme();
    const float icon = px(34);
    const float gap = px(10);
    using K = tamerlane::Kind;
    for (const K kind : {K::King, K::Prince, K::AdventitiousKing, K::General, K::Vizier, K::Giraffe, K::Picket, K::Knight, K::Rook,
                         K::Elephant, K::Camel, K::WarEngine, K::PawnOfRooks, K::PawnOfPawns, K::PawnOfPawnsSecond,
                         K::PawnOfPawnsThird}) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        // On a square of the board, where both colors are easy to see.
        ImDrawList* d = ImGui::GetWindowDrawList();
        d->AddRectFilled(p, ImVec2(p.x + icon, p.y + icon), toU32(lightSquareColor()), px(3));
        pieces_.draw(pieceSet(), d, tamerlane::Piece{kind, Color::White}, p, icon, t);
        std::string name = tamerlane::kindName(kind);
        if (kind == K::PawnOfRooks) name = "pawn of rooks, and other pawns";
        if (kind == K::PawnOfPawns) name = "pawn of pawns, first trip";
        if (kind == K::PawnOfPawnsSecond) name = "pawn of pawns, second trip";
        if (kind == K::PawnOfPawnsThird) name = "pawn of pawns, third trip";
        name[0] = static_cast<char>(name[0] - 'a' + 'A');
        ImGui::SetCursorScreenPos(ImVec2(p.x + icon + gap, p.y));
        ImGui::BeginGroup();
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(name.c_str());
        ImGui::PopTextWrapPos();
        caption(kind == K::PawnOfRooks ? "One square forward, taking diagonally. On the last rank each becomes the piece on its badge, "
                                         "and the pawn of kings a prince."
                                       : howItMoves(kind),
                t);
        ImGui::EndGroup();
        const float bottom = std::max(ImGui::GetItemRectMax().y, p.y + icon) + px(6);
        ImGui::SetCursorScreenPos(ImVec2(p.x, bottom));
        ImGui::Dummy(ImVec2(0, 0));
    }
}
