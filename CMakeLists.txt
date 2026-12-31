cmake_minimum_required(VERSION 3.20)
# The version of the app: a release is tagged v<VERSION> (see "Releases" in the README).
project(chess_from_scratch VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20) # C++20 for <bit> (std::popcount, std::countr_zero)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON) # lets VS Code IntelliSense see the real compiler flags

option(CHESS_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(CHESS_SANITIZE_THREADS "Build with ThreadSanitizer, which finds data races" OFF)
# For a self-contained app (the release packages): download SDL3 and SDL3_image and link them in statically.
option(CHESS_BUNDLE_SDL "Build SDL3 and SDL3_image from source and link them into the app" OFF)

if (CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    add_compile_options(-Wall -Wextra -Wpedantic)
    if (CHESS_SANITIZE)
        add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address,undefined)
    elseif (CHESS_SANITIZE_THREADS)
        add_compile_options(-fsanitize=thread -fno-omit-frame-pointer)
        add_link_options(-fsanitize=thread)
    endif()
elseif (MSVC)
    # /utf-8: the sources are UTF-8, which Visual Studio otherwise only assumes for files with a byte order mark.
    add_compile_options(/W3 /utf-8)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS) # getenv and other standard functions it calls deprecated
    if (CHESS_SANITIZE OR CHESS_SANITIZE_THREADS)
        message(FATAL_ERROR "CHESS_SANITIZE and CHESS_SANITIZE_THREADS need GCC or Clang")
    endif()
    # A self-contained app has the C++ runtime linked in too, so it doesn't need Microsoft's redistributable.
    if (CHESS_BUNDLE_SDL)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
endif()

# Game logic lives in a library so anything built later and the tests share exactly the same code.
add_library(chess_core
        src/board.cpp
        src/fen.cpp
        src/paths.cpp
        src/move.cpp
        src/movegen.cpp
        src/game.cpp
        src/san.cpp
        src/pgn.cpp
        src/eval.cpp
        src/search.cpp
        src/uci.cpp
        src/book.cpp
        src/bot.cpp
        src/chess960.cpp
        src/tamerlane.cpp
        src/tamerlane_search.cpp
        src/analysis.cpp
        src/savegame.cpp
        src/gameexport.cpp
        src/piece.cpp
        src/rating.cpp)
