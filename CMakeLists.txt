cmake_minimum_required(VERSION 3.20)
if(WIN32)
    project(ZuPather VERSION 0.5.2 LANGUAGES C RC)
elseif(APPLE)
    project(ZuPather VERSION 0.5.2 LANGUAGES C OBJC)
else()
    project(ZuPather VERSION 0.5.2 LANGUAGES C)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Load explicit source file manifest
include(cmake/sources.cmake)

if(WIN32)
    # Windows Resource file (.rc)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/res/zupather.rc")
        list(APPEND ZUPATHER_SOURCES res/zupather.rc)
    endif()

    # Define WIN32 GUI executable (ZuPather.exe)
    add_executable(ZuPather WIN32 ${ZUPATHER_SOURCES} ${ZUPATHER_HEADERS})

    target_include_directories(ZuPather PRIVATE
        src
        ${CMAKE_CURRENT_SOURCE_DIR}
    )

    # Common Windows System Libraries
    target_link_libraries(ZuPather PRIVATE
        user32
        gdi32
        comdlg32
        comctl32
        msimg32
        windowscodecs
        ole32
        shell32
        uxtheme
        dwmapi
        mfplat
        mfreadwrite
        mfuuid
        winmm
        wininet
    )
elseif(APPLE)
    # Homebrew / MacPorts search paths
    list(APPEND CMAKE_PREFIX_PATH "/opt/homebrew" "/usr/local")

    # macOS Compatibility Layer (CoreGraphics, CoreText & Cocoa View Subsystem)
    list(APPEND ZUPATHER_SOURCES
        src/compat/win32_macos_gdi.m
        src/compat/win32_macos_user.m
        src/compat/win32_macos_io.m
    )
    list(APPEND ZUPATHER_HEADERS
        src/compat/win32_macos_shim.h
    )

    # Bundle Resources for macOS App Bundle
    file(GLOB_RECURSE MACOS_BUNDLE_FONTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts/*.ttf")
    file(GLOB_RECURSE MACOS_BUNDLE_MEDIA "${CMAKE_CURRENT_SOURCE_DIR}/assets/media/*.*")
    set(MACOS_BUNDLE_RESOURCES ${MACOS_BUNDLE_FONTS} ${MACOS_BUNDLE_MEDIA})

    set(MACOS_ICON_PNG "${CMAKE_CURRENT_SOURCE_DIR}/assets/media/SMALLFROGonPAD.png")
    set(MACOS_ICON_ICNS "${CMAKE_CURRENT_BINARY_DIR}/ZuPather.icns")
    if(EXISTS "${MACOS_ICON_PNG}")
        execute_process(
            COMMAND bash -c "
                if command -v sips >/dev/null 2>&1 && command -v iconutil >/dev/null 2>&1; then
                    ICONSET=\"${CMAKE_CURRENT_BINARY_DIR}/ZuPather.iconset\"
                    rm -rf \"\$ICONSET\" && mkdir -p \"\$ICONSET\"
                    sips -z 16 16     \"${MACOS_ICON_PNG}\" --out \"\$ICONSET/icon_16x16.png\" >/dev/null 2>&1
                    sips -z 32 32     \"${MACOS_ICON_PNG}\" --out \"\$ICONSET/icon_16x16@2x.png\" >/dev/null 2>&1
                    sips -z 32 32     \"${MACOS_ICON_PNG}\" --out \"\$ICONSET/icon_32x32.png\" >/dev/null 2>&1
                    sips -z 64 64     \"${MACOS_ICON_PNG}\" --out \"\$ICONSET/icon_32x32@2x.png\" >/dev/null 2>&1
                    sips -z 128 128   \"${MACOS_ICON_PNG}\" --out \"\$ICONSET/icon_128x128.png\" >/dev/null 2>&1
                    sips -z 256 256   \"${MACOS_ICON_PNG}\" --out \"\$ICONSET/icon_128x128@2x.png\" >/dev/null 2>&1
                    sips -z 256 256   \"${MACOS_ICON_PNG}\" --out \"\$ICONSET/icon_256x256.png\" >/dev/null 2>&1
                    sips -z 512 512   \"${CMAKE_CURRENT_SOURCE_DIR}/assets/media/SMALLFROGonPAD.png\" --out \"\$ICONSET/icon_256x256@2x.png\" >/dev/null 2>&1
                    sips -z 512 512   \"${MACOS_ICON_PNG}\" --out \"\$ICONSET/icon_512x512.png\" >/dev/null 2>&1
                    sips -z 1024 1024 \"${MACOS_ICON_PNG}\" --out \"\$ICONSET/icon_512x512@2x.png\" >/dev/null 2>&1
                    iconutil -c icns \"\$ICONSET\" -o \"${MACOS_ICON_ICNS}\"
                    rm -rf \"\$ICONSET\"
                fi
            "
            RESULT_VARIABLE _ICNS_RES
        )
        if(_ICNS_RES EQUAL 0 AND EXISTS "${MACOS_ICON_ICNS}")
            list(APPEND MACOS_BUNDLE_RESOURCES "${MACOS_ICON_ICNS}")
        endif()
    endif()

    set_source_files_properties(${MACOS_BUNDLE_RESOURCES} PROPERTIES
        MACOSX_PACKAGE_LOCATION "Resources"
    )

    # Define macOS Application Bundle (ZuPather.app)
    add_executable(ZuPather MACOSX_BUNDLE
        ${ZUPATHER_SOURCES}
        ${ZUPATHER_HEADERS}
        ${MACOS_BUNDLE_RESOURCES}
    )

    target_include_directories(ZuPather PRIVATE
        src
        src/compat
        ${CMAKE_CURRENT_SOURCE_DIR}
    )

    set_target_properties(ZuPather PROPERTIES
        MACOSX_BUNDLE_BUNDLE_NAME "ZuPather"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.rizkybayuu.zupather"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_ICON_FILE "ZuPather.icns"
    )

    # Apple Native Frameworks
    target_link_libraries(ZuPather PRIVATE
        "-framework Cocoa"
        "-framework Carbon"
        "-framework QuartzCore"
        "-framework CoreGraphics"
        "-framework CoreText"
        "-framework ImageIO"
        "-framework UniformTypeIdentifiers"
    )
endif()

# WebP Library Resolution
if(MINGW)
    # Strictly enforce static linking on MinGW to prevent missing DLL errors
    target_link_libraries(ZuPather PRIVATE
        -Wl,-Bstatic
        -lwebpmux
        -lwebpdemux
        -lwebp
        -lsharpyuv
        -Wl,-Bdynamic
    )
elseif(APPLE)
    # Prefer static Homebrew/local archives so ZuPather.app stays self-contained
    find_path(WEBP_APPLE_INCLUDE_DIR NAMES webp/decode.h
        HINTS /opt/homebrew/opt/webp/include /opt/homebrew/include /usr/local/opt/webp/include /usr/local/include)
    if(WEBP_APPLE_INCLUDE_DIR)
        target_include_directories(ZuPather PRIVATE "${WEBP_APPLE_INCLUDE_DIR}")
    endif()
    find_library(WEBP_STATIC_MUX NAMES libwebpmux.a
        HINTS /opt/homebrew/opt/webp/lib /opt/homebrew/lib /usr/local/opt/webp/lib /usr/local/lib)
    find_library(WEBP_STATIC_DEMUX NAMES libwebpdemux.a
        HINTS /opt/homebrew/opt/webp/lib /opt/homebrew/lib /usr/local/opt/webp/lib /usr/local/lib)
    find_library(WEBP_STATIC_LIB NAMES libwebp.a
        HINTS /opt/homebrew/opt/webp/lib /opt/homebrew/lib /usr/local/opt/webp/lib /usr/local/lib)
    find_library(SHARPYUV_STATIC_LIB NAMES libsharpyuv.a
        HINTS /opt/homebrew/opt/webp/lib /opt/homebrew/opt/libsharpyuv/lib /opt/homebrew/lib /usr/local/opt/webp/lib /usr/local/lib)
    if(WEBP_STATIC_MUX AND WEBP_STATIC_DEMUX AND WEBP_STATIC_LIB)
        target_link_libraries(ZuPather PRIVATE
            "${WEBP_STATIC_MUX}"
            "${WEBP_STATIC_DEMUX}"
            "${WEBP_STATIC_LIB}"
        )
        if(SHARPYUV_STATIC_LIB)
            target_link_libraries(ZuPather PRIVATE "${SHARPYUV_STATIC_LIB}")
        endif()
    else()
        find_package(WebP CONFIG REQUIRED)
        set(WEBP_LIBS WebP::webp WebP::webpdemux)
        if(TARGET WebP::libwebpmux)
            list(APPEND WEBP_LIBS WebP::libwebpmux)
        elseif(TARGET WebP::webpmux)
            list(APPEND WEBP_LIBS WebP::webpmux)
        elseif(TARGET WebP::mux)
            list(APPEND WEBP_LIBS WebP::mux)
        endif()
        target_link_libraries(ZuPather PRIVATE ${WEBP_LIBS})
    endif()
else()
    find_package(WebP CONFIG QUIET)
    if(WebP_FOUND)
        set(WEBP_LIBS WebP::webp WebP::webpdemux)
        if(TARGET WebP::libwebpmux)
            list(APPEND WEBP_LIBS WebP::libwebpmux)
        elseif(TARGET WebP::webpmux)
            list(APPEND WEBP_LIBS WebP::webpmux)
        elseif(TARGET WebP::mux)
            list(APPEND WEBP_LIBS WebP::mux)
        endif()
        target_link_libraries(ZuPather PRIVATE ${WEBP_LIBS})
    else()
        find_package(PkgConfig QUIET)
        if(PkgConfig_FOUND)
            pkg_check_modules(WEBP QUIET libwebp libwebpdemux libwebpmux)
            if(WEBP_FOUND)
                target_include_directories(ZuPather PRIVATE ${WEBP_INCLUDE_DIRS})
                target_link_libraries(ZuPather PRIVATE ${WEBP_LIBRARIES})
            endif()
        endif()
        if(NOT WEBP_FOUND)
            target_link_libraries(ZuPather PRIVATE webp webpdemux webpmux)
        endif()
    endif()
endif()

# Zstandard (zstd) Library Resolution
if(MINGW)
    target_link_libraries(ZuPather PRIVATE
        -Wl,-Bstatic
        -lzstd
        -lz
        -Wl,-Bdynamic
    )
elseif(APPLE)
    find_path(ZSTD_APPLE_INCLUDE_DIR NAMES zstd.h
        HINTS /opt/homebrew/opt/zstd/include /opt/homebrew/include /usr/local/opt/zstd/include /usr/local/include)
    if(ZSTD_APPLE_INCLUDE_DIR)
        target_include_directories(ZuPather PRIVATE "${ZSTD_APPLE_INCLUDE_DIR}")
    endif()
    find_library(ZSTD_STATIC_LIB NAMES libzstd.a
        HINTS /opt/homebrew/opt/zstd/lib /opt/homebrew/lib /usr/local/opt/zstd/lib /usr/local/lib)
    if(ZSTD_STATIC_LIB)
        target_link_libraries(ZuPather PRIVATE "${ZSTD_STATIC_LIB}")
    else()
        find_package(zstd CONFIG QUIET)
        if(TARGET zstd::libzstd_static)
            target_link_libraries(ZuPather PRIVATE zstd::libzstd_static)
        elseif(TARGET zstd::libzstd_shared)
            target_link_libraries(ZuPather PRIVATE zstd::libzstd_shared)
        else()
            target_link_libraries(ZuPather PRIVATE zstd)
        endif()
    endif()
    find_package(ZLIB QUIET)
    if(ZLIB_FOUND)
        target_link_libraries(ZuPather PRIVATE ZLIB::ZLIB)
    else()
        target_link_libraries(ZuPather PRIVATE z)
    endif()
else()
    find_package(zstd CONFIG QUIET)
    if(zstd_FOUND)
        if(TARGET zstd::libzstd_static)
            target_link_libraries(ZuPather PRIVATE zstd::libzstd_static)
        elseif(TARGET zstd::libzstd_shared)
            target_link_libraries(ZuPather PRIVATE zstd::libzstd_shared)
        endif()
    else()
        find_package(PkgConfig QUIET)
        if(PkgConfig_FOUND)
            pkg_check_modules(ZSTD QUIET libzstd)
            if(ZSTD_FOUND)
                target_include_directories(ZuPather PRIVATE ${ZSTD_INCLUDE_DIRS})
                target_link_libraries(ZuPather PRIVATE ${ZSTD_LIBRARIES})
            endif()
        endif()
        if(NOT ZSTD_FOUND)
            find_library(ZSTD_LIB NAMES zstd zstd_static)
            if(ZSTD_LIB)
                target_link_libraries(ZuPather PRIVATE ${ZSTD_LIB})
            endif()
        endif()
    endif()
    find_package(ZLIB QUIET)
    if(ZLIB_FOUND)
        target_link_libraries(ZuPather PRIVATE ZLIB::ZLIB)
    endif()
endif()

# Compiler & Linker Flag Optimizations
if(MSVC)
    target_compile_definitions(ZuPather PRIVATE
        _CRT_SECURE_NO_WARNINGS
        _USE_MATH_DEFINES
    )
    target_compile_options(ZuPather PRIVATE
        /O2
        /W3
        /utf-8
    )
    target_link_options(ZuPather PRIVATE
        /SUBSYSTEM:WINDOWS
    )
elseif(APPLE OR CMAKE_C_COMPILER_ID MATCHES "AppleClang")
    target_compile_definitions(ZuPather PRIVATE
        _stricmp=strcasecmp
        _strnicmp=strncasecmp
    )
    target_compile_options(ZuPather PRIVATE
        -O2
        -Wall
        -Wextra
        -Wno-unused-parameter
    )
elseif(MINGW OR CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(ZuPather PRIVATE
        -O2
        -Wall
        -Wextra
        -Wno-unused-parameter
    )
    if(WIN32)
        target_link_options(ZuPather PRIVATE -static -static-libgcc)
    endif()
    target_link_libraries(ZuPather PRIVATE -lm)
endif()
