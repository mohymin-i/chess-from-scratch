#include "theme.h"

#include <cstdint>

namespace {

ImVec4 hex(std::uint32_t rgb, float alpha = 1.0f) {
    return ImVec4(((rgb >> 16) & 0xFF) / 255.0f, ((rgb >> 8) & 0xFF) / 255.0f, (rgb & 0xFF) / 255.0f, alpha);
}

// GitHub's dark mode (Primer "dark default").
Theme githubDark() {
    Theme t;
    t.name = "GitHub Dark";
    t.dark = true;
    t.titleBar = hex(0x010409);
    t.activityBar = hex(0x010409);
    t.activityIcon = hex(0x7d8590);
    t.activityIconActive = hex(0xe6edf3);
    t.sideBar = hex(0x0d1117);
    t.editor = hex(0x0d1117);
    t.tabBar = hex(0x010409);
    t.tabActive = hex(0x0d1117);
    t.tabInactive = hex(0x010409);
    t.panel = hex(0x0d1117);
    t.statusBar = hex(0x1f6feb);
    t.statusText = hex(0xffffff);
    t.statusItemHover = hex(0xffffff, 0.12f);
    t.border = hex(0x30363d);
    t.text = hex(0xe6edf3);
    t.textMuted = hex(0x7d8590);
    t.accent = hex(0x2f81f7);
    t.selection = hex(0x1f6feb, 0.30f);
    t.hover = hex(0x6e7681, 0.18f);
    t.input = hex(0x010409);
    t.button = hex(0x238636);
    t.buttonHover = hex(0x2ea043);
    t.buttonText = hex(0xffffff);
    t.secondaryButton = hex(0x21262d);
    t.secondaryButtonHover = hex(0x30363d);
    t.success = hex(0x3fb950);
    t.warning = hex(0xd29922);
    t.danger = hex(0xf85149);
    t.info = hex(0x2f81f7);
    t.rounding = 6;
    t.lightSquare = hex(0xcdd9e5);
    t.darkSquare = hex(0x768390);
    t.lastMove = hex(0x539bf5, 0.42f);
    t.selectedSquare = hex(0x539bf5, 0.62f);
    t.legalMark = hex(0x0d1117, 0.30f);
    t.check = hex(0xf85149);
    t.boardBorder = hex(0x30363d);
    t.whitePiece = hex(0xf6f8fa);
    t.whitePieceLine = hex(0x1f2328);
    t.blackPiece = hex(0x24292f);
    t.blackPieceLine = hex(0x0d1117);
    t.blackPieceDetail = hex(0xd0d7de);
    return t;
}

// GitHub's light mode (Primer "light default").
Theme githubLight() {
    Theme t = githubDark();
    t.name = "GitHub Light";
    t.dark = false;
    t.titleBar = hex(0xf6f8fa);
    t.activityBar = hex(0xf6f8fa);
    t.activityIcon = hex(0x656d76);
    t.activityIconActive = hex(0x1f2328);
    t.sideBar = hex(0xf6f8fa);
    t.editor = hex(0xffffff);
    t.tabBar = hex(0xf6f8fa);
    t.tabActive = hex(0xffffff);
    t.tabInactive = hex(0xf6f8fa);
    t.panel = hex(0xffffff);
    t.statusBar = hex(0x0969da);
    t.border = hex(0xd0d7de);
    t.text = hex(0x1f2328);
    t.textMuted = hex(0x656d76);
    t.accent = hex(0x0969da);
    t.selection = hex(0x0969da, 0.16f);
    t.hover = hex(0x818b98, 0.14f);
    t.input = hex(0xffffff);
    t.button = hex(0x1f883d);
    t.buttonHover = hex(0x1a7f37);
    t.secondaryButton = hex(0xf6f8fa);
    t.secondaryButtonHover = hex(0xeaeef2);
    t.success = hex(0x1a7f37);
    t.warning = hex(0x9a6700);
    t.danger = hex(0xcf222e);
    t.info = hex(0x0969da);
    t.lightSquare = hex(0xeaeef2);
    t.darkSquare = hex(0x8c959f);
    t.lastMove = hex(0x54aeff, 0.45f);
    t.selectedSquare = hex(0x54aeff, 0.65f);
    t.legalMark = hex(0x1f2328, 0.25f);
    t.check = hex(0xcf222e);
    t.boardBorder = hex(0xd0d7de);
    return t;
}

// VS Code's classic "Dark+" theme.
Theme vscodeDark() {
    Theme t = githubDark();
    t.name = "VS Code Dark+";
    t.titleBar = hex(0x3c3c3c);
    t.activityBar = hex(0x333333);
    t.activityIcon = hex(0x858585);
    t.activityIconActive = hex(0xffffff);
    t.sideBar = hex(0x252526);
    t.editor = hex(0x1e1e1e);
    t.tabBar = hex(0x252526);
    t.tabActive = hex(0x1e1e1e);
    t.tabInactive = hex(0x2d2d2d);
    t.panel = hex(0x1e1e1e);
    t.statusBar = hex(0x007acc);
    t.border = hex(0x3c3c3c);
    t.text = hex(0xcccccc);
    t.textMuted = hex(0x8b8b8b);
    t.accent = hex(0x007fd4);
    t.selection = hex(0x04395e);
    t.hover = hex(0x2a2d2e);
    t.input = hex(0x3c3c3c);
    t.button = hex(0x0e639c);
    t.buttonHover = hex(0x1177bb);
    t.secondaryButton = hex(0x3a3d41);
    t.secondaryButtonHover = hex(0x45494e);
    t.success = hex(0x89d185);
    t.warning = hex(0xcca700);
    t.danger = hex(0xf14c4c);
    t.info = hex(0x3794ff);
    t.rounding = 2;
    t.lightSquare = hex(0xd4dce6);
    t.darkSquare = hex(0x5b7fa6);
    t.lastMove = hex(0xdcdcaa, 0.42f);
    t.selectedSquare = hex(0xdcdcaa, 0.62f);
    t.legalMark = hex(0x1e1e1e, 0.30f);
    t.check = hex(0xf14c4c);
    t.boardBorder = hex(0x3c3c3c);
    return t;
}

// VS Code's classic "Light+" theme.
Theme vscodeLight() {
    Theme t = vscodeDark();
    t.name = "VS Code Light+";
    t.dark = false;
    t.titleBar = hex(0xdddddd);
    t.activityBar = hex(0x2c2c2c);
    t.activityIcon = hex(0x8b8b8b);
    t.activityIconActive = hex(0xffffff);
    t.sideBar = hex(0xf3f3f3);
    t.editor = hex(0xffffff);
    t.tabBar = hex(0xf3f3f3);
    t.tabActive = hex(0xffffff);
    t.tabInactive = hex(0xececec);
    t.panel = hex(0xffffff);
    t.statusBar = hex(0x007acc);
    t.border = hex(0xe5e5e5);
    t.text = hex(0x3b3b3b);
    t.textMuted = hex(0x717171);
    t.accent = hex(0x005fb8);
    t.selection = hex(0x0060c0, 0.18f);
    t.hover = hex(0xe8e8e8);
    t.input = hex(0xffffff);
    t.button = hex(0x007acc);
    t.buttonHover = hex(0x0062a3);
    t.secondaryButton = hex(0xe5e5e5);
    t.secondaryButtonHover = hex(0xcccccc);
    t.success = hex(0x388a34);
    t.warning = hex(0xbf8803);
    t.danger = hex(0xe51400);
    t.info = hex(0x1a85ff);
    t.lightSquare = hex(0xe8edf2);
    t.darkSquare = hex(0x7d9cbf);
    t.lastMove = hex(0xffd33d, 0.45f);
    t.selectedSquare = hex(0xffd33d, 0.65f);
    t.legalMark = hex(0x3b3b3b, 0.25f);
    t.boardBorder = hex(0xcccccc);
    return t;
}

} // namespace