target_include_directories(chess_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
# Game review can analyze positions on several threads.
find_package(Threads REQUIRED)
target_link_libraries(chess_core PUBLIC Threads::Threads)

# The engine as a program of its own, for chess programs that speak UCI, such as Cute Chess and En Croissant.
add_executable(chess_uci src/uci_main.cpp)
target_link_libraries(chess_uci PRIVATE chess_core)
target_compile_definitions(chess_uci PRIVATE CHESS_VERSION="${PROJECT_VERSION}")

# Makes the bots' opening book from a collection of games: see src/book_main.cpp.
add_executable(chess_book src/book_main.cpp)
target_link_libraries(chess_book PRIVATE chess_core)

# ---- Tests: run with `ctest --test-dir <build dir> --output-on-failure` ----
enable_testing()

add_executable(chess_tests
        tests/test_main.cpp
        tests/square_tests.cpp
        tests/piece_tests.cpp
        tests/board_tests.cpp
        tests/chess960_tests.cpp
        tests/fen_tests.cpp
        tests/move_tests.cpp
        tests/attack_tests.cpp
        tests/movegen_tests.cpp
        tests/game_tests.cpp
        tests/engine_tests.cpp
        tests/threads_tests.cpp
        tests/uci_tests.cpp
        tests/book_tests.cpp
        tests/notation_tests.cpp
        tests/analysis_tests.cpp
        tests/savegame_tests.cpp
        tests/edge_case_tests.cpp
        tests/export_tests.cpp
        tests/property_tests.cpp
        tests/rating_tests.cpp
        tests/tamerlane_tests.cpp
        tests/variant_tests.cpp)
# chess_tests links chess_core through chess_ui (below); linking both would list chess_core twice.

add_test(NAME unit_tests COMMAND chess_tests)

# The unit tests drive the UCI engine as a class; this runs the program itself, through its standard input and output.
add_test(NAME uci_program
        COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:chess_uci>
        -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/uci_program.txt
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/uci_program.cmake)

# Deep perft takes a few seconds, so it's a separate test labeled "slow".
# Skip it with `ctest -LE slow`; run only it with `ctest -L slow`.
add_executable(chess_perft_deep tests/test_main.cpp tests/perft_deep.cpp)
target_link_libraries(chess_perft_deep PRIVATE chess_core)
add_test(NAME perft_deep COMMAND chess_perft_deep)
set_tests_properties(perft_deep PROPERTIES LABELS slow)

# The property tests again with 20 times the random positions. Labeled "slow".
add_executable(chess_fuzz tests/test_main.cpp tests/property_tests.cpp)
target_compile_definitions(chess_fuzz PRIVATE CHESS_PROPERTY_SCALE=20)
target_link_libraries(chess_fuzz PRIVATE chess_core)
add_test(NAME property_fuzz COMMAND chess_fuzz)
set_tests_properties(property_fuzz PROPERTIES LABELS slow)

# Bot-vs-bot games that check each difficulty level beats the one below it. Also labeled "slow".
add_executable(chess_bot_matches tests/test_main.cpp tests/bot_matches.cpp)
target_link_libraries(chess_bot_matches PRIVATE chess_core)
add_test(NAME bot_matches COMMAND chess_bot_matches)
set_tests_properties(bot_matches PROPERTIES LABELS slow)

# Performance benchmarks: ./chess_bench prints throughput for each hot path. Under ctest (label "perf") it runs with
# --check, which in an optimized build fails if anything is far below its floor and otherwise just runs each once.
add_executable(chess_bench tests/benchmarks.cpp)
target_link_libraries(chess_bench PRIVATE chess_core)
add_test(NAME benchmarks COMMAND chess_bench --check)
set_tests_properties(benchmarks PROPERTIES LABELS perf)

# Elo ratings for the bots from bot-vs-bot matches (see docs/BOTS.md). Takes hours, so it isn't a ctest entry.
add_executable(chess_ratings tests/bot_ratings.cpp)
target_link_libraries(chess_ratings PRIVATE chess_core)

# ---- Playing over the network ----
# The connection and the match, without a window, so the tests can play whole games between two of them.
add_library(chess_online src/variant.cpp src/net_link.cpp src/online.cpp)
target_link_libraries(chess_online PUBLIC chess_core)
if (WIN32)
    target_link_libraries(chess_online PRIVATE ws2_32)
endif()
target_link_libraries(chess_tests PRIVATE chess_online)
target_sources(chess_tests PRIVATE tests/online_tests.cpp)

# ---- The graphical app (roadmap milestone 2) ----
# Board-interaction logic that needs no window lives in chess_ui, so the tests cover it everywhere. The app itself
# needs SDL3 (windowing, input, drawing) and Dear ImGui (panels, menus, text); it's only built when SDL3 is found,
# so CI and anyone who just wants the engine don't need either.
add_library(chess_ui gui/board_view.cpp gui/contrast.cpp gui/eval_graph.cpp gui/exports.cpp gui/font_encoding.cpp
        gui/game_clock.cpp gui/hints.cpp gui/motion.cpp gui/palette.cpp gui/piece_set.cpp gui/practice.cpp
        gui/settings.cpp gui/sound_synth.cpp gui/tamerlane_view.cpp gui/tutor.cpp gui/wording.cpp gui/workers.cpp)
target_include_directories(chess_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/gui)
target_link_libraries(chess_ui PUBLIC chess_core chess_online)
target_link_libraries(chess_tests PRIVATE chess_ui)
target_sources(chess_tests PRIVATE tests/contrast_tests.cpp tests/eval_graph_tests.cpp tests/exports_tests.cpp
        tests/game_clock_tests.cpp tests/gui_logic_tests.cpp tests/piece_set_tests.cpp tests/practice_tests.cpp
        tests/tutor_tests.cpp tests/worker_tests.cpp)
target_compile_definitions(chess_tests PRIVATE CHESS_SOURCE_ASSETS="${CMAKE_SOURCE_DIR}/assets")

option(CHESS_GUI "Build the graphical app if SDL3 is available" ON)
if (CHESS_GUI)
    include(FetchContent)
    if (CHESS_BUNDLE_SDL)
        include(cmake/BundleSDL.cmake)
    else()
        find_package(SDL3 CONFIG QUIET)
        find_package(SDL3_image CONFIG QUIET)
    endif()
    if (SDL3_FOUND)
        FetchContent_Declare(imgui
                URL https://github.com/ocornut/imgui/archive/refs/tags/v1.92.9.tar.gz
                DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
        FetchContent_MakeAvailable(imgui)
        add_library(imgui STATIC
                ${imgui_SOURCE_DIR}/imgui.cpp
                ${imgui_SOURCE_DIR}/imgui_draw.cpp
                ${imgui_SOURCE_DIR}/imgui_tables.cpp
                ${imgui_SOURCE_DIR}/imgui_widgets.cpp
                ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
                ${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer3.cpp)
        target_include_directories(imgui SYSTEM PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
        target_link_libraries(imgui PUBLIC SDL3::SDL3)
        # Third-party code: don't hold it to this project's warning flags.
        target_compile_options(imgui PRIVATE -w)

        # WIN32 and MACOSX_BUNDLE: a windowed app rather than a console program. Each only matters on its own system.
        add_executable(chess_gui WIN32 MACOSX_BUNDLE
                gui/main.cpp
                gui/app.cpp
                gui/app_ui.cpp
                gui/app_board.cpp
                gui/app_online.cpp
                gui/app_practice.cpp
                gui/app_tamerlane.cpp
                gui/theme.cpp
                gui/font_check.cpp
                gui/piece_renderer.cpp
                gui/pieces.cpp
                gui/sound.cpp)
        # A private copy of ImGui's stb_truetype, to check fonts before ImGui loads them: third-party code.
        set_source_files_properties(gui/font_check.cpp PROPERTIES COMPILE_OPTIONS "-w")
        # "Chess from Scratch.app" on macOS; a plain lowercase program name elsewhere.
        if (APPLE)
            set_target_properties(chess_gui PROPERTIES OUTPUT_NAME "Chess from Scratch")
        else()
            set_target_properties(chess_gui PROPERTIES OUTPUT_NAME "chess-from-scratch")
        endif()
        set_target_properties(chess_gui PROPERTIES
                MACOSX_BUNDLE_INFO_PLIST ${CMAKE_SOURCE_DIR}/cmake/Info.plist.in
                MACOSX_BUNDLE_BUNDLE_NAME "Chess from Scratch"
                MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.mohymin-i.chess-from-scratch"
                MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
                MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
                MACOSX_BUNDLE_COPYRIGHT "Copyright (c) 2026 Mohymin Islam. MIT License.")
        target_compile_definitions(chess_gui PRIVATE CHESS_VERSION="${PROJECT_VERSION}")
        target_link_libraries(chess_gui PRIVATE chess_ui imgui)
        if (MINGW AND CHESS_BUNDLE_SDL)
            target_link_options(chess_gui PRIVATE -static) # the C++ runtime too, as with Visual Studio above
        endif()
        # SDL3_image reads piece sets made of image files (SVG, PNG and more). Without it the app still builds, with
        # the built-in and font piece sets only.
        if (SDL3_image_FOUND)
            target_link_libraries(chess_gui PRIVATE SDL3_image::SDL3_image)
            target_compile_definitions(chess_gui PRIVATE CHESS_HAS_SDL_IMAGE)
        else()
            message(STATUS "SDL3_image not found: the app can't load image piece sets (install SDL3_image for them)")
        endif()
        # The bundled piece sets: inside the app bundle on macOS, next to the program elsewhere. A development build
        # run from the build folder also falls back to the source tree.
        if (APPLE)
            set(CHESS_ASSETS_DEST "$<TARGET_BUNDLE_CONTENT_DIR:chess_gui>/Resources/assets")
        else()
            set(CHESS_ASSETS_DEST "$<TARGET_FILE_DIR:chess_gui>/assets")
        endif()
        add_custom_command(TARGET chess_gui POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets ${CHESS_ASSETS_DEST}
                COMMENT "Copying the bundled piece sets")
        # Copying the piece sets in changes the bundle after the linker signed the program, so sign the whole bundle
        # again, ad hoc (no developer certificate). Otherwise the signature doesn't verify ("code has no resources but
        # signature indicates they must be present"), and macOS calls a downloaded copy damaged.
        find_program(CHESS_CODESIGN codesign)
        if (APPLE AND CHESS_CODESIGN)
            add_custom_command(TARGET chess_gui POST_BUILD
                    COMMAND ${CHESS_CODESIGN} --force --sign - $<TARGET_BUNDLE_DIR:chess_gui>
                    COMMENT "Signing the app bundle (ad hoc)")
        endif()
        target_compile_definitions(chess_gui PRIVATE CHESS_SOURCE_ASSETS="${CMAKE_SOURCE_DIR}/assets")

        # `cpack` (roadmap #54): the app, its piece sets and the licenses of everything in it, as the "app" install
        # component (libwebp has install rules of its own, which the packages leave out). cpack makes a disk image on
        # macOS, a .zip on Windows and a .tar.gz on Linux; see "Releases" in the README.
        if (APPLE)
            install(TARGETS chess_gui BUNDLE DESTINATION . COMPONENT app) # the piece sets are inside the bundle
        else()
            install(TARGETS chess_gui RUNTIME DESTINATION . COMPONENT app)
            install(DIRECTORY assets DESTINATION . COMPONENT app) # next to the program, where the app looks
        endif()
        install(FILES LICENSE DESTINATION . RENAME LICENSE.txt COMPONENT app)
        install(FILES ${imgui_SOURCE_DIR}/LICENSE.txt DESTINATION third-party-licenses RENAME "Dear ImGui.txt"
                COMPONENT app)
        while (CHESS_BUNDLED_LICENSES)
            list(POP_FRONT CHESS_BUNDLED_LICENSES file name)
            install(FILES ${file} DESTINATION third-party-licenses RENAME ${name} COMPONENT app)
        endwhile()
        set(CPACK_INSTALL_CMAKE_PROJECTS "${CMAKE_BINARY_DIR};${PROJECT_NAME};app;/")
        set(CPACK_PACKAGE_NAME "Chess from Scratch")
        set(CPACK_PACKAGE_VENDOR "Mohymin Islam")
        set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "A chess game with six bots, game review and custom piece sets")
        set(CPACK_PACKAGE_CHECKSUM SHA256) # a .sha256 file next to each package
        if (APPLE)
            set(CPACK_GENERATOR DragNDrop)
            set(CPACK_PACKAGE_FILE_NAME "chess-from-scratch-${PROJECT_VERSION}-macos")
        else()
            if (WIN32)
                set(CPACK_GENERATOR ZIP)
            else()
                set(CPACK_GENERATOR TGZ)
            endif()
            string(TOLOWER "chess-from-scratch-${PROJECT_VERSION}-${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}"
                    CPACK_PACKAGE_FILE_NAME)
        endif()
        include(CPack)
    else()
        message(STATUS "SDL3 not found: skipping the graphical app (install SDL3 to build it)")
    endif()
endif()
