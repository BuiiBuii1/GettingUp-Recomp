# The SDK on Linux, included by cmake/XbeRecomp.cmake in place of its Windows part: the shared runtime with the files in
# linux/src for what is Windows' own, Vulkan alone, and SDL for the window, sound and controllers.
enable_language(ASM)
FetchContent_Declare(dxc
    URL https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.8.2505.1/linux_dxc_2025_07_14.x86_64.tar.gz
    URL_HASH SHA256=f2213da1fc99dc8778c8823078e16ba97c7f80f86a1d4520ab1adf4b462bc48c
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(zydis tomlplusplus imgui SDL3 vulkan_headers dxc)

# What the game needs to build its code on the player's PC (linux/src/game_code.cpp), beside the executables.
# XBE_PLAYER_LLVM: a folder with clang and lld that run on other distributions, as LLVM releases them; without one,
# links to this toolchain's.
set(XBE_COMPILER_DIR ${CMAKE_BINARY_DIR}/compiler)
file(MAKE_DIRECTORY ${XBE_COMPILER_DIR}/config ${XBE_COMPILER_DIR}/include/cpu ${XBE_COMPILER_DIR}/include/freestanding)
get_filename_component(XBE_LLVM_BIN ${CMAKE_CXX_COMPILER} REALPATH)
get_filename_component(XBE_LLVM_BIN ${XBE_LLVM_BIN} DIRECTORY)
if(XBE_PLAYER_LLVM)
    file(GLOB clang ${XBE_PLAYER_LLVM}/clang-[0-9]*)
    set(tools COMMAND ${CMAKE_COMMAND} -E copy_if_different ${clang} ${XBE_COMPILER_DIR}/clang
              COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XBE_PLAYER_LLVM}/lld ${XBE_COMPILER_DIR}/ld.lld)
else()
    set(tools COMMAND ${CMAKE_COMMAND} -E create_symlink ${XBE_LLVM_BIN}/clang ${XBE_COMPILER_DIR}/clang
              COMMAND ${CMAKE_COMMAND} -E create_symlink ${XBE_LLVM_BIN}/ld.lld ${XBE_COMPILER_DIR}/ld.lld)
endif()
file(GLOB XBE_GAME_CONFIGS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/config/*.toml)
file(GLOB XBE_FREESTANDING_HEADERS CONFIGURE_DEPENDS ${XBE_SDK_DIR}/runtime/cpu/freestanding/*)
file(GLOB XBE_LAYOUTS CONFIGURE_DEPENDS ${XBE_SDK_DIR}/xdk/*/layout.toml)
foreach(layout ${XBE_LAYOUTS})
    get_filename_component(build ${layout} DIRECTORY)
    get_filename_component(build ${build} NAME)
    file(MAKE_DIRECTORY ${XBE_COMPILER_DIR}/xdk/${build})
    list(APPEND tools COMMAND ${CMAKE_COMMAND} -E copy_if_different ${layout} ${XBE_COMPILER_DIR}/xdk/${build})
endforeach()
add_custom_target(compiler_files ALL
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XBE_SDK_DIR}/tools/LLVM-LICENSE.txt ${XBE_COMPILER_DIR}
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XBE_GAME_CONFIGS} ${XBE_COMPILER_DIR}/config
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XBE_SDK_DIR}/runtime/cpu/x86_ops.h ${XBE_SDK_DIR}/runtime/cpu/x86_context.h
            ${XBE_COMPILER_DIR}/include/cpu
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${XBE_FREESTANDING_HEADERS} ${XBE_COMPILER_DIR}/include/freestanding
    ${tools}
    VERBATIM)

