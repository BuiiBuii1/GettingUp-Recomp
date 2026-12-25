# Marc Ecko's Getting Up (original Xbox), statically recompiled

cmake_minimum_required(VERSION 3.25)
project(gettingup LANGUAGES C CXX)
if(WIN32)
    enable_language(RC)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# the SDK: sdk/ here, two folders up inside the SDK's templates, a checkout beside this repository, else downloaded
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/sdk/cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/sdk)
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/../..)
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../XboxXBE-Recomp/cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/../XboxXBE-Recomp)
else()
    include(FetchContent)
    FetchContent_Declare(xbe_sdk GIT_REPOSITORY https://github.com/TGP482/XboxXBE-Recomp.git GIT_TAG main)
    FetchContent_MakeAvailable(xbe_sdk)
    set(SDK ${xbe_sdk_SOURCE_DIR})
endif()
include(${SDK}/cmake/XbeRecomp.cmake)

file(GLOB XBE_HOST_SOURCES CONFIGURE_DEPENDS src/*/*.cpp)
list(FILTER XBE_HOST_SOURCES EXCLUDE REGEX "/src/(game|launcher|linux)/")

# partitions as xbe_symbols wrote them into config/game.toml
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS config/game.toml)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/config/game.toml)
    file(STRINGS config/game.toml GAME_PARTITIONS REGEX "^partitions *=")
    string(REGEX MATCH "[0-9]+" GAME_PARTITIONS "${GAME_PARTITIONS}")
endif()
# no config yet: build.bat writes it with xbe_symbols, the change reconfigures
if(NOT GAME_PARTITIONS)
    set(GAME_PARTITIONS 8)
endif()

# target name = GAME_EXE in build.bat, xbe = GAME_XBE
add_xbe_image(GettingUp default.xbe game.toml ${GAME_PARTITIONS} game)

# settings launcher, beside the game
if(NOT WIN32)
    include(src/linux/launcher.cmake)
    return()
endif()
set(XBE_IMGUI_CORE ${XBE_IMGUI_SOURCES})
list(FILTER XBE_IMGUI_CORE EXCLUDE REGEX "imgui_impl_(dx12|vulkan)")
add_executable(GettingUpLauncher WIN32 src/launcher/main.cpp src/launcher/songs.cpp src/common/keys.cpp src/launcher/app.rc ${SDK}/runtime/kernel/disc.cpp
    ${XBE_IMGUI_CORE})
target_sources(GettingUp PRIVATE src/launcher/app.rc)
target_link_libraries(GettingUp PRIVATE gdiplus)
target_include_directories(GettingUpLauncher SYSTEM PRIVATE ${imgui_SOURCE_DIR} ${sdl3_SOURCE_DIR}/include)
target_include_directories(GettingUpLauncher PRIVATE ${SDK}/runtime src)
target_compile_definitions(GettingUpLauncher PRIVATE UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS IMGUI_IMPL_WIN32_DISABLE_GAMEPAD)
target_link_libraries(GettingUpLauncher PRIVATE tomlplusplus::tomlplusplus SDL3::SDL3-static d3d11 dxgi d3dcompiler dwmapi
    advapi32 bcrypt windowscodecs runtimeobject oleaut32 ole32 shell32 user32 gdi32)
# Windows' music converter loads with the first song, so the launcher starts where it is missing
target_link_options(GettingUpLauncher PRIVATE -fuse-ld=lld "LINKER:/delayload:api-ms-win-core-winrt-l1-1-0.dll"
    "LINKER:/delayload:api-ms-win-core-winrt-error-l1-1-1.dll")
target_link_libraries(GettingUpLauncher PRIVATE delayimp)

# button prompt pictures, drawn by tools/make_prompts.ps1
add_custom_command(TARGET GettingUp POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_directory
    ${CMAKE_CURRENT_SOURCE_DIR}/prompts $<TARGET_FILE_DIR:GettingUp>/prompts)
