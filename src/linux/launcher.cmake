# the launcher on Linux, and what both programs have beside them; included by the root CMakeLists.txt
add_executable(GettingUpLauncher src/launcher/main.cpp src/launcher/songs.cpp src/common/keys.cpp ${SDK}/runtime/kernel/disc.cpp
    ${SDK}/runtime/kernel/crypto.cpp ${SDK}/linux/src/win32.cpp ${XBE_LINUX_UI} ${XBE_IMGUI_CORE})
target_include_directories(GettingUpLauncher SYSTEM PRIVATE ${SDK}/linux/include ${imgui_SOURCE_DIR})
target_include_directories(GettingUpLauncher PRIVATE ${SDK}/runtime ${SDK}/linux/src src)
target_link_libraries(GettingUpLauncher PRIVATE tomlplusplus::tomlplusplus SDL3::SDL3-static)

add_custom_command(TARGET GettingUp POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/prompts $<TARGET_FILE_DIR:GettingUp>/prompts
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/linux/fonts $<TARGET_FILE_DIR:GettingUp>/fonts
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_CURRENT_SOURCE_DIR}/linux/gettingup.png $<TARGET_FILE_DIR:GettingUp>)
