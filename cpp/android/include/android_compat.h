/* Force-included into every engine file (CMakeLists.txt). config.h says HAVE_STRLWR (newlib has it, on the badge);
 * bionic has no strlwr, so d_deh.c would call it undeclared: an implicit int, and the 64-bit pointer it returns cut to
 * 32 bits (harmless on the 32-bit badge, a crash on arm64). The definition is in i_system.c. */
char *strlwr(char *str);
