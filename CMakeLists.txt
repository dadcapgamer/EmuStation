# Crescent - a libretro frontend for the PlayStation Vita.
#
#   Vita:     cmake -S . -B build-vita -DCMAKE_BUILD_TYPE=Release   (needs $VITASDK)
#   Desktop:  cmake -S . -B build -DCRESCENT_DESKTOP=ON && cmake --build build
#
# The desktop build exists for fast UI iteration and for testing the runner against desktop
# libretro cores (.dylib/.so). It is not a shipping target.
cmake_minimum_required(VERSION 3.16)

option(CRESCENT_DESKTOP "Build the desktop (SDL2) version instead of the Vita VPK" OFF)

if(NOT CRESCENT_DESKTOP AND NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
  else()
    message(FATAL_ERROR "Set VITASDK, or configure with -DCRESCENT_DESKTOP=ON for the desktop build.")
  endif()
endif()

project(crescent C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)

set(COMMON_SRC
  src/common/util.c src/common/ini.c src/common/paths.c src/common/systems.c
  src/common/settings.c src/common/library.c src/common/launch.c)
# The menus are built on Felt (../felt). The in-game runner still draws with the old Moonlight
# UI in src/ui until its quick menu moves over too.
set(UI_SRC src/ui/gfx.c src/ui/theme.c src/ui/art.c src/ui/ui.c src/ui/icons.c src/ui/ds.c)
set(FRONTEND_SRC
  src/frontend/main.c src/frontend/covers.c src/frontend/menu.c src/frontend/screen_home.c
  src/frontend/screen_games.c src/frontend/screen_settings.c)

set(FELT_DESKTOP ${CRESCENT_DESKTOP} CACHE BOOL "" FORCE)
set(FELT_GALLERY OFF CACHE BOOL "" FORCE)
set(FELT_DIR ${CMAKE_SOURCE_DIR}/../felt CACHE PATH "Felt checkout")
set(RUNNER_SRC
  src/runner/runner_main.c src/runner/core.c src/runner/video.c src/runner/audio.c
  src/runner/input.c src/runner/states.c src/runner/quickmenu.c src/runner/vita_compat.c)

include_directories(third_party/libretro third_party/stb)
add_subdirectory(${FELT_DIR} felt)

if(CRESCENT_DESKTOP)
  # ---------------------------------------------------------------- desktop
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2 SDL2_ttf)
  add_compile_options(-Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -g)

  add_library(crescent_base STATIC ${COMMON_SRC} src/platform/platform_sdl.c)
  target_link_libraries(crescent_base PUBLIC PkgConfig::SDL2 m)
  add_library(crescent_common STATIC ${UI_SRC})
  target_link_libraries(crescent_common PUBLIC crescent_base)

  add_executable(crescent ${FRONTEND_SRC})
  target_link_libraries(crescent crescent_base felt)
  # build/assets mirrors the VPK: Felt's fonts and icons, Crescent's logos and palette
  file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/assets)
  foreach(pair "${FELT_DIR}/assets/fonts;fonts" "${FELT_DIR}/assets/icons;icons"
               "${CMAKE_SOURCE_DIR}/assets/logos;logos" "${CMAKE_SOURCE_DIR}/assets/theme.md;theme.md")
    list(GET pair 0 src)
    list(GET pair 1 dst)
    if(NOT EXISTS ${CMAKE_BINARY_DIR}/assets/${dst})
      file(CREATE_LINK ${src} ${CMAKE_BINARY_DIR}/assets/${dst} SYMBOLIC)
    endif()
  endforeach()

  add_executable(crescent_runner ${RUNNER_SRC})
  target_compile_definitions(crescent_runner PRIVATE CRESCENT_RUNNER=1)
  target_link_libraries(crescent_runner crescent_common ${CMAKE_DL_LIBS})

  # Design-system specimen renderer (docs/DESIGN.md).
  add_executable(design_lab tools/design_lab/design_lab.c)
  target_link_libraries(design_lab crescent_common)

  # Tiny libretro core used to test the runner without real games.
  add_library(testcore_libretro SHARED tools/testcore/testcore.c)
  set_target_properties(testcore_libretro PROPERTIES PREFIX "" LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/cores)
  return()
endif()

# -------------------------------------------------------------------- Vita
include("${VITASDK}/share/vita.cmake" REQUIRED)

