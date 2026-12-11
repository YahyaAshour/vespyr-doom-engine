# DOOM on the phone, every build since 1.0.3 (java/us/vespyr/visor/doom/README.md, "Phone mode").
#   libdoomengine.so  PrBoom (copied from work_firmware/doom_poc/doom_s3, never edited there) + the android/ layer
#   libdoom.so        JNI for DoomEngine.java; dlopens a fresh libdoomengine.so for every run
cmake_minimum_required(VERSION 3.22.1)
project(vespyr_doom C)

# app/build.gradle passes VESPYR_DOOM=ON (defaultConfig). Without it this file builds nothing.
if(NOT VESPYR_DOOM)
  return()
endif()

file(GLOB PRBOOM_SRC CONFIGURE_DEPENDS prboom/*.c)
add_library(doomengine SHARED
  ${PRBOOM_SRC}
  prboom-wad-tables/GAMMATBL.c prboom-wad-tables/SINETABL.c prboom-wad-tables/TANGTABL.c prboom-wad-tables/TANTOANG.c
  android/i_main.c android/i_system.c android/i_video.c android/i_sound.c android/i_network.c android/input.c)
target_include_directories(doomengine PRIVATE android/include prboom/include prboom-wad-tables/include)
# The badge's flags (doom_s3 compile_commands: -O2 -std=gnu17 -D_GNU_SOURCE, warnings off). Clang makes some
# 2005-era C an error (implicit declarations, int/pointer mixing); these go back to warnings, as -fpermissive does
# on the badge's GCC 14. -O2 comes after the Debug build type's -O0, so it wins.
# -fvisibility=hidden: doom_engine_run (i_main.c) is the only export, so no other library can bind to engine names.
target_compile_options(doomengine PRIVATE -O2 -std=gnu17 -w -Wno-pointer-sign -ffunction-sections -fdata-sections
  -fvisibility=hidden
  -Wno-error=implicit-function-declaration -Wno-error=implicit-int -Wno-error=int-conversion
  -Wno-error=incompatible-pointer-types -Wno-error=incompatible-function-pointer-types -Wno-error=return-type)
target_compile_definitions(doomengine PRIVATE _GNU_SOURCE)
# Vespyr upscale (owner 2026-11-28, "go with 3x"): the engine draws 3 x the badge's window, 1233x399, for the pad's
# picture; i_video.c makes the badge's own 411x133 frame from it (doomdef.h). libdoom.so's buffer fits up to DOOM_SCALE_MAX.
target_compile_definitions(doomengine PRIVATE DOOM_SCALE=3)
# Prototypes bionic lacks (android/include/android_compat.h). With 64-bit pointers an undeclared function is not
# harmless: the build was checked with -Wimplicit-function-declaration, strlwr was the only one.
target_compile_options(doomengine PRIVATE -include android_compat.h)
# android/i_main.c: exit() (I_Error, I_SafeExit) ends the run, not the app (__wrap_exit); lprintf's vprintf goes to
# logcat (__wrap_vprintf); malloc/free keep a list of the run's blocks, all freed when it ends (__wrap_malloc/free);
# a failed assert() (live in r_patch.c) is an I_Error, not an abort of the app (__wrap___assert2).
target_link_options(doomengine PRIVATE -Wl,--wrap=exit -Wl,--wrap=vprintf -Wl,--wrap=malloc -Wl,--wrap=free
  -Wl,--wrap=__assert2 -Wl,--gc-sections)
target_link_libraries(doomengine PRIVATE log m)

add_library(doom SHARED android/jni.c)
target_include_directories(doom PRIVATE android/include)
target_link_libraries(doom PRIVATE log dl)
# libdoom must not link libdoomengine (that would pin it in memory); it only dlopens it. Built together so both ship.
add_dependencies(doom doomengine)
