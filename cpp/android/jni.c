/* libdoom.so: the native side of us.vespyr.visor.doom.DoomEngine (debug builds only, doom/README.md "Phone mode").
 *
 * PrBoom itself is libdoomengine.so. PrBoom keeps its whole state in statics and was never meant to start twice, so
 * each run dlopens a fresh copy on its own thread and dlcloses it when the run ends (stop, I_Error, exit). A run
 * never ends the app process.
 *
 * Part of the PrBoom-based build: GNU General Public License, version 2 or later (prboom/COPYING). */
#include <jni.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <android/log.h>
#include "doom_host.h"

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "DOOM", __VA_ARGS__)
#define ENGINE "libdoomengine.so"

static doom_host_t host = {.lock = PTHREAD_MUTEX_INITIALIZER, .wake = PTHREAD_COND_INITIALIZER};
static pthread_t thread;
static int joinable; /* a run thread exists that nobody joined yet (DoomEngine serialises start/stop) */
static int running;  /* under host.lock */
static int stale;    /* the engine library stayed loaded after a run: another run would start on its old statics */
/* Vespyr upscale: the engine's own frame for the pad's picture (doom_host.h hires; DOOM_SCALE in CMakeLists.txt). */
static unsigned char hiresBuf[DOOM_HIRES_BYTES];

static void *run(void *arg)
{
	void *lib = dlopen(ENGINE, RTLD_NOW | RTLD_LOCAL);
	doom_engine_run_fn entry = lib ? (doom_engine_run_fn)dlsym(lib, "doom_engine_run") : NULL;
	int rc = -1;
	if (entry) {
		rc = entry(&host);
	} else {
		pthread_mutex_lock(&host.lock);
		snprintf(host.error, sizeof host.error, "engine library: %s", dlerror());
		pthread_mutex_unlock(&host.lock);
	}
	if (lib) {
		dlclose(lib);
		void *still = dlopen(ENGINE, RTLD_NOW | RTLD_NOLOAD);
		if (still) {
			stale = 1;
			dlclose(still);
		}
	}
	LOG("run ended rc=%d, engine library %s", rc, stale ? "STILL LOADED" : "unloaded");
	pthread_mutex_lock(&host.lock);
	running = 0;
	pthread_mutex_unlock(&host.lock);
	return NULL;
}

