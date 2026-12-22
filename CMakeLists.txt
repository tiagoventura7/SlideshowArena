cmake_minimum_required(VERSION 3.21)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Minimum macOS version")
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal binary")
    endif()
endif()

project(SlideshowArena VERSION 1.0.1 LANGUAGES C CXX)
if(APPLE)
    enable_language(OBJCXX)
    set(CMAKE_OBJCXX_STANDARD 17)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(MSVC)
    # Static CRT: the plugin DLL does not depend on a VC++ redistributable.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# ---------------------------------------------------------------------------
# FFGL SDK (Resolume) - pinned commit
# Override with -DFETCHCONTENT_SOURCE_DIR_FFGL=/path/to/ffgl for offline builds.
# ---------------------------------------------------------------------------
include(FetchContent)
FetchContent_Declare(ffgl
    GIT_REPOSITORY https://github.com/resolume/ffgl.git
    GIT_TAG 5b6e07840277df9ec35a228b9eb067636316350f
    SOURCE_SUBDIR none   # only the sources are used
)
FetchContent_MakeAvailable(ffgl)
set(FFGL_LIB ${ffgl_SOURCE_DIR}/source/lib)

if(WIN32 AND NOT MSVC)
    # MinGW (cross) build: compile GLEW from source.
    # Override with -DFETCHCONTENT_SOURCE_DIR_GLEWSRC=/path/to/glew-2.1.0 for offline builds.
    FetchContent_Declare(glewsrc
        URL https://github.com/nigels-com/glew/releases/download/glew-2.1.0/glew-2.1.0.tgz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SOURCE_SUBDIR none
    )
    FetchContent_MakeAvailable(glewsrc)
endif()

# ---------------------------------------------------------------------------
# libwebp (decoder only): WebP pictures on every system version
# Override with -DFETCHCONTENT_SOURCE_DIR_WEBP=/path/to/libwebp for offline builds.
# ---------------------------------------------------------------------------
foreach(opt ANIM_UTILS CWEBP DWEBP GIF2WEBP IMG2WEBP VWEBP WEBPINFO LIBWEBPMUX WEBPMUX EXTRAS)
    set(WEBP_BUILD_${opt} OFF CACHE BOOL "" FORCE)
endforeach()
if(APPLE)
    # the SIMD checks look at one architecture only; universal builds use the plain C code
    set(WEBP_ENABLE_SIMD OFF CACHE BOOL "" FORCE)
endif()
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(webp
    GIT_REPOSITORY https://github.com/webmproject/libwebp.git
    GIT_TAG v1.5.0
    GIT_SHALLOW TRUE
)
FetchContent_GetProperties(webp)
if(NOT webp_POPULATED)
    FetchContent_MakeAvailable(webp)
endif()

# ---------------------------------------------------------------------------
# The panel (web page), embedded in the plugin
# ---------------------------------------------------------------------------
set(SSA_WEB_CPP ${CMAKE_CURRENT_BINARY_DIR}/WebAssets.cpp)
add_custom_command(
    OUTPUT ${SSA_WEB_CPP}
    COMMAND ${CMAKE_COMMAND} -DOUT=${SSA_WEB_CPP}
            "-DINPUTS=PanelHtml=${CMAKE_CURRENT_SOURCE_DIR}/web/panel.html"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedFiles.cmake
    DEPENDS web/panel.html cmake/EmbedFiles.cmake
    COMMENT "Embedding the panel"
    VERBATIM
)

# ---------------------------------------------------------------------------
# Core (no OpenGL): lists, timing, decoders, audio, panel server, MP4 export
# ---------------------------------------------------------------------------
add_library(ssa_core STATIC
    src/Show.cpp
    src/Timeline.cpp
    src/MediaCommon.cpp
    src/Audio.cpp
    src/ChildProcess.cpp
    src/Convert.cpp
    src/Server.cpp
    src/Platform.cpp
    src/StbImpl.cpp
    ${SSA_WEB_CPP}
)
if(WIN32)
    target_sources(ssa_core PRIVATE src/MediaWin.cpp)