const std::vector<Theme>& builtInThemes() {
    static const std::vector<Theme> themes = {githubDark(), githubLight(), vscodeDark(), vscodeLight()};
    return themes;
}

const std::vector<BoardStyle>& boardStyles() {
    static const std::vector<BoardStyle> styles = {
        {"Theme", ImVec4(), ImVec4()},
        {"Green", hex(0xeeeed2), hex(0x769656)},
        {"Brown", hex(0xf0d9b5), hex(0xb58863)},
        {"Blue", hex(0xdee3e6), hex(0x8ca2ad)},
        {"Slate", hex(0xc9d1d9), hex(0x484f58)},
    };
    return styles;
}

int findTheme(const std::string& name) {
    const auto& all = builtInThemes();
    for (int i = 0; i < static_cast<int>(all.size()); ++i)
        if (all[i].name == name) return i;
    return 0;
}

int findBoardStyle(const std::string& name) {
    const auto& all = boardStyles();
    for (int i = 0; i < static_cast<int>(all.size()); ++i)
        if (all[i].name == name) return i;
    return 0;
}

ImU32 toU32(const ImVec4& c, float alphaScale) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, c.w * alphaScale));
}

ImVec4 withAlpha(ImVec4 c, float alpha) {
    c.w = alpha;
    return c;
}

