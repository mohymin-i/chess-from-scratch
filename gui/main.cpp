// Entry point for the graphical app: an SDL3 window drawn with Dear ImGui's SDL renderer backend.
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cstdio>
#include <algorithm>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "app.h"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
#include "savegame.h"
#include "settings.h"

namespace {

// A mouse drag for the CHESS_GUI_DRAGS dev hook: press on `from` on frame `frame`, let go over `to` a few frames later.
struct ScriptedDrag {
    int frame = 0;
    std::string from; // "e2", or "k10" on the bigger board of Tamerlane chess, or a point in the window: "120,400"
    std::string to;   // the same as `from` for a click
};

std::vector<ScriptedDrag> parseScriptedDrags(const std::string& text) {
    std::vector<ScriptedDrag> drags;
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t end = std::min(text.find(';', start), text.size());
        const std::string item = text.substr(start, end - start);
        start = end + 1;
        const std::size_t colon = item.find(':');
        const auto isLetter = [](char c) { return c >= 'a' && c <= 'z'; };
        ScriptedDrag d;
        if (colon != std::string::npos && item.find(',') != std::string::npos) {
            d.frame = std::atoi(item.substr(0, colon).c_str());
            const std::size_t arrow = std::min(item.find('>'), item.size());
            d.from = item.substr(colon + 1, arrow - colon - 1);
            d.to = arrow < item.size() ? item.substr(arrow + 1) : d.from;
        } else if (colon != std::string::npos) {
            d.frame = std::atoi(item.substr(0, colon).c_str());
            std::size_t second = colon + 2;
            while (second < item.size() && !isLetter(item[second])) ++second;
            if (second < item.size() && isLetter(item[colon + 1])) {
                d.from = item.substr(colon + 1, second - colon - 1);
                d.to = item.substr(second);
            }
        }
        if (d.from.empty() || d.to.empty()) std::fprintf(stderr, "Bad drag \"%s\"\n", item.c_str());
        else drags.push_back(d);
    }
    return drags;
}

void pushScriptedDrags(const App& app, SDL_Window* window, const std::vector<ScriptedDrag>& drags, int frame) {
    constexpr int DRAG_FRAMES = 4;
    const SDL_WindowID id = SDL_GetWindowID(window);
    const auto mouse = [&](const std::string& where, Uint32 type) {
        ImVec2 point;
        const bool given = std::sscanf(where.c_str(), "%f,%f", &point.x, &point.y) == 2;
        const std::optional<ImVec2> at = given ? point : app.squareCenter(where);
        if (!at) return;
        SDL_Event e{};
        e.type = type;
        if (type == SDL_EVENT_MOUSE_MOTION) {
            e.motion.windowID = id;
            e.motion.x = at->x;
            e.motion.y = at->y;
        } else {
            e.button.windowID = id;
            e.button.button = SDL_BUTTON_LEFT;
            e.button.down = type == SDL_EVENT_MOUSE_BUTTON_DOWN;
            e.button.clicks = 1;
            e.button.x = at->x;
            e.button.y = at->y;
        }
        SDL_PushEvent(&e);
    };
    for (const ScriptedDrag& d : drags) {
        if (frame == d.frame) {
            mouse(d.from, SDL_EVENT_MOUSE_MOTION);
        } else if (frame == d.frame + 1) {
            mouse(d.from, SDL_EVENT_MOUSE_BUTTON_DOWN);
        } else if (frame == d.frame + DRAG_FRAMES) {
            mouse(d.to, SDL_EVENT_MOUSE_MOTION);
        } else if (frame == d.frame + DRAG_FRAMES + 1) {
            mouse(d.to, SDL_EVENT_MOUSE_BUTTON_UP);
        }
    }
}

