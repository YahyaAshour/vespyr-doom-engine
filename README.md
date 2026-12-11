# Vespyr DOOM engine

The source of the DOOM engine in the Vespyr Visor Android app (1.0.3 and later), as the GNU GPL v2 requires.

- `cpp/prboom/`: PrBoom 2.5.0 (GPL v2 or later, see `COPYING`), built with the Vespyr DOOM_SCALE upscale.
- `cpp/prboom-wad-tables/`: PrBoom's generated lookup tables.
- `cpp/android/`: the phone layer (video, input, sound, system, the JNI bridge `jni.c`).
- `cpp/CMakeLists.txt`: the build (Android NDK, arm64-v8a, `-DVESPYR_DOOM=ON`).
- `java/DoomEngine.java`: the Java side of the JNI bridge.
- `make_phone_wad.py`: builds the game data file from Freedoom 0.13.0 (`freedoom1.wad`, BSD licence, https://freedoom.github.io) plus PrBoom's own menu lumps from `prboom.wad`.

## Build

Add `cpp/` to an Android app as an `externalNativeBuild` with CMake 3.22.1+ and pass `-DVESPYR_DOOM=ON`. It builds `libdoomengine.so` and `libdoom.so`.

## Licence

GNU General Public License v2 or later (`COPYING`). Freedoom is under its own BSD licence and is not in this repository.
