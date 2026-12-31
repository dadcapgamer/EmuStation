# EmuStation - a libretro frontend for the PlayStation Vita.
#
#   Vita:     cmake -S . -B build-vita -DCMAKE_BUILD_TYPE=Release   (needs $VITASDK)
#   Desktop:  cmake -S . -B build -DEMUSTATION_DESKTOP=ON && cmake --build build
#
# The desktop build exists for fast UI iteration and for testing the runner against desktop
# libretro cores (.dylib/.so). It is not a shipping target.
cmake_minimum_required(VERSION 3.16)

option(EMUSTATION_DESKTOP "Build the desktop (SDL2) version instead of the Vita VPK" OFF)

if(NOT EMUSTATION_DESKTOP AND NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
  else()
    message(FATAL_ERROR "Set VITASDK, or configure with -DEMUSTATION_DESKTOP=ON for the desktop build.")
  endif()
endif()

project(emustation C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)

# One version for the whole app: the About screen, the log and the Vita's param.sfo (##.##).
set(APP_VERSION 0.9.5)
set(VITA_VERSION  "00.95")
add_compile_definitions(EMUSTATION_VERSION="${APP_VERSION}")

set(COMMON_SRC
  src/common/util.c src/common/ini.c src/common/paths.c src/common/systems.c
  src/common/settings.c src/common/library.c src/common/launch.c)
# Both processes draw with Astro (../astro), the shared design system for these Vita apps.
set(SHARED_SRC src/shared/menu.c src/shared/prefs.c src/shared/game_art.c src/shared/splash.c)
set(FRONTEND_SRC
  src/frontend/main.c src/frontend/covers.c src/frontend/screen_home.c
  src/frontend/screen_games.c src/frontend/screen_settings.c src/frontend/screen_picker.c ${SHARED_SRC})

set(ASTRO_DESKTOP ${EMUSTATION_DESKTOP} CACHE BOOL "" FORCE)
set(ASTRO_GALLERY OFF CACHE BOOL "" FORCE)
set(ASTRO_DIR ${CMAKE_SOURCE_DIR}/../astro CACHE PATH "Astro checkout")
set(RUNNER_SRC
  src/runner/runner_main.c src/runner/core.c src/runner/video.c src/runner/audio.c
  src/runner/input.c src/runner/states.c src/runner/quickmenu.c src/runner/vita_compat.c src/runner/vfs.c src/runner/emu_thread.c src/runner/rewind.c ${SHARED_SRC})

include_directories(third_party/libretro third_party/stb)
add_subdirectory(${ASTRO_DIR} astro)
# media-common (../media-common, shared with Mixtape and Cutscene): its folder browser is the ROM
# folder picker. Only the browser's objects are linked (mc_ui, mc_files).
set(MEDIA_COMMON_DIR ${CMAKE_SOURCE_DIR}/../media-common CACHE PATH "media-common checkout")
include(${MEDIA_COMMON_DIR}/media_common.cmake)

if(EMUSTATION_DESKTOP)
  # ---------------------------------------------------------------- desktop
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2 SDL2_ttf)
  add_compile_options(-Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -g)

  add_library(emustation_base STATIC ${COMMON_SRC} src/platform/platform_sdl.c)
  target_link_libraries(emustation_base PUBLIC PkgConfig::SDL2 m)
  add_executable(emustation ${FRONTEND_SRC})
  target_link_libraries(emustation emustation_base media_common astro)
  # build/assets mirrors the VPK: Astro's fonts and icons, EmuStation's logos and palette
  file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/assets)
  foreach(pair "${ASTRO_DIR}/assets/fonts;fonts" "${ASTRO_DIR}/assets/icons;icons"
               "${CMAKE_SOURCE_DIR}/assets/logos;logos" "${CMAKE_SOURCE_DIR}/assets/theme.md;theme.md")
    list(GET pair 0 src)
    list(GET pair 1 dst)
    if(NOT EXISTS ${CMAKE_BINARY_DIR}/assets/${dst})
      file(CREATE_LINK ${src} ${CMAKE_BINARY_DIR}/assets/${dst} SYMBOLIC)
    endif()
  endforeach()

  add_executable(emustation_runner ${RUNNER_SRC})
  target_compile_definitions(emustation_runner PRIVATE EMUSTATION_RUNNER=1)
  target_link_libraries(emustation_runner emustation_base astro ${CMAKE_DL_LIBS})

  # Tiny libretro core used to test the runner without real games.
  add_library(testcore_libretro SHARED tools/testcore/testcore.c)
  set_target_properties(testcore_libretro PROPERTIES PREFIX "" LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/cores)
  return()
endif()

# -------------------------------------------------------------------- Vita
include("${VITASDK}/share/vita.cmake" REQUIRED)

set(VITA_APP_NAME "EmuStation")
set(VITA_TITLEID  "EMUS00001")
# 365 MiB MAIN budget for cores (gpSP's translation cache, big ROMs). Read at install time.
set(VITA_MKSFOEX_FLAGS "${VITA_MKSFOEX_FLAGS} -d ATTRIBUTE2=12")

set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -std=gnu11 -Wall -fsigned-char -Wno-unused-parameter -Wno-format-truncation")
set(CMAKE_C_FLAGS_RELEASE "-O2 -DNDEBUG")
# vita-elf-create appends ~3.4 KiB of SCE module data to the code segment and fails with
# "segment 1 overlaps" when the 64 KiB-aligned data segment starts too close. The SDK linker
# script reserves extra room when __sce_headroom is defined.
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,--defsym,__sce_headroom=0x2000")