// Types into whatever has the keyboard, for the CHESS_GUI_TYPE dev hook. "<Return>" presses that key; any name SDL has
// for a key will do. `text` has to last until the events have been handled.
void pushScriptedText(SDL_Window* window, const std::string& text) {
    SDL_Event e{};
    if (text.size() > 2 && text.front() == '<' && text.back() == '>') {
        const SDL_Keycode key = SDL_GetKeyFromName(text.substr(1, text.size() - 2).c_str());
        if (key == SDLK_UNKNOWN) std::fprintf(stderr, "No key named %s\n", text.c_str());
        for (const bool down : {true, false}) {
            e = {};
            e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
            e.key.windowID = SDL_GetWindowID(window);
            e.key.scancode = SDL_GetScancodeFromKey(key, nullptr);
            e.key.key = key;
            e.key.down = down;
            SDL_PushEvent(&e);
        }
        return;
    }
    e.type = SDL_EVENT_TEXT_INPUT;
    e.text.windowID = SDL_GetWindowID(window);
    e.text.text = text.c_str();
    SDL_PushEvent(&e);
}

// Splits "20:one;40:two" into what to do and the frame to do it on. An item without a frame gets frame -1.
std::vector<std::pair<int, std::string>> parseScript(const std::string& script) {
    std::vector<std::pair<int, std::string>> items;
    for (std::size_t start = 0; start <= script.size();) {
        const std::size_t end = std::min(script.find(';', start), script.size());
        const std::string item = script.substr(start, end - start);
        const std::size_t digits = item.find_first_not_of("0123456789");
        const bool timed = digits != std::string::npos && digits > 0 && item[digits] == ':';
        if (timed) items.emplace_back(std::atoi(item.c_str()), item.substr(digits + 1));
        else if (!item.empty()) items.emplace_back(-1, item);
        start = end + 1;
    }
    return items;
}

// Says why the app can't start, in a message box as well: a Windows app has no console to print to.
void reportStartupFailure(const char* what) {
    const std::string message = std::string(what) + ": " + SDL_GetError();
    std::fprintf(stderr, "%s\n", message.c_str());
    if (std::getenv("CHESS_GUI_SCREENSHOT")) return; // scripted: nobody is there to close the box
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Chess from Scratch", message.c_str(), nullptr);
}

} // namespace

int main(int argc, char** argv) {
    SDL_SetAppMetadata("Chess from Scratch", CHESS_VERSION, "io.github.mohymin-i.chess-from-scratch");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        reportStartupFailure("Couldn't start SDL");
        return 1;
    }

    AppSettings settings;
    if (const std::filesystem::path path = settingsPath(); !path.empty()) {
        if (const std::optional<std::string> text = readWholeFile(path)) settings = parseSettings(*text);
    }

    // SDL window coordinates are already in points on macOS; elsewhere the content scale says how big a point is.
#ifdef __APPLE__
    const float uiScale = 1.0f;
#else
    const float displayScale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    const float uiScale = displayScale > 0 ? displayScale : 1.0f;
