cmake_minimum_required(VERSION 3.21)
project(OcarinaCoopModLoader LANGUAGES C CXX ASM_MASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_library(miniz STATIC
    third_party/miniz/miniz.c
    third_party/miniz/miniz_tdef.c
    third_party/miniz/miniz_tinfl.c
    third_party/miniz/miniz_zip.c
)
target_include_directories(miniz PUBLIC third_party/miniz)
target_compile_definitions(miniz PRIVATE MINIZ_NO_ZLIB_COMPATIBLE_NAMES)

add_library(oot_server_lib STATIC
    src/net/oot_server/ByteStream.cpp
    src/net/oot_server/ClientConnection.cpp
    src/net/oot_server/OOTServer.cpp
    src/net/oot_server/Party.cpp
    src/net/oot_server/Room.cpp
    src/net/oot_server/Scene.cpp
    src/net/oot_server/WorldActor.cpp
    src/net/oot_server/sox.cpp
    src/net/oot_server/Scenes/JabuScene.cpp
    src/net/oot_server/Scenes/KakarikoRoom.cpp
    src/net/oot_server/Scenes/KakarikoScene.cpp
    src/net/oot_server/Scenes/RutoWorldActor.cpp
)
target_include_directories(oot_server_lib PUBLIC src/net/oot_server)
target_compile_definitions(oot_server_lib PRIVATE
    _WINSOCKAPI_
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)
target_link_libraries(oot_server_lib PUBLIC ws2_32)

add_library(70_OcarinaCoop SHARED
    src/plugin_main.cpp
    src/core/logger.cpp
    src/core/hook_engine.cpp
    src/net/embedded_server.cpp
    src/net/steam_relay.cpp
    src/skins/skin_manager.cpp
    src/skins/skin_pack.cpp
    src/skins/skin_preview.cpp
    src/skins/model_preview/mesh.cpp
    src/skins/model_preview/texture.cpp
    src/skins/model_preview/view.cpp
    src/coop/coop_bridge.cpp
    src/coop/audio_notes_thunk.asm
    src/coop/enemy_harness.cpp
    src/ui/coop_menu.cpp
    src/ui/notifications.cpp
)

target_include_directories(70_OcarinaCoop PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_BINARY_DIR}/zo_prelink
)

target_compile_definitions(70_OcarinaCoop PRIVATE
    _WINSOCKAPI_
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)

target_link_libraries(70_OcarinaCoop PRIVATE
    miniz
    oot_server_lib
    ws2_32
    shell32
)

set_target_properties(70_OcarinaCoop PROPERTIES
    PREFIX ""
    OUTPUT_NAME "70_OcarinaCoop"
)

add_executable(coop_tests
    tests/coop_tests.cpp
    src/core/logger.cpp
    src/core/hook_engine.cpp
    src/net/embedded_server.cpp
    src/skins/skin_manager.cpp
    src/skins/skin_pack.cpp
    src/skins/model_preview/mesh.cpp
    src/skins/model_preview/texture.cpp
    src/skins/model_preview/view.cpp
    src/coop/coop_bridge.cpp
    src/coop/audio_notes_thunk.asm
    src/coop/enemy_harness.cpp
    src/ui/notifications.cpp
)

target_include_directories(coop_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_BINARY_DIR}/zo_prelink
)

target_compile_definitions(coop_tests PRIVATE
    _WINSOCKAPI_
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)

target_link_libraries(coop_tests PRIVATE
    miniz
    oot_server_lib
    ws2_32
)

set_source_files_properties(src/ui/coop_menu.cpp PROPERTIES COMPILE_OPTIONS /utf-8)

add_executable(zo_net_tests
    tests/zo_net_tests.cpp
    src/zo/ZNetworking.cpp
    src/zo/ByteStream.cpp
    src/zo/sox.cpp
)
target_include_directories(zo_net_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/zo)
target_compile_definitions(zo_net_tests PRIVATE _WINSOCKAPI_ NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_link_libraries(zo_net_tests PRIVATE ws2_32)
