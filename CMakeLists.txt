cmake_minimum_required(VERSION 3.16)
project(ftlpsp C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

add_compile_options(-Wall -Wextra
  $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions>
  $<$<COMPILE_LANGUAGE:CXX>:-fno-rtti>)

set(GAME_SRC
  src/main.cpp
  src/core/pak.cpp
  src/core/sha256.cpp
  src/core/owner.cpp
  src/core/xml.cpp
  src/core/memstat.cpp
  src/core/str.cpp
  src/gfx/debug_text.cpp
  src/gfx/texture.cpp
  src/gfx/texture_cache.cpp
  src/gfx/font.cpp
  src/data/achievements.cpp
  src/data/anims.cpp
  src/data/blueprints.cpp
  src/data/events.cpp
  src/data/names.cpp
  src/data/ship_layout.cpp
  src/data/text_db.cpp
  src/game/achievements.cpp
  src/game/battle.cpp
  src/game/enemy_gen.cpp
  src/game/profile.cpp
  src/game/run.cpp
  src/game/sector_tree.cpp
  src/game/ship_state.cpp
  src/game/ship_view.cpp
  src/ui/hybrid_input.cpp
  src/ui/settings.cpp
  src/ui/power_hud.cpp
  src/ui/run_ui.cpp
  src/ui/store_ui.cpp
  src/ui/ship_screen.cpp
  src/ui/credits.cpp
  src/ui/item_info.cpp
  src/ui/skin.cpp
  src/ui/gameover_ui.cpp
  src/ui/score_ui.cpp
  src/ui/hangar.cpp
  src/gfx/button_icons.cpp
  src/audio/audio.cpp
)
# src/third_party/stb_vorbis.c is used only by the converter's audio helper (tools/native).

if(PSP)
  add_executable(ftlpsp ${GAME_SRC} src/platform/psp/platform_psp.cpp)
  target_include_directories(ftlpsp PRIVATE src)
  # RAM test builds: -DFTLPSP_HEAP_LIMIT_KB=16384 leaves only that much heap (PSP-1000 simulation).
  set(FTLPSP_HEAP_LIMIT_KB 0 CACHE STRING "Cap the heap to this many KB (0 = all)")
  target_compile_definitions(ftlpsp PRIVATE FTLPSP_HEAP_LIMIT_KB=${FTLPSP_HEAP_LIMIT_KB})
  # FPU traps (crash on divide-by-zero / invalid op, no log): on for test builds, off for Release.
  if(CMAKE_BUILD_TYPE MATCHES "^(Release|MinSizeRel)$")
    set(_fpu_default OFF)
  else()
    set(_fpu_default ON)
  endif()
  option(FTLPSP_FPU_TRAPS "Keep PSP FPU exception traps enabled (default: off in Release builds)" ${_fpu_default})
  target_compile_definitions(ftlpsp PRIVATE FTLPSP_FPU_TRAPS=$<BOOL:${FTLPSP_FPU_TRAPS}>)
  target_link_libraries(ftlpsp PRIVATE pspgu pspge pspdisplay pspctrl psprtc pspaudio psputility psppower pspdebug pspsdk z)
  # XMB art: made locally by tools/pbp_art.py into local/ (gitignored, never committed).
  set(PBP_ART "")
  if(EXISTS "${CMAKE_SOURCE_DIR}/local/ICON0.PNG")
    list(APPEND PBP_ART ICON_PATH "${CMAKE_SOURCE_DIR}/local/ICON0.PNG")
  endif()
  if(EXISTS "${CMAKE_SOURCE_DIR}/local/PIC1.PNG")
    list(APPEND PBP_ART BACKGROUND_PATH "${CMAKE_SOURCE_DIR}/local/PIC1.PNG")
  endif()
  if(EXISTS "${CMAKE_SOURCE_DIR}/local/SND0.AT3")
    list(APPEND PBP_ART MUSIC_PATH "${CMAKE_SOURCE_DIR}/local/SND0.AT3")
  endif()
  create_pbp_file(
    TARGET ftlpsp
    TITLE "FTL: Faster Than Light"
    VERSION 00.02
    ${PBP_ART}
    # Relocatable PRX: a static ELF must load at 0x08804000 and failed to boot on a PSP-2000
    # (ARK-5 cIPL, 6.61). MEMSIZE 1 asks for the full user memory (pspdev default is 2).
    MEMSIZE 1
    BUILD_PRX
  )
else()
  find_package(SDL2 REQUIRED)
  find_package(ZLIB REQUIRED)
  add_executable(ftlpsp_desktop ${GAME_SRC} src/platform/sdl/platform_sdl.cpp)
  target_include_directories(ftlpsp_desktop PRIVATE src)
  target_compile_definitions(ftlpsp_desktop PRIVATE FTLPSP_DESKTOP)  # enables FTLPSP_SKIP_OWNER_CHECK
  target_link_libraries(ftlpsp_desktop PRIVATE SDL2::SDL2 ZLIB::ZLIB)

  option(FTLPSP_ASAN "Enable AddressSanitizer/UBSan on desktop" ON)
  if(FTLPSP_ASAN)
    target_compile_options(ftlpsp_desktop PRIVATE -fsanitize=address,undefined)
    target_link_options(ftlpsp_desktop PRIVATE -fsanitize=address,undefined)
  endif()

  enable_testing()
  add_executable(unit_tests tests/test_main.cpp tests/test_audio_clock.cpp tests/test_sim.cpp tests/test_crew.cpp src/core/xml.cpp src/core/str.cpp src/core/pak.cpp src/core/sha256.cpp src/core/owner.cpp tests/test_owner.cpp
    tests/test_combat.cpp tests/test_run.cpp tests/test_run_fixes.cpp tests/test_ship_screen.cpp tests/test_progression.cpp tests/test_score.cpp tests/test_sector_tree.cpp tests/test_advanced.cpp src/game/ship_state.cpp src/game/battle.cpp src/game/enemy_gen.cpp
    src/game/run.cpp src/game/sector_tree.cpp src/data/events.cpp src/data/text_db.cpp src/data/names.cpp
    src/data/ship_layout.cpp src/data/blueprints.cpp tests/test_platform_stub.cpp
    tests/test_meta.cpp src/game/profile.cpp src/game/achievements.cpp src/data/achievements.cpp
    src/ui/hybrid_input.cpp)
  target_include_directories(unit_tests PRIVATE src)
  target_link_libraries(unit_tests PRIVATE ZLIB::ZLIB)
  target_compile_options(unit_tests PRIVATE -fsanitize=address,undefined)
  target_link_options(unit_tests PRIVATE -fsanitize=address,undefined)
  add_test(NAME unit_tests COMMAND unit_tests)

  set(FTLPSP_PYTHON "${CMAKE_SOURCE_DIR}/bin/python" CACHE FILEPATH "Python (venv) for tool tests")
  if(EXISTS "${FTLPSP_PYTHON}")
    add_test(NAME converter_tests COMMAND "${FTLPSP_PYTHON}" -I "${CMAKE_SOURCE_DIR}/tests/test_img.py")
    add_test(NAME converter_owner_tests COMMAND "${FTLPSP_PYTHON}" -I "${CMAKE_SOURCE_DIR}/tests/test_owner.py")
    add_test(NAME converter_audio_tests COMMAND "${FTLPSP_PYTHON}" -I "${CMAKE_SOURCE_DIR}/tests/test_audio.py")
    add_test(NAME converter_e2e_tests COMMAND "${FTLPSP_PYTHON}" -I "${CMAKE_SOURCE_DIR}/tests/test_convert.py")
    add_test(NAME converter_mod_tests COMMAND "${FTLPSP_PYTHON}" -I "${CMAKE_SOURCE_DIR}/tests/test_mods.py")
    add_test(NAME converter_ui_text_tests COMMAND "${FTLPSP_PYTHON}" -I "${CMAKE_SOURCE_DIR}/tests/test_ui_text.py")
  endif()
endif()