elseif(APPLE)
    target_sources(ssa_core PRIVATE src/MediaMac.mm)
    set_source_files_properties(src/MediaMac.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
else()
    target_sources(ssa_core PRIVATE src/MediaNone.cpp)
endif()
target_include_directories(ssa_core PUBLIC src third_party third_party/stb ${webp_SOURCE_DIR}/src)
find_package(Threads REQUIRED)
target_link_libraries(ssa_core PUBLIC Threads::Threads webpdecoder)
if(WIN32)
    target_compile_definitions(ssa_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS _WIN32_WINNT=0x0A00 WINVER=0x0A00)
    target_link_libraries(ssa_core PUBLIC ws2_32 shell32 ole32 uuid mfuuid windowscodecs advapi32)
    if(MINGW AND CMAKE_HOST_UNIX)
        # The FFGL SDK includes <Windows.h>; MinGW headers on case-sensitive file systems are lowercase.
        file(WRITE ${CMAKE_BINARY_DIR}/compat/Windows.h "#include <windows.h>\n")
        target_include_directories(ssa_core PUBLIC ${CMAKE_BINARY_DIR}/compat)
    endif()
elseif(APPLE)
    foreach(fw Foundation AVFoundation AudioToolbox CoreGraphics CoreServices CoreMedia CoreVideo ImageIO CoreAudio AudioUnit)
        target_link_libraries(ssa_core PUBLIC "-framework ${fw}")
    endforeach()
else()
    target_link_libraries(ssa_core PUBLIC ${CMAKE_DL_LIBS} m)
endif()
if(MSVC)
    target_compile_options(ssa_core PUBLIC $<$<COMPILE_LANGUAGE:CXX>:/utf-8> /bigobj)
endif()

# ---------------------------------------------------------------------------
# Plugins: English and Portuguese builds of the same source
# ---------------------------------------------------------------------------
function(add_ssa_plugin target bundle_id lang_pt)
    add_library(${target} MODULE
        src/SlideshowArena.cpp
        src/SlideshowArena.h
        src/Shaders.h
        src/FontAtlas.cpp
        src/FontAtlas.h
        src/GLUtil.cpp
        src/GLUtil.h
        src/FallbackFont.h
        ${FFGL_LIB}/FFGLSDK.cpp
    )
    target_compile_definitions(${target} PRIVATE SSA_VERSION="${PROJECT_VERSION}")
    if(lang_pt)
        target_compile_definitions(${target} PRIVATE SSA_LANG_PT)
    endif()
    target_include_directories(${target} PRIVATE ${FFGL_LIB})
    target_link_libraries(${target} PRIVATE ssa_core)

    if(WIN32)
        set(GLEW_DIR ${ffgl_SOURCE_DIR}/deps/glew-2.1.0)
        target_include_directories(${target} PRIVATE ${GLEW_DIR}/include)
        target_compile_definitions(${target} PRIVATE GLEW_STATIC)
        if(MSVC)
            target_link_libraries(${target} PRIVATE ${GLEW_DIR}/lib/Release/x64/glew32s.lib opengl32)
            target_compile_options(${target} PRIVATE /W3 /MP)
        else()
            target_sources(${target} PRIVATE ${glewsrc_SOURCE_DIR}/src/glew.c)
            target_link_libraries(${target} PRIVATE opengl32)
            target_link_options(${target} PRIVATE -static -static-libgcc -static-libstdc++ -s)
        endif()
        set_target_properties(${target} PROPERTIES PREFIX "" SUFFIX ".dll")

    elseif(APPLE)
        target_link_libraries(${target} PRIVATE "-framework OpenGL" "-framework Cocoa")
        target_compile_definitions(${target} PRIVATE GL_SILENCE_DEPRECATION)
        set_target_properties(${target} PROPERTIES
            BUNDLE TRUE
            BUNDLE_EXTENSION bundle
            MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in
            MACOSX_BUNDLE_GUI_IDENTIFIER ${bundle_id}
            MACOSX_BUNDLE_BUNDLE_NAME ${target}
            MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
            MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
            XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER ${bundle_id}
        )

    else()
        # Linux: only used for compile checks and the offscreen test host; Resolume does not run on Linux.
        find_package(OpenGL REQUIRED)
        find_package(GLEW REQUIRED)
        target_link_libraries(${target} PRIVATE GLEW::GLEW OpenGL::GL)
        set_target_properties(${target} PROPERTIES PREFIX "")
    endif()
endfunction()

add_ssa_plugin(SlideshowArena com.tiagoventura.slideshowarena OFF)
add_ssa_plugin(SlideshowArena-PT com.tiagoventura.slideshowarena.pt ON)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
option(SSA_BUILD_TESTS "Build the tests and the offscreen FFGL test host" OFF)
if(SSA_BUILD_TESTS)
    add_executable(core_tests tests/core_tests.cpp)
    target_link_libraries(core_tests PRIVATE ssa_core)
    add_executable(media_tests tests/media_tests.cpp)
    target_link_libraries(media_tests PRIVATE ssa_core)
    add_executable(test_host tests/test_host.cpp)
    if(WIN32)
        # needs an OpenGL 4.1 driver, or Mesa's opengl32.dll next to test_host.exe
        target_compile_definitions(test_host PRIVATE GLEW_STATIC NOMINMAX)
        target_include_directories(test_host PRIVATE ${ffgl_SOURCE_DIR}/deps/glew-2.1.0/include)
        if(MSVC)
            target_link_libraries(test_host PRIVATE ${ffgl_SOURCE_DIR}/deps/glew-2.1.0/lib/Release/x64/glew32s.lib opengl32 gdi32 user32)
            target_compile_options(test_host PRIVATE /utf-8)
        else()
            target_sources(test_host PRIVATE ${glewsrc_SOURCE_DIR}/src/glew.c)
            target_link_libraries(test_host PRIVATE opengl32 gdi32 user32)
        endif()
    elseif(APPLE)
        target_link_libraries(test_host PRIVATE "-framework OpenGL")
    else()
        find_package(OpenGL REQUIRED COMPONENTS OpenGL EGL)
        target_link_libraries(test_host PRIVATE GLEW::GLEW OpenGL::OpenGL OpenGL::EGL ${CMAKE_DL_LIBS} Threads::Threads)
    endif()
endif()
