# CHESS_BUNDLE_SDL: build SDL3 and SDL3_image from source as static libraries and link them into the app, so it runs
# on machines that don't have them (the release packages, roadmap #54). Everything is downloaded at a fixed version
# and checked against its SHA-256.
#
# SDL_image keeps only the decoders that need no other library (stb_image for PNG and JPEG, nanosvg for SVG, and
# ImageIO on macOS), plus libwebp, built here as well because WebP is one of the documented piece-set formats. AVIF,
# TIFF and JPEG XL are left out: piece sets don't use them and each would add another library.
if (CMAKE_VERSION VERSION_LESS 3.24)
    message(FATAL_ERROR "CHESS_BUNDLE_SDL needs CMake 3.24 or newer (for FetchContent's OVERRIDE_FIND_PACKAGE)")
endif()
enable_language(C)

set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
FetchContent_Declare(SDL3
        URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz
        URL_HASH SHA256=60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)

# libwebp's own build, without its command-line tools. OVERRIDE_FIND_PACKAGE makes SDL_image's find_package(webp)
# use it instead of looking for an installed copy.
foreach (tool ANIM_UTILS CWEBP DWEBP GIF2WEBP IMG2WEBP VWEBP WEBPINFO WEBPMUX EXTRAS)
    set(WEBP_BUILD_${tool} OFF CACHE BOOL "" FORCE)
endforeach()
set(WEBP_BUILD_LIBWEBPMUX ON CACHE BOOL "" FORCE)
FetchContent_Declare(webp
        URL https://storage.googleapis.com/downloads.webmproject.org/releases/webp/libwebp-1.6.0.tar.gz
        URL_HASH SHA256=e4ab7009bf0629fd11982d4c2aa83964cf244cffba7347ecd39019a9e38c4564
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        OVERRIDE_FIND_PACKAGE)

set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE) # SDL_image's and libwebp's switch for a static library
set(SDLIMAGE_VENDORED OFF CACHE BOOL "" FORCE)
set(SDLIMAGE_DEPS_SHARED OFF CACHE BOOL "" FORCE) # link libwebp in rather than loading it at run time
set(SDLIMAGE_STRICT ON CACHE BOOL "" FORCE) # fail the build if a format we asked for can't be built
set(SDLIMAGE_AVIF OFF CACHE BOOL "" FORCE)
set(SDLIMAGE_TIF OFF CACHE BOOL "" FORCE)
set(SDLIMAGE_JXL OFF CACHE BOOL "" FORCE)
set(SDLIMAGE_PNG_LIBPNG OFF CACHE BOOL "" FORCE)
set(SDLIMAGE_SAMPLES OFF CACHE BOOL "" FORCE)
set(SDLIMAGE_TESTS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(SDL3_image
        URL https://github.com/libsdl-org/SDL_image/releases/download/release-3.4.10/SDL3_image-3.4.10.tar.gz
        URL_HASH SHA256=081f583c499b34e0b573d84b7e13cdb6f74328eb35510e1a38504f22a20f7ebb
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)

FetchContent_MakeAvailable(SDL3 webp)
# The names SDL_image links against, as an installed libwebp would define them.
add_library(WebP::webp ALIAS webp)
add_library(WebP::webpdemux ALIAS webpdemux)
add_library(WebP::libwebpmux ALIAS libwebpmux)
FetchContent_MakeAvailable(SDL3_image)

# Third-party code: don't hold it to this project's warning flags.
foreach (target SDL3-static SDL3_image-static webp webpdemux libwebpmux sharpyuv webpdecode webpdsp webpencode
                webpdspdecode webputils webputilsdecode)
    if (TARGET ${target})
        get_target_property(type ${target} TYPE)
        if (NOT type STREQUAL "INTERFACE_LIBRARY")
            target_compile_options(${target} PRIVATE -w)
        endif()
    endif()
endforeach()

set(SDL3_FOUND TRUE)
set(SDL3_image_FOUND TRUE)
# Their licenses go in the packages next to the app's own.
set(CHESS_BUNDLED_LICENSES
        "${sdl3_SOURCE_DIR}/LICENSE.txt" SDL3.txt
        "${sdl3_image_SOURCE_DIR}/LICENSE.txt" SDL3_image.txt
        "${webp_SOURCE_DIR}/COPYING" libwebp.txt)
