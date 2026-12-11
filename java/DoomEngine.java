package us.vespyr.visor.doom;

import android.content.Context;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.ByteBuffer;

/**
 * DOOM on the phone, debug builds only (README.md, Phone mode and Release isolation): PrBoom from the badge port in
 * libdoomengine.so, run by libdoom.so (src/main/cpp) on its own thread, one game at a time for the whole process.
 * The pad finds this class by name (PhoneEngine.create), so main code never refers to it.
 */
final class DoomEngine implements PhoneEngine {
    /** Freedoom 0.13.0 plus PrBoom's own data lumps (src/debug/make_phone_wad.py). */
    private static final String WAD_ASSET = "doom/freedoom1-phone.wad";
    /** The engine copies each finished frame here: 411x133 palette indices, then 256 RGB triplets (doom_host.h). */
    private static final ByteBuffer FRAME = ByteBuffer.allocateDirect(WIDTH * HEIGHT + 768);
    private static final int STATUS_INTS = 23; // doom_host.h DS_COUNT (jni.c throws on any other length)

    static {
        System.loadLibrary("doom"); // arm64 only: elsewhere this throws and PhoneEngine.create() returns null
    }

    private final int[] raw = new int[STATUS_INTS];

    @Override
    public String installWad(Context context) throws IOException {
        File wad = new File(context.getFilesDir(), WAD_ASSET);
        try (InputStream in = context.getAssets().open(WAD_ASSET)) {
            if (wad.length() == in.available()) return wad.getPath(); // available() is the whole asset here
            File dir = wad.getParentFile(), part = new File(dir, wad.getName() + ".part");
            if (dir != null && !dir.isDirectory() && !dir.mkdirs()) throw new IOException("cannot make " + dir);
            try (OutputStream out = new FileOutputStream(part)) {
                byte[] buf = new byte[1 << 16];
                for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
            }
            if (!part.renameTo(wad)) throw new IOException("cannot write " + wad); // whole file or none
        }
        return wad.getPath();
    }

    @Override
    public boolean start(String wadPath) {
        synchronized (DoomEngine.class) {
            return nativeStart(wadPath, FRAME);
        }
    }

    @Override
    public void stop() {
        synchronized (DoomEngine.class) {
            nativeStop();
        }
    }

    @Override
    public void pause(boolean paused) {
        nativePause(paused);
    }

    @Override
    public void setPad(int buttons, int move, int turn, int strafe) {
        nativeSetPad(buttons, move, turn, strafe);
    }

    @Override
    public int frame(int last, byte[] indexed411x133, byte[] paletteRgb768) {
        return nativeFrame(last, indexed411x133, paletteRgb768);
    }

    @Override
    public int hires(int last, byte[] indexed, byte[] paletteRgb768, int[] wh) {
        return nativeHires(last, indexed, paletteRgb768, wh);
    }

    @Override
    public void setMap(boolean on) {
        nativeSetMap(on);
    }

    @Override
    public int map(int last, byte[] indexed411x133) {
        return nativeMap(last, indexed411x133);
    }

    @Override
    public int text(int last, byte[] out) {
        return nativeText(last, out);
    }

    @Override
    public boolean status(DoomProtocol.Status s) {
        if (nativeStatus(raw) == 0) return false;
        int i = 0; // doom_host.h DS_* order, the badge's STATUS packet
        s.gamestate = raw[i++];
        s.health = raw[i++];
        s.armor = raw[i++];
        s.armortype = raw[i++];
        s.readyweapon = raw[i++];
        s.weapons = raw[i++];
        for (int a = 0; a < 4; a++) s.ammo[a] = raw[i++];
        for (int a = 0; a < 4; a++) s.maxammo[a] = raw[i++];
        s.cards = raw[i++];
        s.face = raw[i++];
        s.episode = raw[i++];
        s.map = raw[i++];
        s.kills = raw[i++];
        s.totalkills = raw[i++];
        s.items = raw[i++];
        s.secrets = raw[i++];
        s.leveltime = raw[i] & 0xFFFFFFFFL;
        return true;
    }

    @Override
    public String ended() {
        return nativeError();
    }

    private static native boolean nativeStart(String wadPath, ByteBuffer frame);
    private static native void nativeStop();
    private static native void nativePause(boolean paused);
    private static native void nativeSetPad(int buttons, int move, int turn, int strafe);
    private static native int nativeFrame(int last, byte[] indexed, byte[] palette);
    private static native int nativeHires(int last, byte[] indexed, byte[] palette, int[] wh);
    private static native void nativeSetMap(boolean wanted);
    private static native int nativeMap(int last, byte[] indexed);
    private static native int nativeText(int last, byte[] out);
    private static native int nativeStatus(int[] out);
    private static native String nativeError();
}