set(VITA_STUBS
  SDL2_ttf freetype harfbuzz png bz2 z
  SDL2 SceDisplay_stub SceCtrl_stub SceTouch_stub SceMotion_stub SceAudio_stub SceAudioIn_stub
  SceGxm_stub SceSysmodule_stub ScePower_stub SceAppUtil_stub SceAppMgr_stub SceCommonDialog_stub
  SceRtc_stub SceHid_stub SceIme_stub SceIofilemgr_stub SceProcessmgr_stub SceKernelDmacMgr_stub
  m stdc++ -pthread)

add_library(emustation_base STATIC ${COMMON_SRC} src/platform/platform_vita.c)
target_include_directories(emustation_base PUBLIC $ENV{VITASDK}/arm-vita-eabi/include/SDL2)
target_link_libraries(emustation_base PUBLIC ${VITA_STUBS})   # launch.c needs SceAppMgr wherever it lands
# ---- frontend: eboot.bin
add_executable(emustation ${FRONTEND_SRC})
target_link_libraries(emustation emustation_base media_common astro ${VITA_STUBS})
vita_create_self(eboot.bin emustation UNSAFE)

# ---- one runner per core: cores/<core>.self
# Each core is built as a static libretro library by cores/cores.cmake (platform=vita) and linked
# against the same runner sources. EMUSTATION_CORES selects which ones to build.
include(cores/cores.cmake)

set(VPK_FILES)
# Astro's fonts and icons, and EmuStation's palette (assets/theme.md)
set(ASTRO_FILES)
astro_add_assets(ASTRO_FILES)
astro_add_cjk_fonts(ASTRO_FILES)   # game names come from file names, in any language
list(APPEND ASTRO_FILES ${CMAKE_SOURCE_DIR}/assets/theme.md assets/theme.md)
list(LENGTH ASTRO_FILES nastro)
while(nastro GREATER 1)
  list(GET ASTRO_FILES 0 src)
  list(GET ASTRO_FILES 1 dst)
  list(REMOVE_AT ASTRO_FILES 0 1)
  list(APPEND VPK_FILES FILE ${src} ${dst})
  list(LENGTH ASTRO_FILES nastro)
endwhile()
# Monochrome system logos (HVR88/Monochrome-Gaming-Logos), white on transparent.
file(GLOB LOGO_PNGS RELATIVE ${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/assets/logos/*.png ${CMAKE_SOURCE_DIR}/assets/logos/*.svg)
foreach(logo ${LOGO_PNGS})
  list(APPEND VPK_FILES FILE ${CMAKE_SOURCE_DIR}/${logo} ${logo})
endforeach()
foreach(core ${EMUSTATION_CORES})
  add_executable(runner_${core} ${RUNNER_SRC} src/platform/platform_vita.c)
  target_compile_definitions(runner_${core} PRIVATE EMUSTATION_RUNNER=1 EMUSTATION_STATIC_CORE=1
                                                     EMUSTATION_CORE_ID="${core}")
  target_link_libraries(runner_${core} emustation_base astro core_${core} retro_common ${VITA_STUBS})
  add_dependencies(runner_${core} build_${core})
  vita_create_self(${core}.self runner_${core} UNSAFE)
  list(APPEND VPK_FILES FILE ${CMAKE_BINARY_DIR}/${core}.self ${core}_libretro.self)  # app0: root, see launch.c
  # each core's own licence text ships beside it, as licenses/<core>.txt (see cores.cmake)
  if(DEFINED CORE_${core}_LICENSE)
    set(lic ${CMAKE_BINARY_DIR}/licenses/${core}.txt)
    add_custom_command(OUTPUT ${lic}
      COMMAND ${CMAKE_COMMAND} -E copy ${EMUSTATION_CORE_SRC_ROOT}/${core}/${CORE_${core}_LICENSE} ${lic}
      DEPENDS build_${core} VERBATIM)
    list(APPEND VPK_FILES FILE ${lic} licenses/${core}.txt)
  else()
    message(FATAL_ERROR "Core '${core}' has no CORE_${core}_LICENSE in cores/cores.cmake.")
  endif()
endforeach()
list(APPEND VPK_FILES FILE ${CMAKE_SOURCE_DIR}/LICENSE LICENSE.txt
                      FILE ${CMAKE_SOURCE_DIR}/THIRD_PARTY_NOTICES.md THIRD_PARTY_NOTICES.md)

# astro_create_vpk: like vita_create_vpk, but safe for the space in "VITA PROJECTS"
set(VPK_PAIRS
  ${CMAKE_SOURCE_DIR}/sce_sys/icon0.png sce_sys/icon0.png
  ${CMAKE_SOURCE_DIR}/sce_sys/livearea/contents/bg.png sce_sys/livearea/contents/bg.png
  ${CMAKE_SOURCE_DIR}/sce_sys/livearea/contents/startup.png sce_sys/livearea/contents/startup.png
  ${CMAKE_SOURCE_DIR}/sce_sys/livearea/contents/template.xml sce_sys/livearea/contents/template.xml)
list(REMOVE_ITEM VPK_FILES FILE)
list(APPEND VPK_PAIRS ${VPK_FILES})
astro_create_vpk(EmuStation.vpk ${VITA_TITLEID} ${VITA_APP_NAME} ${VITA_VERSION} eboot.bin ${VPK_PAIRS})
foreach(core ${EMUSTATION_CORES})
  add_dependencies(EmuStation.vpk-vpk ${core}.self-self)
endforeach()
