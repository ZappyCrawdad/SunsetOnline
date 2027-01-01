cmake_minimum_required(VERSION 3.20)
project(SunsetOnline VERSION 0.99.15 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
  add_compile_options(/W4 /permissive- /utf-8)
  # Runtime estático: el jugador no necesita instalar el "Visual C++ Redistributable".
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
  add_compile_options(-Wall -Wextra)
  add_link_options(-static -static-libgcc -static-libstdc++ $<$<CONFIG:Release>:-s>)
endif()

# El mod: toda la lógica vive aquí.
add_library(SunsetOnline SHARED
  src/mod/dllmain.cpp
  src/core/log.cpp
  src/core/config.cpp
  src/core/memory.cpp
  src/core/crash.cpp
  src/core/instance.cpp
  src/core/import_hook.cpp
  src/core/call_hook.cpp
  src/core/byte_patch.cpp
  src/mod/game_fixes.cpp
  src/mod/hang_watcher.cpp
  src/mod/ui_watcher.cpp
  src/core/winsock_spy.cpp
  src/game/game_info.cpp
  src/mod/net_watcher.cpp
  src/mod/lan_experiment.cpp
  src/mod/lan_host.cpp
  src/mod/lan_role.cpp
  src/mod/chaos_squad.cpp
  src/game/missions.cpp
  src/game/save_file.cpp
  src/game/save_folder.cpp
  src/mod/actor_pool.cpp
  src/mod/zone_keeper.cpp
  src/mod/bigger_tables.cpp
  src/mod/black_screen.cpp
  src/mod/challenge_loading.cpp
  src/mod/challenge_players.cpp
  src/mod/cinematic_sync.cpp
  src/mod/cinematic_watch.cpp
  src/mod/leave_watch.cpp
  src/mod/message_queues.cpp
  src/mod/frame_events.cpp
  src/mod/guest_exit.cpp
  src/mod/city_sync.cpp
  src/mod/guest_world.cpp
  src/mod/player_map.cpp
  src/mod/mission_rescue.cpp
  src/mod/people_watch.cpp
  src/mod/wardrobe_watch.cpp
  src/mod/scene_cast.cpp
  src/mod/hero_look.cpp
  src/mod/code_gate.cpp
  src/mod/mission_watcher.cpp
  src/mod/mission_world.cpp
  src/mod/player_guard.cpp
  src/mod/campaign_guard.cpp
  src/mod/chaos_lobby.cpp
  src/mod/lobby_keys.cpp
  src/mod/chaos_session.cpp
  src/mod/mode_switch.cpp
  src/mod/mission_start_guard.cpp
  src/mod/fast_travel.cpp
  src/mod/loot_watcher.cpp
  src/mod/title_menu.cpp
  src/mod/menu_files.cpp
  src/mod/chaos_tab.cpp
  src/mod/chaos_background.cpp
  src/mod/mission_limits.cpp
  src/mod/own_pace.cpp
  src/mod/scene_bystander.cpp
  src/mod/player_freedom.cpp
  src/mod/player_notices.cpp
  src/mod/guest_missions.cpp
  src/mod/world_reload.cpp
  src/core/screen_light.cpp
  src/mod/return_place.cpp
  src/mod/hud_notice.cpp
  src/mod/direct_join.cpp
  src/mod/group_wait.cpp
  src/mod/respawn.cpp
  src/mod/scene_voices.cpp
  src/mod/fall_rescue.cpp
  src/mod/solo_rules.cpp
  src/game/flash_file.cpp
  src/game/pause_menu_patch.cpp
  src/game/riot_menu_patch.cpp
  src/game/player_icons_patch.cpp
  src/mod/menu_texts.cpp
  src/mod/player_identity.cpp
  src/game/steam.cpp
  src/game/steam_lobby_api.cpp
  src/mod/steam_lobby.cpp
  src/mod/steam_tunnel.cpp
  src/game/ui_file.cpp
  src/mod/room_finder.cpp
  src/mod/own_saves.cpp
  src/mod/save_keeper.cpp
  src/mod/session_saver.cpp
  src/mod/session_saves.cpp
)
target_include_directories(SunsetOnline PRIVATE src)
target_compile_definitions(SunsetOnline PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
  SUNSETONLINE_VERSION="${PROJECT_VERSION}"
)
target_link_libraries(SunsetOnline PRIVATE dbghelp shell32 ws2_32)
set_target_properties(SunsetOnline PROPERTIES PREFIX "")

# El cargador: se hace pasar por XInput9_1_0.dll para que el juego lo cargue solo.
add_library(XInputProxy SHARED
  src/loader/xinput_proxy.cpp
  src/loader/xinput_proxy.def
)
target_compile_definitions(XInputProxy PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN)
set_target_properties(XInputProxy PROPERTIES OUTPUT_NAME "XInput9_1_0" PREFIX "")
