// HyperionActivity.java -- the app's one activity: SDL's, which runs Hyperion's main in libmain.so
// on a thread of its own. Hyperion's folder is the app's own on the shared storage,
// Android/data/dev.hyperionhq.hyperion/files, which a computer reaches over USB: StarCraft/ holds the
// player's game files and Data/ what Hyperion brings and keeps. The first start of each build unpacks
// what Hyperion brings (assets/data.zip) there.
package dev.hyperionhq.hyperion;

import android.content.pm.ApplicationInfo;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Scanner;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import org.libsdl.app.SDLActivity;

public class HyperionActivity extends SDLActivity {
    private static final String TAG = "Hyperion";

    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL3", "main"};
    }

    @Override
    protected String getMainFunction() {
        return "main";
    }

    private File folder() {
        File f = getExternalFilesDir(null);
        return f != null ? f : getFilesDir();
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (!mBrokenLibraries) {
            nativeSetenv("HYPERION_APP_FOLDER", folder().getAbsolutePath());
            // a home of its own, which no other app reads
            nativeSetenv("HOME", getFilesDir().getAbsolutePath());
            // how much of the window the screen's keyboard covers: nothing where a device with two
            // screens has it on the other
            View all = getWindow().getDecorView();
            all.setOnApplyWindowInsetsListener((view, insets) -> {
                int n = Build.VERSION.SDK_INT >= 30 ? insets.getInsets(WindowInsets.Type.ime()).bottom
                                                    : insets.getSystemWindowInsetBottom();
                nativeKeyboard(n > view.getHeight() / 6 ? n : 0);
                // the keyboard brings Android's bars back over the game, and leaves them there
                if (Build.VERSION.SDK_INT >= 30 && insets.isVisible(WindowInsets.Type.navigationBars())
                        && !insets.isVisible(WindowInsets.Type.ime()))
                    view.post(this::hideBars);
                return view.onApplyWindowInsets(insets);
            });
            // Android outlines what has the keys, here the whole game
            if (Build.VERSION.SDK_INT >= 26 && mSurface != null)
                mSurface.setDefaultFocusHighlightEnabled(false);
        }
    }

    private static native void nativeKeyboard(int pixels);

    private void hideBars() {
        WindowInsetsController c = Build.VERSION.SDK_INT >= 30 ? getWindow().getInsetsController() : null;
        if (c == null)
            return;
        c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        c.hide(WindowInsets.Type.systemBars());
    }

    // The device's second screen (LowerScreen.java): the game asks for it, and it is there while the
    // app is in front.
    private static volatile boolean wantLower;

    static int[] lowerSize() {
        return mSingleton == null ? new int[] {0, 0} : LowerScreen.size(mSingleton);
    }

    static void lowerWanted(boolean on) {
        wantLower = on;
        if (mSingleton != null)
            mSingleton.runOnUiThread(() -> LowerScreen.show(mSingleton, on));
    }

    @Override
    protected void onStart() {
        super.onStart();
        LowerScreen.show(this, wantLower);
    }

    @Override
    protected void onStop() {
        LowerScreen.show(this, false);
        super.onStop();
    }

    @Override
    protected void onDestroy() {
        LowerScreen.show(this, false);
        super.onDestroy();
    }

    // SDL calls this on the game's thread before main, so the unpacking holds up no input.
    @Override
    protected String[] getArguments() {
        try {
            unpack(folder());
        } catch (IOException e) {
            Log.e(TAG, "unpacking Hyperion's files", e);
        }
        // a test build takes main's arguments and its environment from the intent that starts it
        if ((getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) == 0 || getIntent() == null)
            return new String[0];
        String[] env = getIntent().getStringArrayExtra("env");
        for (int i = 0; env != null && i < env.length; i++) {
            int at = env[i].indexOf('=');
            if (at > 0)
                nativeSetenv(env[i].substring(0, at), env[i].substring(at + 1));
        }
        String[] args = getIntent().getStringArrayExtra("args");
        return args != null ? args : new String[0];
    }

    private static String read(InputStream in) {
        Scanner s = new Scanner(in, "UTF-8").useDelimiter("\\A");
        return s.hasNext() ? s.next() : "";
    }

    private void unpack(File root) throws IOException {
        String build;
        try (InputStream in = getAssets().open("build.txt")) {
            build = read(in);
        }
        File mark = new File(root, "Data/unpacked.txt");
        if (mark.isFile()) {
            try (InputStream in = new FileInputStream(mark)) {
                if (read(in).equals(build))
                    return;
            }
        }
        new File(root, "StarCraft").mkdirs();
        String inside = root.getCanonicalPath() + File.separator;
        byte[] part = new byte[1 << 16];
        try (ZipInputStream zip = new ZipInputStream(getAssets().open("data.zip"))) {
            for (ZipEntry e; (e = zip.getNextEntry()) != null;) {
                File to = new File(root, e.getName());
                if (e.isDirectory() || !to.getCanonicalPath().startsWith(inside))
                    continue;
                to.getParentFile().mkdirs();
                try (OutputStream out = new FileOutputStream(to)) {
                    for (int n; (n = zip.read(part)) > 0;)
                        out.write(part, 0, n);
                }
            }
        }
        try (OutputStream out = new FileOutputStream(mark)) {
            out.write(build.getBytes("UTF-8"));
        }
    }
}
