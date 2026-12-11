/* The one struct shared by libdoom.so (jni.c, the Java side) and libdoomengine.so (PrBoom + the android layer).
 * jni.c owns it; the engine thread gets a pointer in doom_engine_run(). Every field below `lock` is read and written
 * only with `lock` held. */
#ifndef DOOM_HOST_H
#define DOOM_HOST_H
#include <pthread.h>

#define DOOM_W 411
#define DOOM_H 133
#define DOOM_FRAME_BYTES (DOOM_W * DOOM_H + 768) /* palette indices, then 256 RGB triplets */
#define DOOM_TEXT_BYTES 8192 /* text[]: records, NUL-terminated (DoomText.java) */
/* Vespyr upscale: the phone's picture at the engine's own size (doomdef.h DOOM_SCALE, at most DOOM_SCALE_MAX): palette
 * indices, then 256 RGB triplets. The host owns a buffer this big whatever the engine's scale. */
#define DOOM_SCALE_MAX 3
#define DOOM_HIRES_BYTES (DOOM_W * DOOM_SCALE_MAX * DOOM_H * DOOM_SCALE_MAX + 768)

/* status[] order = DoomProtocol.Status (the badge's STATUS packet, ble_ctl.c); DoomEngine.status() reads it in this order. */
enum {
  DS_GAMESTATE, DS_HEALTH, DS_ARMOR, DS_ARMORTYPE, DS_READYWEAPON, DS_WEAPONS,
  DS_AMMO, DS_MAXAMMO = DS_AMMO + 4, DS_CARDS = DS_MAXAMMO + 4, DS_FACE, DS_EPISODE, DS_MAP,
  DS_KILLS, DS_TOTALKILLS, DS_ITEMS, DS_SECRETS, DS_LEVELTIME, DS_COUNT
};

typedef struct doom_host {
  /* A literal, never PATH_MAX: the engine's doomtype.h redefines that to 32 (badge port), which shifted every field
   * below in libdoomengine.so against jni.c: the engine's `lock` landed in this path text and spun forever. */
  char wad[4096];                /* in: the IWAD file */
  unsigned char *frame;          /* out: DOOM_FRAME_BYTES, the Java direct ByteBuffer (DoomEngine.FRAME) */
  pthread_mutex_t lock;
  pthread_cond_t wake;           /* signalled when paused or quit change */
  int frame_no;                  /* out: frames published, 0 = none yet */
  int status[DS_COUNT];          /* out: snapshot taken with each frame */
  int buttons, move, turn, strafe; /* in: the pad (DoomProtocol bits, sticks -127..127) */
  int paused, quit;              /* in */
  char error[256];               /* out: why the engine ended, "" if it was stopped */
  int map_wanted;                /* in: the pad streams: draw the phone's map too, and keep every text out of frame (the
                                  * badge's) and in text[] instead (i_video.c); the engine also reads it without the lock */
  int map_no;                    /* out: frame_no of map[], 0 = none (not wanted, or no level on) */
  unsigned char map[DOOM_W * DOOM_H]; /* out: the phone's automap, palette indices (am_map.c AM_DrawPhone) */
  int text_no;                   /* out: bumped whenever text[] changes, 0 = none yet */
  char text[DOOM_TEXT_BYTES];    /* out: while map_wanted, the menu, messages, tally and finale text (i_video.c doom_text) */
  /* Vespyr upscale. frame[] stays the badge's 411x133 at any scale; this is the engine's own frame for the phone. */
  unsigned char *hires;          /* in: DOOM_HIRES_BYTES owned by the host, or NULL (not wanted) */
  int hires_w, hires_h;          /* out: its size, 411 x 133 times DOOM_SCALE */
  int hires_no;                  /* out: the frame_no it was written with, 0 = none yet */
} doom_host_t;
/* Both libraries compile this header with different macros around it; the layout must not depend on them (arm64).
 * 4568 up to error[], then the map: 4568 + 8 + 54663 = 59239, text_no at 59240, text[] 59244 + 8192 = 67436, hires at
 * 67440 (8-aligned), then 3 ints to 67460, padded to 8. */
_Static_assert(sizeof(doom_host_t) == 67464, "doom_host_t layout differs: jni.c and the engine would disagree");

/* libdoomengine.so's only export. Runs DOOM on the calling thread until quit or exit()/I_Error; returns the exit code. */
typedef int (*doom_engine_run_fn)(doom_host_t *host);

#endif
