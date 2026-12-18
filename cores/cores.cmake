# cores.cmake - builds libretro cores as static libraries for the Vita (make platform=vita).
#
# Each core's upstream Makefile has a `platform=vita` target that produces
# <name>_libretro_vita.a. Each one is linked into its own runner (cores/<id>.self) so their
# identical retro_* symbols never meet.
#
# Pick cores with -DEMUSTATION_CORES="fceumm;gambatte;gpsp"  (default: the ten below).
# The default cores are pinned to the commits the current release was built from (CORE_<id>_TAG
# below), so a release can be rebuilt exactly. Override one with -DCORE_<id>_TAG=<commit|master>.
# CORE_<id>_LICENSE is the core's licence file; it ships in the VPK as licenses/<id>.txt.
include(ExternalProject)

set(EMUSTATION_CORES "fceumm;nestopia;snes9x2005;snes9x2010;supafaust;gambatte;gpsp;vba_next;genesis_plus_gx;picodrive"
    CACHE STRING "libretro cores to build")
# Appended to every core's compile line (after the core's own flags, so these win): -O3 and the
# Vita's CPU, a Cortex-A9 with NEON and hardware floating point.
set(EMUSTATION_CORE_FLAGS "-O3 -mcpu=cortex-a9 -mtune=cortex-a9 -mfpu=neon -mfloat-abi=hard -DNDEBUG"
    CACHE STRING "Extra compiler flags for libretro cores")

# ---- libretro-common
# Cores built with platform=vita use STATIC_LINKING=1 and expect the frontend to provide
# libretro-common (file streams, VFS, path and string helpers), as RetroArch does.
include(FetchContent)
FetchContent_Declare(libretro_common
  GIT_REPOSITORY https://github.com/libretro/libretro-common.git
  GIT_TAG ae22debd425c33fe355ac2e51d9a140d7e8b3fa6
  GIT_SHALLOW FALSE)  # pinned commit: needs a full clone
FetchContent_GetProperties(libretro_common)
if(NOT libretro_common_POPULATED)
  FetchContent_Populate(libretro_common)
endif()
set(LRC ${libretro_common_SOURCE_DIR})
add_library(retro_common STATIC
  ${LRC}/compat/compat_strl.c ${LRC}/compat/compat_strcasestr.c ${LRC}/compat/compat_posix_string.c
  ${LRC}/compat/fopen_utf8.c ${LRC}/encodings/encoding_utf.c ${LRC}/encodings/encoding_crc32.c
  ${LRC}/file/file_path.c ${LRC}/file/file_path_io.c ${LRC}/file/retro_dirent.c
  ${LRC}/streams/file_stream.c ${LRC}/streams/file_stream_transforms.c ${LRC}/streams/memory_stream.c
  ${LRC}/string/stdstring.c ${LRC}/string/rstrtod.c ${LRC}/lists/string_list.c ${LRC}/lists/dir_list.c
  ${LRC}/vfs/vfs_implementation.c ${LRC}/time/rtime.c ${LRC}/memmap/memalign.c
  ${LRC}/features/features_cpu.c ${LRC}/rthreads/rthreads.c
  # image + inflate helpers (FCEUmm HD packs, Snes9x MSU-1 packs)
  ${LRC}/formats/image_transfer.c ${LRC}/formats/png/rpng.c ${LRC}/formats/png/rpng_encode.c
  ${LRC}/formats/png/rpng_apng.c ${LRC}/file/rpng_file.c
  ${LRC}/encodings/encoding_deflate.c ${LRC}/gfx/scaler/pixconv.c ${LRC}/streams/interface_stream.c
  ${LRC}/streams/trans_stream.c ${LRC}/streams/trans_stream_pipe.c ${LRC}/streams/trans_stream_deflate.c)
target_include_directories(retro_common PUBLIC ${LRC}/include)
target_compile_definitions(retro_common PRIVATE VITA=1 HAVE_RPNG=1)
target_compile_options(retro_common PRIVATE -w)

