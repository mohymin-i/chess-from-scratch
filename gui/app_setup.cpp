// Setting up a position (position_editor.h): the game on the board is set aside, and the board takes any piece anywhere
// until the position is played or the game comes back. The Play view has the rest: whose move it is, castling, and who
// to play against.
#include <cmath>

#include "app.h"
#include "type_scale.h"
#include "widgets.h"

void App::startSetup() {
    if (setup_) return;
    if (askToLeaveOnline([this] { startSetup(); })) return;
    // From the position on the board, which may be one being practiced.
    const Board start = s_.tamerlane ? Board() : viewedBoard();
    const bool flipped = s_.flipped;
    backToGame();
    setAside("Position");
    s_.names = {};
    s_.flipped = flipped;
    setup_.emplace(start);
    afterGameChanged();
    view_ = View::Play;
    settings_.showSideBar = true;
}

void App::playSetup() {
    const std::string problem = setup_->editor.problem();
    if (!problem.empty()) {
        notify(problem, theme().warning);
        return;
    }
    GameChoice choice;
    choice.from = AnyGame(Game(*setup_->editor.board()));
    newGame(newGameOpponent_, newGameColor_, chosenClock(), choice);
}

void App::changeSetup(const std::function<void(PositionEditor&)>& how) {
    const PositionEditor before = setup_->editor;
    how(setup_->editor);
    if (setup_->editor != before) setup_->undo.push_back(before);
}

void App::undoSetup() {
    if (setup_->undo.empty() || setup_->input.busy()) return;
    setup_->editor = setup_->undo.back();
    setup_->undo.pop_back();
}