#endif
    SDL_Rect usable{};
    if (!SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable)) usable = {};
    const WindowSize size = fitWindow(settings.windowWidth, settings.windowHeight, uiScale, {usable.w, usable.h});
    const WindowSize smallest = fitWindow(760, 560, uiScale, {usable.w, usable.h});

    const SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    SDL_Window* window = SDL_CreateWindow("Chess from Scratch", size.width, size.height, flags);
    if (!window) {
        reportStartupFailure("Couldn't open a window");
        SDL_Quit();
        return 1;
    }
    SDL_SetWindowMinimumSize(window, smallest.width, smallest.height);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, nullptr);
    if (!renderer) {
        reportStartupFailure("Couldn't create a renderer");
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    SDL_SetRenderVSync(renderer, 1);
    if (usable.w > 0 && usable.h > 0) {
        // In the middle of the usable area. The position is the contents' corner, so the title bar goes above it.
        const int titleBar = static_cast<int>(TITLE_BAR_HEIGHT * uiScale);
        SDL_SetWindowPosition(window, usable.x + (usable.w - size.width) / 2,
                              usable.y + titleBar + std::max(0, usable.h - titleBar - size.height) / 2);
    } else {
        SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    }
    SDL_ShowWindow(window);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    // No keyboard navigation: the arrow keys step through the game instead.
    io.IniFilename = nullptr; // the app keeps its own settings; ImGui's window layout isn't needed
    ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer3_Init(renderer);

    // For development and documentation screenshots:
    //   CHESS_GUI_SCREENSHOT=file.bmp   save the window to the file after CHESS_GUI_FRAMES frames (default 45), then quit
    //   CHESS_GUI_COMMAND="name;90:name"  run command-palette commands at startup, e.g. "Game: Review Game", or on the
    //                                     given frame
    //   CHESS_GUI_DRAGS="20:e2e4;40:g1f3"  drag a piece with the mouse, starting on the given frame
    //   CHESS_GUI_DRAGS="20:120,400;40:120,400>200,400"  click a point in the window, or drag between two
    //   CHESS_GUI_TYPE="30:carlsen;40:<Return>"  type into the text field in use, and press a key
    //   CHESS_GUI_ONLINE="host:ABC234"  wait for another app with this join code (on online_port in settings.ini), or
    //   CHESS_GUI_ONLINE="join:127.0.0.1:29960#ABC234"  join one
    const char* screenshotPath = std::getenv("CHESS_GUI_SCREENSHOT");
    const char* framesText = std::getenv("CHESS_GUI_FRAMES");
    const int screenshotFrame = framesText ? std::max(2, std::atoi(framesText)) : 45;
    int frameCount = 0;
    {
        App app(window, settings, uiScale);
        const auto runCommand = [&app](const std::string& name) {
            if (!name.empty() && !app.runCommand(name)) std::fprintf(stderr, "No command named \"%s\"\n", name.c_str());
        };
        std::vector<std::pair<int, std::string>> laterCommands; // by the frame they run on
        if (const char* commands = std::getenv("CHESS_GUI_COMMAND")) {
            for (auto& [frame, name] : parseScript(commands)) {
                if (frame < 0) runCommand(name);
                else laterCommands.emplace_back(frame, std::move(name));
            }
        }
        std::vector<std::pair<int, std::string>> typing;
        if (const char* text = std::getenv("CHESS_GUI_TYPE")) typing = parseScript(text);
        // A game to open, as when a file is opened with the app. Anything starting with a dash is meant as an option,
        // which there are none of.
        if (argc > 1 && argv[1][0] != '-') app.openFile(argv[1]);
        if (const char* online = std::getenv("CHESS_GUI_ONLINE")) {
            const std::string text = online;
            if (text.rfind("host:", 0) == 0) app.hostOnline(text.substr(5));
            else if (text.rfind("join:", 0) == 0) app.joinOnline(text.substr(5));
        }
        std::vector<ScriptedDrag> drags;
        if (const char* text = std::getenv("CHESS_GUI_DRAGS")) drags = parseScriptedDrags(text);
        bool running = true;
        int busyFrames = 0; // ImGui needs a few frames after any input to settle hover and click states
        while (running) {
            SDL_Event event;
            const int wait = app.idleWaitMs();
            if (wait > 0 && busyFrames <= 0 && !screenshotPath) SDL_WaitEventTimeout(nullptr, wait);
            --busyFrames;
            pushScriptedDrags(app, window, drags, frameCount);
            for (const auto& [frame, name] : laterCommands) {
                if (frame == frameCount) runCommand(name);
            }
            for (const auto& [frame, text] : typing) {
                if (frame == frameCount) pushScriptedText(window, text);
            }
            while (SDL_PollEvent(&event)) {
                busyFrames = 3;
                ImGui_ImplSDL3_ProcessEvent(&event);
                if (event.type == SDL_EVENT_QUIT) running = false;
                if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && event.window.windowID == SDL_GetWindowID(window)) {
                    running = false;
                }
                app.handleEvent(event);
            }
            if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) {
                app.whileMinimized();
                SDL_Delay(20);
                continue;
            }
            if (app.needsStyleRebuild()) app.rebuildStyle();

            ImGui_ImplSDLRenderer3_NewFrame();
            ImGui_ImplSDL3_NewFrame();
            ImGui::NewFrame();
            app.frame();
            ImGui::Render();

            SDL_SetRenderScale(renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
            SDL_RenderClear(renderer);
            ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
            ++frameCount;
            if (screenshotPath && frameCount == screenshotFrame) {
                if (SDL_Surface* shot = SDL_RenderReadPixels(renderer, nullptr)) {
                    if (!SDL_SaveBMP(shot, screenshotPath)) std::fprintf(stderr, "Screenshot failed: %s\n", SDL_GetError());
                    SDL_DestroySurface(shot);
                }
                running = false;
            }
            SDL_RenderPresent(renderer);
            if (app.quitRequested()) running = false;
        }
        app.shutdown();
    }

    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