set(VITA_APP_NAME "Crescent")
set(VITA_TITLEID  "CRSC00001")
set(VITA_VERSION  "00.10")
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

add_library(crescent_base STATIC ${COMMON_SRC} src/platform/platform_vita.c)
target_include_directories(crescent_base PUBLIC $ENV{VITASDK}/arm-vita-eabi/include/SDL2)
target_link_libraries(crescent_base PUBLIC ${VITA_STUBS})   # launch.c needs SceAppMgr wherever it lands
add_library(crescent_common STATIC ${UI_SRC})
target_link_libraries(crescent_common PUBLIC crescent_base)

# ---- frontend: eboot.bin
add_executable(crescent ${FRONTEND_SRC})
target_link_libraries(crescent crescent_base felt ${VITA_STUBS})
vita_create_self(eboot.bin crescent)

# ---- one runner per core: cores/<core>.self
# Each core is built as a static libretro library by cores/cores.cmake (platform=vita) and linked
# against the same runner sources. CRESCENT_CORES selects which ones to build.
include(cores/cores.cmake)

set(VPK_FILES)
# Felt's fonts and icons, and Crescent's palette (assets/theme.md)
set(FELT_FILES)
felt_add_assets(FELT_FILES)
list(APPEND FELT_FILES ${CMAKE_SOURCE_DIR}/assets/theme.md assets/theme.md)
list(LENGTH FELT_FILES nfelt)
while(nfelt GREATER 1)
  list(GET FELT_FILES 0 src)
  list(GET FELT_FILES 1 dst)
  list(REMOVE_AT FELT_FILES 0 1)
  list(APPEND VPK_FILES FILE ${src} ${dst})
  list(LENGTH FELT_FILES nfelt)
endwhile()
# Monochrome system logos (HVR88/Monochrome-Gaming-Logos), white on transparent.
file(GLOB LOGO_PNGS RELATIVE ${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/assets/logos/*.png)
foreach(logo ${LOGO_PNGS})
  list(APPEND VPK_FILES FILE ${CMAKE_SOURCE_DIR}/${logo} ${logo})
endforeach()
foreach(core ${CRESCENT_CORES})
  add_executable(runner_${core} ${RUNNER_SRC} src/platform/platform_vita.c)
  target_compile_definitions(runner_${core} PRIVATE CRESCENT_RUNNER=1 CRESCENT_STATIC_CORE=1
                                                     CRESCENT_CORE_ID="${core}")
  target_link_libraries(runner_${core} crescent_common core_${core} retro_common ${VITA_STUBS})
  add_dependencies(runner_${core} build_${core})
  vita_create_self(${core}.self runner_${core})
  list(APPEND VPK_FILES FILE ${CMAKE_BINARY_DIR}/${core}.self cores/${core}.self)
endforeach()

# felt_create_vpk: like vita_create_vpk, but safe for the space in "VITA PROJECTS"
set(VPK_PAIRS
  ${CMAKE_SOURCE_DIR}/sce_sys/icon0.png sce_sys/icon0.png
  ${CMAKE_SOURCE_DIR}/sce_sys/livearea/contents/bg.png sce_sys/livearea/contents/bg.png
  ${CMAKE_SOURCE_DIR}/sce_sys/livearea/contents/startup.png sce_sys/livearea/contents/startup.png
  ${CMAKE_SOURCE_DIR}/sce_sys/livearea/contents/template.xml sce_sys/livearea/contents/template.xml
  ${CMAKE_SOURCE_DIR}/assets/fonts/Inter-400.ttf assets/fonts/Inter-400.ttf
  ${CMAKE_SOURCE_DIR}/assets/fonts/Inter-600.ttf assets/fonts/Inter-600.ttf
  ${CMAKE_SOURCE_DIR}/assets/fonts/Inter-700.ttf assets/fonts/Inter-700.ttf
  ${CMAKE_SOURCE_DIR}/assets/fonts/LICENSE-Inter.txt assets/fonts/LICENSE-Inter.txt)
list(REMOVE_ITEM VPK_FILES FILE)
list(APPEND VPK_PAIRS ${VPK_FILES})
felt_create_vpk(Crescent.vpk ${VITA_TITLEID} ${VITA_APP_NAME} ${VITA_VERSION} eboot.bin ${VPK_PAIRS})
foreach(core ${CRESCENT_CORES})
  add_dependencies(Crescent.vpk-vpk ${core}.self-self)
endforeach()