void App::drawSetupArea(ImVec2 pos, ImVec2 size) {
    const Theme& t = theme();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    lastTamerlane_.reset();
    const float margin = px(10);
    const float trayH = std::round(px(58));
    BoardGeometry g;
    g.size = std::floor(std::max(px(160), std::min(size.x - 2 * margin, size.y - 2 * margin - 2 * trayH)) / 8) * 8;
    g.x = std::round(pos.x + (size.x - g.size) / 2);
    g.y = std::round(pos.y + (size.y - g.size) / 2);
    g.flipped = s_.flipped;
    lastBoard_ = g;
    const float sq = g.squareSize();
    const ImVec2 mouse = ImGui::GetMousePos();
    const Square over = g.squareAt(mouse.x, mouse.y);
    PositionEditor& editor = setup_->editor;
    SetupInput& input = setup_->input;

    const Color top = s_.flipped ? Color::White : Color::Black;
    drawSetupTray(ImVec2(g.x, g.y - trayH), g.size, trayH, top, false);
    drawSetupTray(ImVec2(g.x, g.y + g.size), g.size, trayH, opposite(top), true);

    ImGui::SetCursorScreenPos(ImVec2(g.x, g.y));
    ImGui::InvisibleButton("##setupBoard", ImVec2(g.size, g.size),
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const bool hovered = ImGui::IsItemHovered();
    for (const ImGuiMouseButton button : {ImGuiMouseButton_Left, ImGuiMouseButton_Right}) {
        if (!hovered || over == NO_SQUARE || input.busy() || !ImGui::IsMouseClicked(button)) continue;
        setup_->before = editor;
        setup_->button = button;
        input.pressBoard(editor, over, button == ImGuiMouseButton_Right);
    }
    if (input.busy()) {
        if (ImGui::IsMouseDown(setup_->button)) {
            input.hold(editor, over);
        } else {
            input.release(editor, over);
            if (editor != setup_->before) setup_->undo.push_back(setup_->before);
        }
    }

    drawSquares(draw, g);
    drawCoordinates(draw, g);
    for (int s = 0; s < NUM_SQUARES; ++s) {
        const auto square = static_cast<Square>(s);
        const std::optional<Piece> piece = editor.at(square);
        if (!piece) continue;
        const float alpha = input.carried() && input.carriedFrom() == square ? 0.3f : 1.0f;
        pieces_.draw(pieceSet(), draw, *piece, ImVec2(g.squareX(square), g.squareY(square)), sq, t, alpha);
    }
    const bool aiming = over != NO_SQUARE && (input.carried() || (hovered && input.tool()));
    if (aiming) {
        const ImVec2 p(g.squareX(over), g.squareY(over));
        draw->AddRect(p, ImVec2(p.x + sq, p.y + sq), toU32(withAlpha(t.text, 0.55f)), 0, 0, std::max(2.0f, sq * 0.05f));
    }
    if (input.carried()) {
        pieces_.draw(pieceSet(), ImGui::GetForegroundDrawList(), *input.carried(),
                     ImVec2(mouse.x - sq / 2, mouse.y - sq / 2), sq, t);
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    } else if (hovered && over != NO_SQUARE && input.tool()) {
        // What a click would put here.
        if (*input.tool() && !editor.at(over)) {
            pieces_.draw(pieceSet(), draw, **input.tool(), ImVec2(g.squareX(over), g.squareY(over)), sq, t, 0.45f);
        }
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    } else if (hovered && over != NO_SQUARE && editor.at(over)) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
}

void App::drawSetupTray(ImVec2 pos, float width, float height, Color color, bool eraser) {
    const Theme& t = theme();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const PieceType types[] = {PieceType::King,   PieceType::Queen,  PieceType::Rook,
                               PieceType::Bishop, PieceType::Knight, PieceType::Pawn};
    constexpr int CELLS = 7;
    const float gap = px(4);
    const float cell = std::floor(std::min(height - px(12), (width - (CELLS - 1) * gap) / CELLS));
    const float y = std::round(pos.y + (height - cell) / 2);
    SetupInput& input = setup_->input;
    for (int i = 0; i < CELLS; ++i) {
        const bool erases = i == CELLS - 1;
        if (erases && !eraser) break;
        const SetupInput::Tool tool = erases ? std::nullopt : std::optional(Piece{types[i], color});
        const ImVec2 p(erases ? pos.x + width - cell : pos.x + static_cast<float>(i) * (cell + gap), y);
        const ImVec2 q(p.x + cell, p.y + cell);
        ImGui::SetCursorScreenPos(p);
        ImGui::PushID(static_cast<int>(color) * CELLS + i);
        ImGui::InvisibleButton("##tool", ImVec2(cell, cell));
        ImGui::PopID();
        const bool hovered = ImGui::IsItemHovered();
        if (ImGui::IsItemActivated() && !input.busy()) {
            setup_->before = setup_->editor;
            setup_->button = ImGuiMouseButton_Left;
            input.pressTray(tool);
        }
        // On a light square's color, which every piece can be told from.
        const bool chosen = input.tool() && *input.tool() == tool;
        const float rounding = px(6);
        const ImVec4 button = hovered ? t.secondaryButtonHover : t.secondaryButton;
        draw->AddRectFilled(p, q, toU32(erases ? button : lightSquareColor()), rounding);
        draw->AddRect(p, q, toU32(chosen ? t.accent : hovered ? t.textMuted : t.border), rounding, 0,
                      chosen ? px(3) : px(1));
        if (erases) {
            const ImVec2 c(p.x + cell / 2, p.y + cell / 2);
            const float k = cell * 0.2f;
            draw->AddLine(ImVec2(c.x - k, c.y - k), ImVec2(c.x + k, c.y + k), toU32(t.text), px(2));
            draw->AddLine(ImVec2(c.x - k, c.y + k), ImVec2(c.x + k, c.y - k), toU32(t.text), px(2));
        } else {
            const float pad = std::round(cell * 0.06f);
            pieces_.draw(pieceSet(), draw, *tool, ImVec2(p.x + pad, p.y + pad), cell - 2 * pad, t);
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip) && !input.busy()) {
            tip(erases ? "Takes pieces away. So does the right mouse button."
                       : "Drag it onto the board, or click it and then the squares");
        }
    }
}

