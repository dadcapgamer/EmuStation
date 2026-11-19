# cores.cmake - builds libretro cores as static libraries for the Vita (make platform=vita).
#
# Each core's upstream Makefile has a `platform=vita` target that produces
# <name>_libretro_vita.a. Each one is linked into its own runner (cores/<id>.self) so their
# identical retro_* symbols never meet.
#
# Pick cores with -DCRESCENT_CORES="fceumm;gambatte;gpsp"  (default: the five below).
# Pin a revision with -DCORE_<id>_TAG=<commit> for reproducible releases.
#
# Status: recipe written, NOT yet built against VitaSDK - see docs/ARCHITECTURE.md (Verification).
include(ExternalProject)

set(CRESCENT_CORES "fceumm;snes9x2010;gambatte;gpsp;genesis_plus_gx" CACHE STRING "libretro cores to build")

# ---- libretro-common
# Cores built with platform=vita use STATIC_LINKING=1 and expect the frontend to provide
# libretro-common (file streams, VFS, path and string helpers), as RetroArch does.
include(FetchContent)
FetchContent_Declare(libretro_common
  GIT_REPOSITORY https://github.com/libretro/libretro-common.git
  GIT_TAG master
  GIT_SHALLOW TRUE)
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
set(CORE_gambatte          "https://github.com/libretro/gambatte-libretro.git|Makefile.libretro|")
set(CORE_gpsp              "https://github.com/libretro/gpsp.git|Makefile|")
set(CORE_mgba              "https://github.com/libretro/mgba.git|Makefile.libretro|")
set(CORE_genesis_plus_gx   "https://github.com/libretro/Genesis-Plus-GX.git|Makefile.libretro|")
set(CORE_picodrive         "https://github.com/libretro/picodrive.git|Makefile.libretro|")
set(CORE_mednafen_pce_fast "https://github.com/libretro/beetle-pce-fast-libretro.git|Makefile|")
set(CORE_race              "https://github.com/libretro/RACE.git|Makefile|")
set(CORE_mednafen_wswan    "https://github.com/libretro/beetle-wswan-libretro.git|Makefile|")
set(CORE_stella2014        "https://github.com/libretro/stella2014-libretro.git|Makefile|")

foreach(core ${CRESCENT_CORES})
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

  set(src ${CMAKE_BINARY_DIR}/cores/${core})
  ExternalProject_Add(build_${core}
    GIT_REPOSITORY ${repo}
    GIT_TAG ${CORE_${core}_TAG}
    GIT_SHALLOW TRUE
    SOURCE_DIR ${src}
    CONFIGURE_COMMAND ""
    BUILD_IN_SOURCE TRUE
    BUILD_COMMAND make -f ${makefile} ${extra} platform=vita -j8
    # Hide everything but retro_* so core internals never clash (see tools/isolate_core.sh).
    INSTALL_COMMAND ${CMAKE_SOURCE_DIR}/tools/isolate_core.sh ${CMAKE_BINARY_DIR}/libcore_${core}.a
    BUILD_BYPRODUCTS ${CMAKE_BINARY_DIR}/libcore_${core}.a
    UPDATE_DISCONNECTED TRUE)

  add_library(core_${core} STATIC IMPORTED GLOBAL)
  set_target_properties(core_${core} PROPERTIES IMPORTED_LOCATION ${CMAKE_BINARY_DIR}/libcore_${core}.a)
  add_dependencies(core_${core} build_${core})
endforeach()