# id | repository | makefile | extra make args
set(CORE_fceumm            "https://github.com/libretro/libretro-fceumm.git|Makefile.libretro|")
set(CORE_nestopia          "https://github.com/libretro/nestopia.git|Makefile|-C libretro")
set(CORE_snes9x2010        "https://github.com/libretro/snes9x2010.git|Makefile|")
set(CORE_snes9x2005        "https://github.com/libretro/snes9x2005.git|Makefile|")
# Supafaust (Mednafen's snes_faust): draws the picture on other CPU cores; Rinnegatamante's fork
# has a platform=vita target. Heavier per core than Snes9x, but uses more of the Vita's four.
set(CORE_supafaust         "https://github.com/Rinnegatamante/supafaust.git|Makefile|")
set(CORE_gambatte          "https://github.com/libretro/gambatte-libretro.git|Makefile.libretro|")
set(CORE_gpsp              "https://github.com/libretro/gpsp.git|Makefile|")
# mgba: libretro/mgba now builds with CMake only (no Makefile.libretro), and it is too heavy for
# full speed on the Vita anyway; VBA Next is the second GBA emulator instead.
set(CORE_vba_next          "https://github.com/libretro/vba-next.git|Makefile.libretro|")
set(CORE_genesis_plus_gx   "https://github.com/libretro/Genesis-Plus-GX.git|Makefile.libretro|")
set(CORE_picodrive         "https://github.com/libretro/picodrive.git|Makefile.libretro|")
set(CORE_mednafen_pce_fast "https://github.com/libretro/beetle-pce-fast-libretro.git|Makefile|")
set(CORE_race              "https://github.com/libretro/RACE.git|Makefile|")
set(CORE_mednafen_wswan    "https://github.com/libretro/beetle-wswan-libretro.git|Makefile|")
set(CORE_stella2014        "https://github.com/libretro/stella2014-libretro.git|Makefile|")

# Pinned revisions (update together, rebuild, test on hardware, then release).
set(CORE_fceumm_TAG          fb919fb6fa881aaa6279b765d480220579e5c606 CACHE STRING "")
set(CORE_nestopia_TAG        d613c2c38f6d30aea69394f62d26a45a8a0932dc CACHE STRING "")
set(CORE_snes9x2005_TAG      a79dfe9047e7fec58808aefe48ad2bf499c7af11 CACHE STRING "")
set(CORE_snes9x2010_TAG      82904a95e9bab2c3e63395e4b9ece8fdca8b785d CACHE STRING "")
set(CORE_supafaust_TAG       565a5a31cbbdeec70a2def101b3e0f5be70c9d65 CACHE STRING "")
set(CORE_gambatte_TAG        b14881d382d251c75dcf465ccc9e0f1e1bb39ca9 CACHE STRING "")
set(CORE_gpsp_TAG            5819380c2ffb0900219d700a382ee68c464ebb99 CACHE STRING "")
set(CORE_vba_next_TAG        3368846492beb2632d8d6b013582abb3b720689e CACHE STRING "")
set(CORE_genesis_plus_gx_TAG 51348f65738b0c75f4b8b4488fbc67645e3769af CACHE STRING "")
set(CORE_picodrive_TAG       1890c2932234c9d30f4cd3851d02228baae8f09e CACHE STRING "")

# Licence files, relative to each core's source root.
set(CORE_fceumm_LICENSE          Copying)
set(CORE_nestopia_LICENSE        COPYING)
set(CORE_snes9x2005_LICENSE      copyright)
set(CORE_snes9x2010_LICENSE      LICENSE.txt)
set(CORE_supafaust_LICENSE       COPYING)
set(CORE_gambatte_LICENSE        COPYING)
set(CORE_gpsp_LICENSE            COPYING)
set(CORE_vba_next_LICENSE        LICENSE)
set(CORE_genesis_plus_gx_LICENSE LICENSE.txt)
set(CORE_picodrive_LICENSE       COPYING)
set(CORE_mednafen_pce_fast_LICENSE COPYING)
set(CORE_race_LICENSE            license.txt)
set(CORE_mednafen_wswan_LICENSE  COPYING)
set(CORE_stella2014_LICENSE      stella/license.txt)