void App::drawSetupSection() {
    const Theme& t = theme();
    PositionEditor& editor = setup_->editor;
    if (!sectionHeader("Position")) return;
    const char* sides[] = {"White to move", "Black to move"};
    int side = static_cast<int>(editor.sideToMove());
    if (chipRow("##setupSide", sides, 2, side, setupSideGlide_)) {
        changeSetup([&](PositionEditor& e) { e.setSideToMove(static_cast<Color>(side)); });
    }
    caption("Castling that's still allowed:", t);
    const char* castlings[] = {"White O-O", "White O-O-O", "Black O-O", "Black O-O-O"};
    const float column = std::max(ImGui::GetContentRegionAvail().x / 2, ImGui::CalcTextSize("White O-O-O").x + px(34));
    const float left = ImGui::GetCursorPosX();
    for (int i = 0; i < PositionEditor::NUM_CASTLINGS; ++i) {
        if (i % 2 == 1) ImGui::SameLine(left + column);
        ImGui::BeginDisabled(!editor.canCastle(i));
        bool allowed = editor.castling(i);
        if (checkbox(castlings[i], allowed)) changeSetup([&](PositionEditor& e) { e.setCastling(i, allowed); });
        ImGui::EndDisabled();
        constexpr ImGuiHoveredFlags OVER = ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled;
        if (!editor.canCastle(i) && ImGui::IsItemHovered(OVER)) {
            tip("For when the king and that rook are where they start");
        }
    }
    const std::vector<Square> squares = editor.enPassantSquares();
    if (!squares.empty()) {
        caption("A pawn that just moved two squares can be taken en passant on:", t);
        std::vector<std::string> names = {"None"};
        int chosen = 0;
        for (const Square s : squares) {
            if (s == editor.enPassant()) chosen = static_cast<int>(names.size());
            names.push_back(squareToString(s));
        }
        std::vector<const char*> labels;
        for (const std::string& name : names) labels.push_back(name.c_str());
        if (chipRow("##setupEnPassant", labels.data(), static_cast<int>(labels.size()), chosen, setupEnPassantGlide_)) {
            changeSetup([&](PositionEditor& e) {
                e.setEnPassant(chosen == 0 ? NO_SQUARE : squares[static_cast<std::size_t>(chosen - 1)]);
            });
        }
    }
    // As text, to paste one or type it.
    if (!setup_->typing) std::snprintf(setup_->fen, sizeof setup_->fen, "%s", editor.fen().c_str());
    caption("As text (FEN):", t);
    ImGui::SetNextItemWidth(-1);
    bool valid = true;
    if (ImGui::InputText("##setupFen", setup_->fen, sizeof setup_->fen, ImGuiInputTextFlags_AutoSelectAll)) {
        changeSetup([&](PositionEditor& e) { e.setFen(setup_->fen); });
    }
    focusRing();
    setup_->typing = ImGui::IsItemActive();
    if (setup_->typing && setup_->fen != editor.fen()) {
        PositionEditor typed = editor;
        valid = typed.setFen(setup_->fen);
    }
    const std::string problem = valid ? editor.problem() : "That text isn't a position that can be played";
    if (!problem.empty()) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(t.warning, "%s", problem.c_str());
        ImGui::PopTextWrapPos();
    }
    if (ImGui::Button("Start position")) changeSetup([](PositionEditor& e) { e.set(Board()); });
    ImGui::SameLine();
    if (ImGui::Button("Clear")) changeSetup([](PositionEditor& e) { e.clear(); });
    ImGui::SameLine();
    ImGui::BeginDisabled(setup_->undo.empty());
    if (ImGui::Button("Undo")) undoSetup();
    ImGui::EndDisabled();
    ImGui::Spacing();
}