void applyTheme(const Theme& t) {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 0;
    s.ChildRounding = 0;
    s.FrameRounding = t.rounding;
    s.PopupRounding = t.rounding;
    s.GrabRounding = t.rounding;
    s.TabRounding = 0;
    s.ScrollbarRounding = 0;
    s.WindowBorderSize = 0;
    s.ChildBorderSize = 0;
    s.PopupBorderSize = 1;
    s.FrameBorderSize = 1;
    s.TabBorderSize = 0;
    s.WindowPadding = ImVec2(12, 10);
    s.FramePadding = ImVec2(10, 5);
    s.ItemSpacing = ImVec2(8, 6);
    s.ItemInnerSpacing = ImVec2(6, 4);
    s.ScrollbarSize = 10;
    s.GrabMinSize = 10;
    s.SelectableTextAlign = ImVec2(0, 0.5f);

    ImVec4* c = s.Colors;
    c[ImGuiCol_Text] = t.text;
    c[ImGuiCol_TextDisabled] = t.textMuted;
    c[ImGuiCol_WindowBg] = t.sideBar;
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = t.dark ? ImVec4(t.sideBar.x * 1.2f, t.sideBar.y * 1.2f, t.sideBar.z * 1.2f, 1) : t.editor;
    c[ImGuiCol_Border] = t.border;
    c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg] = t.input;
    c[ImGuiCol_FrameBgHovered] = t.input;
    c[ImGuiCol_FrameBgActive] = t.input;
    c[ImGuiCol_TitleBg] = t.titleBar;
    c[ImGuiCol_TitleBgActive] = t.titleBar;
    c[ImGuiCol_TitleBgCollapsed] = t.titleBar;
    c[ImGuiCol_MenuBarBg] = t.titleBar;
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = withAlpha(t.textMuted, 0.35f);
    c[ImGuiCol_ScrollbarGrabHovered] = withAlpha(t.textMuted, 0.55f);
    c[ImGuiCol_ScrollbarGrabActive] = withAlpha(t.textMuted, 0.75f);
    c[ImGuiCol_CheckMark] = t.buttonText;
    c[ImGuiCol_CheckboxSelectedBg] = t.accent;
    c[ImGuiCol_InputTextCursor] = t.text;
    c[ImGuiCol_TextLink] = t.accent;
    c[ImGuiCol_SliderGrab] = t.accent;
    c[ImGuiCol_SliderGrabActive] = t.accent;
    c[ImGuiCol_Button] = t.secondaryButton;
    c[ImGuiCol_ButtonHovered] = t.secondaryButtonHover;
    c[ImGuiCol_ButtonActive] = t.secondaryButtonHover;
    c[ImGuiCol_Header] = t.selection;
    c[ImGuiCol_HeaderHovered] = t.hover;
    c[ImGuiCol_HeaderActive] = t.selection;
    c[ImGuiCol_Separator] = t.border;
    c[ImGuiCol_SeparatorHovered] = t.accent;
    c[ImGuiCol_SeparatorActive] = t.accent;
    c[ImGuiCol_ResizeGrip] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ResizeGripHovered] = t.accent;
    c[ImGuiCol_ResizeGripActive] = t.accent;
    c[ImGuiCol_Tab] = t.tabInactive;
    c[ImGuiCol_TabHovered] = t.tabActive;
    c[ImGuiCol_TabSelected] = t.tabActive;
    c[ImGuiCol_TabSelectedOverline] = t.accent;
    c[ImGuiCol_TabDimmed] = t.tabInactive;
    c[ImGuiCol_TabDimmedSelected] = t.tabActive;
    c[ImGuiCol_TabDimmedSelectedOverline] = t.border;
    c[ImGuiCol_PlotHistogram] = t.accent;
    c[ImGuiCol_PlotHistogramHovered] = t.accent;
    c[ImGuiCol_TableHeaderBg] = t.sideBar;
    c[ImGuiCol_TableBorderStrong] = t.border;
    c[ImGuiCol_TableBorderLight] = t.border;
    c[ImGuiCol_TableRowBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TableRowBgAlt] = withAlpha(t.hover, t.hover.w * 0.5f);
    c[ImGuiCol_TextSelectedBg] = withAlpha(t.accent, 0.35f);
    c[ImGuiCol_DragDropTarget] = t.accent;
    c[ImGuiCol_NavCursor] = t.accent;
    c[ImGuiCol_NavWindowingHighlight] = t.accent;
    c[ImGuiCol_NavWindowingDimBg] = ImVec4(0, 0, 0, 0.4f);
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, t.dark ? 0.55f : 0.30f);
}