# Some core Makefiles use $(CURDIR) unquoted (PicoDrive), so core sources must live in a path
# without spaces. When the build folder has one ("VITA PROJECTS"), they go in a per-build cache.
if(CMAKE_BINARY_DIR MATCHES " ")
  string(MD5 _bhash "${CMAKE_BINARY_DIR}")
  string(SUBSTRING ${_bhash} 0 8 _bhash)
  set(EMUSTATION_CORE_SRC_ROOT "$ENV{HOME}/.cache/emustation-cores/${_bhash}")
else()
  set(EMUSTATION_CORE_SRC_ROOT "${CMAKE_BINARY_DIR}/cores")
endif()

foreach(core ${EMUSTATION_CORES})
  if(NOT DEFINED CORE_${core})
    message(FATAL_ERROR "Unknown core '${core}'. Add a CORE_${core} entry to cores/cores.cmake.")
  endif()
  string(REPLACE "|" ";" spec "${CORE_${core}}")
  list(GET spec 0 repo)
  list(GET spec 1 makefile)
  list(LENGTH spec n)
  set(extra "")
  if(n GREATER 2)
    list(GET spec 2 extra)
    separate_arguments(extra)
  endif()
  if(NOT DEFINED CORE_${core}_TAG)
    set(CORE_${core}_TAG "master")
  endif()

  # a shallow clone can only fetch a branch or tag, not a pinned commit
  if(CORE_${core}_TAG MATCHES "^[0-9a-f]+$")
    set(shallow FALSE)
  else()
    set(shallow TRUE)
  endif()
  set(src ${EMUSTATION_CORE_SRC_ROOT}/${core})
  ExternalProject_Add(build_${core}
    GIT_REPOSITORY ${repo}
    GIT_TAG ${CORE_${core}_TAG}
    GIT_SHALLOW ${shallow}
    SOURCE_DIR ${src}
    # our own changes to a core, if any: cores/patches/<core>/*.patch (see tools/apply_core_patches.sh)
    PATCH_COMMAND ${CMAKE_SOURCE_DIR}/tools/apply_core_patches.sh ${CMAKE_SOURCE_DIR}/cores/patches/${core}
    CONFIGURE_COMMAND ""
    BUILD_IN_SOURCE TRUE
    # tools/vita-cc holds stand-ins for arm-vita-eabi-gcc/g++ that append the Vita tuning flags
    BUILD_COMMAND ${CMAKE_COMMAND} -E env "PATH=${CMAKE_SOURCE_DIR}/tools/vita-cc:$ENV{PATH}"
                  "EMUSTATION_CORE_FLAGS=${EMUSTATION_CORE_FLAGS}" "EMUSTATION_VITASDK_BIN=$ENV{VITASDK}/bin"
                  make -f ${makefile} ${extra} platform=vita -j8
    # Hide everything but retro_* so core internals never clash (see tools/isolate_core.sh).
    INSTALL_COMMAND ${CMAKE_SOURCE_DIR}/tools/isolate_core.sh ${CMAKE_BINARY_DIR}/libcore_${core}.a
    BUILD_BYPRODUCTS ${CMAKE_BINARY_DIR}/libcore_${core}.a
    UPDATE_DISCONNECTED TRUE)

  add_library(core_${core} STATIC IMPORTED GLOBAL)
  set_target_properties(core_${core} PROPERTIES IMPORTED_LOCATION ${CMAKE_BINARY_DIR}/libcore_${core}.a)
  add_dependencies(core_${core} build_${core})
endforeach()