# x86 to C++ recompiler, without a C++ library of its own to look for on the player's PC
file(GLOB XBE_RECOMP_SOURCES CONFIGURE_DEPENDS ${XBE_SDK_DIR}/tools/recomp/*.cpp)
add_executable(xbe_recomp ${XBE_RECOMP_SOURCES})
set_target_properties(xbe_recomp PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${XBE_COMPILER_DIR})
target_include_directories(xbe_recomp PRIVATE ${XBE_SDK_DIR}/runtime ${XBE_SDK_DIR}/tools/recomp)
target_link_libraries(xbe_recomp PRIVATE Zydis tomlplusplus::tomlplusplus -static-libstdc++ -static-libgcc)

set(XBE_IMGUI_CORE ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp)
set(XBE_LINUX_UI ${XBE_SDK_DIR}/linux/src/ui.cpp ${XBE_SDK_DIR}/linux/src/text.cpp ${XBE_SDK_DIR}/linux/src/png.cpp)

file(GLOB XBE_RUNTIME_SOURCES CONFIGURE_DEPENDS ${XBE_SDK_DIR}/runtime/*/*.cpp ${XBE_SDK_DIR}/linux/src/*.cpp)
list(FILTER XBE_RUNTIME_SOURCES EXCLUDE REGEX
     "/runtime/(app/(main|handover|splash|system_info|game_code)|audio/xaudio2|gpu/(d3d11|d3d12|spirv))\\.cpp$")
# DXC's headers have their own stand-ins for windows.h
set(XBE_DXC_SOURCE ${XBE_SDK_DIR}/linux/src/dxc.cpp)
list(REMOVE_ITEM XBE_RUNTIME_SOURCES ${XBE_DXC_SOURCE})
add_library(xbe_dxc STATIC ${XBE_DXC_SOURCE})
target_include_directories(xbe_dxc SYSTEM PRIVATE ${dxc_SOURCE_DIR}/include)

# add_xbe_image as on Windows: see cmake/XbeRecomp.cmake. The library's calls to what the executable overrides are looked
# up in the executable (<target>_overrides.txt); the executable's calls into the library go through stubs that
# cpu/dispatch.cpp fills once the library is loaded, since it is built after the executable.
function(add_xbe_image target xbe config partitions game_dir)
    set(GEN ${CMAKE_BINARY_DIR}/generated/${game_dir})
    set(assets ${CMAKE_CURRENT_SOURCE_DIR}/assets)
    if(XBE_ASSETS)
        set(assets ${XBE_ASSETS})
    endif()
    file(MAKE_DIRECTORY ${GEN})
    set(GEN_SOURCES ${GEN}/x86_func_mapping.cpp)
    math(EXPR last "${partitions} - 1")
    foreach(i RANGE ${last})
        list(APPEND GEN_SOURCES ${GEN}/x86_recomp.${i}.cpp)
    endforeach()
    file(GLOB configs CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/config/*.toml ${XBE_SDK_DIR}/xdk/*/*.toml)
    add_custom_command(
        OUTPUT ${GEN}/codegen.stamp
        BYPRODUCTS ${GEN_SOURCES} ${GEN}/x86_recomp_shared.h ${GEN}/image_symbols.h ${GEN}/hook_exports.h ${GEN}/exports.def
        COMMAND xbe_recomp ${CMAKE_CURRENT_SOURCE_DIR}/config/${config} ${assets}/${xbe} ${GEN} --xdk ${XBE_SDK_DIR}/xdk
        COMMAND ${CMAKE_COMMAND} -E touch ${GEN}/codegen.stamp
        DEPENDS xbe_recomp ${configs} ${assets}/${xbe}
        COMMENT "Recompiling ${xbe}"
        VERBATIM)
    add_custom_target(recompile_${target} DEPENDS ${GEN}/codegen.stamp)
    set_source_files_properties(${GEN_SOURCES} PROPERTIES GENERATED TRUE)
    file(GLOB GAME_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/${game_dir}/*.cpp)
    file(SHA1 ${assets}/${xbe} xbe_sha1)
    set(XBE_HASH ${CMAKE_CURRENT_BINARY_DIR}/${target}_xbe.cpp)
    file(CONFIGURE OUTPUT ${XBE_HASH} CONTENT [[extern const char kImageSha1[];
const char kImageSha1[] = "@xbe_sha1@";
]] @ONLY)

    set(host ${target}_host)
    add_library(${host} OBJECT ${XBE_RUNTIME_SOURCES} ${XBE_HOST_SOURCES} ${GAME_SOURCES} ${XBE_IMGUI_CORE}
        ${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp ${XBE_HASH})
    add_dependencies(${host} recompile_${target})
    target_include_directories(${host} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${XBE_SDK_DIR}/runtime ${XBE_SDK_DIR}/linux/src ${GEN})
    target_include_directories(${host} SYSTEM PRIVATE ${XBE_SDK_DIR}/linux/include ${imgui_SOURCE_DIR})
    target_compile_options(${host} PRIVATE -fno-strict-aliasing -fvisibility=hidden)
    target_compile_definitions(${host} PRIVATE IMGUI_IMPL_VULKAN_NO_PROTOTYPES)
    target_link_libraries(${host} PRIVATE tomlplusplus::tomlplusplus Vulkan::Headers SDL3::SDL3-static)

    set(CALLS ${CMAKE_CURRENT_BINARY_DIR}/${target}_calls.S)
    set(OVERRIDES ${XBE_COMPILER_DIR}/${target}_overrides.txt)
    file(GENERATE OUTPUT ${CALLS}.rsp CONTENT "$<JOIN:$<TARGET_OBJECTS:${host}>,\n>\n")
    add_custom_command(OUTPUT ${CALLS} ${OVERRIDES}
        COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM} -DEXPORTS=${GEN}/exports.def -DCALLS=${CALLS} -DOVERRIDES=${OVERRIDES}
                -DOBJECTS=${CALLS}.rsp -P ${XBE_SDK_DIR}/linux/game_calls.cmake
        DEPENDS ${host} $<TARGET_OBJECTS:${host}> ${XBE_SDK_DIR}/linux/game_calls.cmake
        VERBATIM COMMAND_EXPAND_LISTS)
    add_executable(${target} $<TARGET_OBJECTS:${host}> ${CALLS})
    add_dependencies(${target} compiler_files)
    target_link_libraries(${target} PRIVATE xbe_dxc Vulkan::Headers SDL3::SDL3-static dl pthread)
    # the library takes the runtime's functions and the C++ library from this executable
    target_link_options(${target} PRIVATE -fuse-ld=lld -rdynamic -Wl,--export-dynamic -g)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${dxc_SOURCE_DIR}/lib/libdxcompiler.so $<TARGET_FILE_DIR:${target}>)

    add_library(${target}_code SHARED ${GEN_SOURCES})
    set_target_properties(${target}_code PROPERTIES OUTPUT_NAME ${target} PREFIX "" CXX_EXTENSIONS OFF)
    add_dependencies(${target}_code recompile_${target} ${target})
    target_include_directories(${target}_code PRIVATE ${XBE_SDK_DIR}/runtime ${GEN})
    target_include_directories(${target}_code SYSTEM PRIVATE ${XBE_SDK_DIR}/runtime/cpu/freestanding)
    target_compile_definitions(${target}_code PRIVATE X86_GAME_CODE)
    target_compile_options(${target}_code PRIVATE -O2 -fno-strict-aliasing -nostdinc -nostdinc++ -w)
    target_link_options(${target}_code PRIVATE -fuse-ld=lld -nostdlib -Wl,--dynamic-list=${OVERRIDES})
    set_property(TARGET ${target}_code APPEND PROPERTY LINK_DEPENDS ${OVERRIDES})
    add_custom_command(TARGET ${target}_code POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E rm -f $<TARGET_FILE_DIR:${target}_code>/${target}_built.txt)
endfunction()