JNIEXPORT jboolean JNICALL
Java_us_vespyr_visor_doom_DoomEngine_nativeStart(JNIEnv *env, jclass cls, jstring wad, jobject frame)
{
	pthread_mutex_lock(&host.lock);
	int busy = running && !host.quit; /* a stopped run that is still ending is waited for below (off the UI thread) */
	pthread_mutex_unlock(&host.lock);
	if (busy)
		return JNI_TRUE;
	if (joinable) {
		pthread_join(thread, NULL);
		joinable = 0;
	}
	unsigned char *buf = (*env)->GetDirectBufferAddress(env, frame);
	jlong capacity = (*env)->GetDirectBufferCapacity(env, frame);
	const char *path = (*env)->GetStringUTFChars(env, wad, NULL);
	int ok = 0;
	pthread_mutex_lock(&host.lock);
	if (stale) {
		snprintf(host.error, sizeof host.error, "the last run could not be unloaded: restart the app to play again");
	} else if (!buf || capacity < DOOM_FRAME_BYTES || !path || strlen(path) >= sizeof host.wad) {
		snprintf(host.error, sizeof host.error, "bad start arguments");
	} else {
		strcpy(host.wad, path);
		host.frame = buf;
		host.frame_no = 0;
		host.hires = hiresBuf;
		host.hires_no = 0;
		memset(host.status, 0, sizeof host.status);
		host.buttons = host.move = host.turn = host.strafe = 0;
		host.paused = host.quit = 0;
		host.map_no = 0; // map_wanted is the pad's: a stream started before this start keeps its map
		host.text_no = 0;
		host.text[0] = 0;
		host.error[0] = 0;
		running = 1;
		ok = pthread_create(&thread, NULL, run, NULL) == 0;
		if (ok)
			joinable = 1;
		else {
			running = 0;
			snprintf(host.error, sizeof host.error, "no engine thread");
		}
	}
	pthread_mutex_unlock(&host.lock);
	if (path)
		(*env)->ReleaseStringUTFChars(env, wad, path);
	return ok ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_us_vespyr_visor_doom_DoomEngine_nativeStop(JNIEnv *env, jclass cls)
{
	pthread_mutex_lock(&host.lock);
	__atomic_store_n(&host.quit, 1, __ATOMIC_RELEASE); // the engine also reads it without the lock (doom_check_quit)
	pthread_cond_broadcast(&host.wake);
	pthread_mutex_unlock(&host.lock);
	/* No join: this runs on the UI thread, and a stop lands only at the next clock read (one frame, or after the
	 * WAD/texture/level load). The next nativeStart joins the ended thread before it starts another. */
}

JNIEXPORT void JNICALL Java_us_vespyr_visor_doom_DoomEngine_nativePause(JNIEnv *env, jclass cls, jboolean paused)
{
	pthread_mutex_lock(&host.lock);
	host.paused = paused;
	pthread_cond_broadcast(&host.wake);
	pthread_mutex_unlock(&host.lock);
}

JNIEXPORT void JNICALL
Java_us_vespyr_visor_doom_DoomEngine_nativeSetPad(JNIEnv *env, jclass cls, jint buttons, jint move, jint turn, jint strafe)
{
	pthread_mutex_lock(&host.lock);
	host.buttons = buttons;
	host.move = move;
	host.turn = turn;
	host.strafe = strafe;
	pthread_mutex_unlock(&host.lock);
}

/* The newest frame number (0 = none yet). Copies the frame and its palette only when it differs from `last`. */
JNIEXPORT jint JNICALL
Java_us_vespyr_visor_doom_DoomEngine_nativeFrame(JNIEnv *env, jclass cls, jint last, jbyteArray indexed, jbyteArray palette)
{
	pthread_mutex_lock(&host.lock);
	int n = host.frame_no;
	if (n && n != last) {
		(*env)->SetByteArrayRegion(env, indexed, 0, DOOM_W * DOOM_H, (const jbyte *)host.frame);
		(*env)->SetByteArrayRegion(env, palette, 0, 768, (const jbyte *)host.frame + DOOM_W * DOOM_H);
	}
	pthread_mutex_unlock(&host.lock);
	return n;
}

/* Vespyr upscale: the newest frame at the engine's own size (411 x 133 times DOOM_SCALE) for the pad's picture; the
 * badge's frame stays nativeFrame's. Copies it, its palette and its size (wh[0], wh[1]) only when it differs from `last`. */
JNIEXPORT jint JNICALL Java_us_vespyr_visor_doom_DoomEngine_nativeHires(JNIEnv *env, jclass cls, jint last,
	jbyteArray indexed, jbyteArray palette, jintArray wh)
{
	pthread_mutex_lock(&host.lock);
	int n = host.hires_no, w = host.hires_w, h = host.hires_h;
	if (n && n != last && w * h <= (*env)->GetArrayLength(env, indexed)) {
		(*env)->SetByteArrayRegion(env, indexed, 0, w * h, (const jbyte *)host.hires);
		(*env)->SetByteArrayRegion(env, palette, 0, 768, (const jbyte *)host.hires + w * h);
		jint size[2] = {w, h};
		(*env)->SetIntArrayRegion(env, wh, 0, 2, size);
	} else if (n && n != last) {
		n = 0; // a buffer too small for this engine: the pad keeps the badge-sized frame
	}
	pthread_mutex_unlock(&host.lock);
	return n;
}

/* While it streams the pad shows the game's map (the badge keeps the game): the engine draws it beside each frame. */
JNIEXPORT void JNICALL Java_us_vespyr_visor_doom_DoomEngine_nativeSetMap(JNIEnv *env, jclass cls, jboolean wanted)
{
	pthread_mutex_lock(&host.lock);
	__atomic_store_n(&host.map_wanted, wanted ? 1 : 0, __ATOMIC_RELEASE); // read without the lock (i_video.c)
	if (!wanted)
		host.map_no = 0;
	else { // a new stream starts with no text: the engine's next streamed frame publishes the current one (i_video.c)
		host.text_no = 0;
		host.text[0] = 0;
	}
	pthread_mutex_unlock(&host.lock);
}

/* The newest map's frame number (0 = none: not wanted, or no level on). Copies it only when it differs from `last`. */
JNIEXPORT jint JNICALL Java_us_vespyr_visor_doom_DoomEngine_nativeMap(JNIEnv *env, jclass cls, jint last, jbyteArray out)
{
	pthread_mutex_lock(&host.lock);
	int n = host.map_no;
	if (n && n != last)
		(*env)->SetByteArrayRegion(env, out, 0, DOOM_W * DOOM_H, (const jbyte *)host.map);
	pthread_mutex_unlock(&host.lock);
	return n;
}

/* While it streams: the newest text's number (0 = none yet). Copies the records (doom_host.h text[], NUL-terminated) only
 * when it differs from `last`. */
JNIEXPORT jint JNICALL Java_us_vespyr_visor_doom_DoomEngine_nativeText(JNIEnv *env, jclass cls, jint last, jbyteArray out)
{
	if ((*env)->GetArrayLength(env, out) < DOOM_TEXT_BYTES) { // DoomText.BYTES must match doom_host.h
		(*env)->ThrowNew(env, (*env)->FindClass(env, "java/lang/IllegalArgumentException"), "text array length");
		return 0;
	}
	pthread_mutex_lock(&host.lock);
	int n = host.text_no;
	if (n && n != last)
		(*env)->SetByteArrayRegion(env, out, 0, (jsize)strlen(host.text) + 1, (const jbyte *)host.text);
	pthread_mutex_unlock(&host.lock);
	return n;
}

/* The status snapshot of the newest frame (doom_host.h DS_* order); returns that frame's number, 0 = none yet. */
JNIEXPORT jint JNICALL Java_us_vespyr_visor_doom_DoomEngine_nativeStatus(JNIEnv *env, jclass cls, jintArray out)
{
	if ((*env)->GetArrayLength(env, out) != DS_COUNT) { // DoomEngine.STATUS_INTS must match doom_host.h
		(*env)->ThrowNew(env, (*env)->FindClass(env, "java/lang/IllegalArgumentException"), "status array length");
		return 0;
	}
	pthread_mutex_lock(&host.lock);
	int n = host.frame_no;
	(*env)->SetIntArrayRegion(env, out, 0, DS_COUNT, host.status);
	pthread_mutex_unlock(&host.lock);
	return n;
}

/* Why the last run ended ("" when it was stopped), or null while one runs (a stopped run counts as ended even while
 * its thread finishes). Printable ASCII only: NewStringUTF aborts on bytes that are not modified UTF-8. */
JNIEXPORT jstring JNICALL Java_us_vespyr_visor_doom_DoomEngine_nativeError(JNIEnv *env, jclass cls)
{
	char text[sizeof host.error];
	pthread_mutex_lock(&host.lock);
	int r = running && !host.quit;
	memcpy(text, host.error, sizeof text);
	pthread_mutex_unlock(&host.lock);
	if (r)
		return NULL;
	text[sizeof text - 1] = 0;
	for (char *c = text; *c; c++)
		if (*c < 0x20 || *c > 0x7E)
			*c = ' ';
	return (*env)->NewStringUTF(env, text);
}
