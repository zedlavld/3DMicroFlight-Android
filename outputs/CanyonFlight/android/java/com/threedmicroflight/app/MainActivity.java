package com.threedmicroflight.app;

import android.app.NativeActivity;
import android.app.Presentation;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.Typeface;
import android.hardware.display.DisplayManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.DisplayMetrics;
import android.view.Display;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.WindowManager;

/** 3DMicroFlight: the game runs in native code (NativeActivity, lib3dmicroflight.so).
 *  This class only puts the 3DS lower screen on the AYN Thor's second display as a
 *  Presentation and forwards its surface, touches and any gamepad input it receives.
 *  A DisplayListener moves the lower screen when a second display is plugged in or
 *  removed (the native side switches to or from the single-screen layout with the
 *  surface), and the main display's real density goes to the native layout code. */
public class MainActivity extends NativeActivity {
    static { System.loadLibrary("3dmicroflight"); }

    static native void nativeSetBottomSurface(Object surface);
    static native void nativeBottomTouch(int action, float x, float y);
    static native boolean nativeKey(int keyCode, boolean down);
    static native void nativeFontAtlas(byte[] alpha, int w, int h, float[] meta);
    static native void nativeMotion(float x, float y, float z, float rz, float hatX, float hatY, float lt, float rt);
    static native void nativeDisplayDpi(float xdpi, float ydpi);

    private BottomScreen bottom;
    private boolean resumed;
    /** files/phone_layout: displays present at start (the Thor's own lower screen) are left
     *  unused so the single-screen layout can be tested; displays added later still count. */
    private final java.util.HashSet<Integer> ignoredDisplays = new java.util.HashSet<>();
    private final DisplayManager.DisplayListener displayListener = new DisplayManager.DisplayListener() {
        @Override public void onDisplayAdded(int id) { if (resumed) showBottom(); }
        @Override public void onDisplayRemoved(int id) {
            ignoredDisplays.remove(id);
            if (bottom != null && bottom.getDisplay().getDisplayId() == id) { bottom.dismiss(); bottom = null; }
            if (resumed) showBottom();
        }
        @Override public void onDisplayChanged(int id) { if (id == Display.DEFAULT_DISPLAY) sendDpi(); }
    };

    /** True once a game started in this process: its native state cannot start again. */
    private static boolean gameStarted;
    private boolean restarting;

    @Override protected void onCreate(Bundle state) {
        if (gameStarted) { // reopened in a used process (after Exit or a back gesture): restart it
            restarting = true;
            super.onCreate(state);
            RestartActivity.restart(this);
            return;
        }
        gameStarted = true;
        buildFontAtlas(); // before super.onCreate starts the native thread
        sendDpi();
        DisplayManager dm = (DisplayManager) getSystemService(Context.DISPLAY_SERVICE);
        if (new java.io.File(getExternalFilesDir(null), "phone_layout").exists())
            for (Display d : dm.getDisplays()) if (d.getDisplayId() != Display.DEFAULT_DISPLAY) ignoredDisplays.add(d.getDisplayId());
        dm.registerDisplayListener(displayListener, new Handler(Looper.getMainLooper()));
        super.onCreate(state);
        testHotplug();
        LiveWeather.start(getExternalFilesDir(null));
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    }
    @Override protected void onResume() { super.onResume(); if (restarting) return; resumed = true; immersive(); showBottom(); }
    @Override protected void onPause() {
        resumed = false;
        if (bottom != null) { bottom.dismiss(); bottom = null; }
        super.onPause();
    }
    @Override protected void onDestroy() {
        if (!restarting) ((DisplayManager) getSystemService(Context.DISPLAY_SERVICE)).unregisterDisplayListener(displayListener);
        super.onDestroy();
    }
    @Override public void onConfigurationChanged(android.content.res.Configuration c) { super.onConfigurationChanged(c); sendDpi(); }

    /** The main display's physical density (pixels per inch), for picking the single-screen layout. */
    @SuppressWarnings("deprecation")
    private void sendDpi() {
        DisplayMetrics m = new DisplayMetrics();
        Display d = ((DisplayManager) getSystemService(Context.DISPLAY_SERVICE)).getDisplay(Display.DEFAULT_DISPLAY);
        if (d == null) return;
        d.getRealMetrics(m);
        nativeDisplayDpi(m.xdpi > 0 ? m.xdpi : m.densityDpi, m.ydpi > 0 ? m.ydpi : m.densityDpi);
    }
    @Override public void onWindowFocusChanged(boolean focus) { super.onWindowFocusChanged(focus); if (focus) immersive(); }

    /** Full screen: status bar, navigation/gesture bar and cutout area hidden (swipe shows them briefly). */
    @SuppressWarnings("deprecation")
    private void immersive() {
        android.view.Window w = getWindow();
        w.getAttributes().layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
        w.setDecorFitsSystemWindows(false);
        android.view.WindowInsetsController c = w.getInsetsController();
        if (c != null) {
            c.hide(android.view.WindowInsets.Type.systemBars());
            c.setSystemBarsBehavior(android.view.WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        }
        w.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
            | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
            | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN);
    }

    /** ASCII 32..126 plus the degree sign as code 127, in a 16-column grid of white-on-transparent glyphs. */
    private static void buildFontAtlas() {
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        p.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        p.setTextSize(56); p.setColor(Color.WHITE);
        Paint.FontMetrics fm = p.getFontMetrics();
        int cellW = 72, cellH = 80, cols = 16, rows = 6, pad = 8;
        float baseline = Math.round(-fm.ascent) + 4;
        Bitmap bmp = Bitmap.createBitmap(cellW * cols, cellH * rows, Bitmap.Config.ARGB_8888);
        Canvas canvas = new Canvas(bmp);
        float[] meta = new float[6 + 96];
        Rect cap = new Rect(); p.getTextBounds("H", 0, 1, cap);
        meta[0] = cellW; meta[1] = cellH; meta[2] = baseline; meta[3] = -cap.top; meta[4] = cols; meta[5] = pad;
        for (int i = 0; i < 96; i++) {
            String s = i == 95 ? "°" : String.valueOf((char) (32 + i));
            canvas.drawText(s, (i % cols) * cellW + pad, (i / cols) * cellH + baseline, p);
            meta[6 + i] = p.measureText(s);
        }
        int[] px = new int[bmp.getWidth() * bmp.getHeight()];
        bmp.getPixels(px, 0, bmp.getWidth(), 0, 0, bmp.getWidth(), bmp.getHeight());
        byte[] alpha = new byte[px.length];
        for (int i = 0; i < px.length; i++) alpha[i] = (byte) (px[i] >>> 24);
        nativeFontAtlas(alpha, bmp.getWidth(), bmp.getHeight(), meta);
        bmp.recycle();
    }

    private void showBottom() {
        if (bottom != null) return;
        DisplayManager dm = (DisplayManager) getSystemService(Context.DISPLAY_SERVICE);
        Display target = null;
        for (Display d : dm.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION))
            if (!ignoredDisplays.contains(d.getDisplayId())) { target = d; break; }
        if (target == null) for (Display d : dm.getDisplays())
            if (d.getDisplayId() != Display.DEFAULT_DISPLAY && !ignoredDisplays.contains(d.getDisplayId())) { target = d; break; }
        if (target == null) return; // single screen: the lower screen is drawn over the top one
        android.util.Log.i("3DMicroFlight", "lower screen on display " + target.getDisplayId() + " (" + target.getName() + ")");
        try {
            final BottomScreen b = new BottomScreen(this, target);
            b.setOnDismissListener(new android.content.DialogInterface.OnDismissListener() {
                @Override public void onDismiss(android.content.DialogInterface dialog) { if (bottom == b) bottom = null; }
            });
            bottom = b; b.show();
        }
        catch (RuntimeException e) { bottom = null; }
    }

    /** Test only, files/test_hotplug ("<add s> <remove s>", default 30 60): adds a virtual presentation
     *  display mid-flight and removes it later, as if a second screen were plugged in and pulled out.
     *  Its first frames are saved as files/hotplug_lower.png to show the lower screen moved there. */
    private void testHotplug() {
        final java.io.File dir = getExternalFilesDir(null), cfg = new java.io.File(dir, "test_hotplug");
        if (!cfg.exists()) return;
        int add = 30, remove = 60;
        try (java.util.Scanner s = new java.util.Scanner(cfg)) { if (s.hasNextInt()) add = s.nextInt(); if (s.hasNextInt()) remove = s.nextInt(); }
        catch (java.io.IOException e) { }
        final Handler h = new Handler(Looper.getMainLooper());
        final android.media.ImageReader reader = android.media.ImageReader.newInstance(1240, 1080, android.graphics.PixelFormat.RGBA_8888, 2);
        final android.hardware.display.VirtualDisplay[] vd = new android.hardware.display.VirtualDisplay[1];
        h.postDelayed(new Runnable() { @Override public void run() {
            DisplayManager dm = (DisplayManager) getSystemService(Context.DISPLAY_SERVICE);
            vd[0] = dm.createVirtualDisplay("3DMicroFlight hotplug test", 1240, 1080, 320, reader.getSurface(),
                DisplayManager.VIRTUAL_DISPLAY_FLAG_PRESENTATION);
            android.util.Log.i("3DMicroFlight", "test_hotplug: virtual display added");
        }}, add * 1000L);
        h.postDelayed(new Runnable() { @Override public void run() {
            android.media.Image img = reader.acquireLatestImage();
            if (img == null) { android.util.Log.i("3DMicroFlight", "test_hotplug: no frame on the virtual display"); return; }
            android.media.Image.Plane pl = img.getPlanes()[0];
            int stride = pl.getRowStride() / pl.getPixelStride();
            Bitmap b = Bitmap.createBitmap(stride, img.getHeight(), Bitmap.Config.ARGB_8888);
            b.copyPixelsFromBuffer(pl.getBuffer()); img.close();
            try (java.io.FileOutputStream o = new java.io.FileOutputStream(new java.io.File(dir, "hotplug_lower.png"))) {
                Bitmap.createBitmap(b, 0, 0, 1240, 1080).compress(Bitmap.CompressFormat.PNG, 100, o);
                android.util.Log.i("3DMicroFlight", "test_hotplug: saved hotplug_lower.png");
            } catch (java.io.IOException e) { }
        }}, add * 1000L + 8000L);
        h.postDelayed(new Runnable() { @Override public void run() {
            if (vd[0] != null) { vd[0].release(); vd[0] = null; android.util.Log.i("3DMicroFlight", "test_hotplug: virtual display removed"); }
        }}, remove * 1000L);
    }

    static boolean forwardMotion(MotionEvent e) {
        if ((e.getSource() & InputDevice.SOURCE_CLASS_JOYSTICK) == 0) return false;
        float lt = Math.max(e.getAxisValue(MotionEvent.AXIS_LTRIGGER), e.getAxisValue(MotionEvent.AXIS_BRAKE));
        float rt = Math.max(e.getAxisValue(MotionEvent.AXIS_RTRIGGER), e.getAxisValue(MotionEvent.AXIS_GAS));
        nativeMotion(e.getAxisValue(MotionEvent.AXIS_X), e.getAxisValue(MotionEvent.AXIS_Y), e.getAxisValue(MotionEvent.AXIS_Z),
            e.getAxisValue(MotionEvent.AXIS_RZ), e.getAxisValue(MotionEvent.AXIS_HAT_X), e.getAxisValue(MotionEvent.AXIS_HAT_Y), lt, rt);
        return true;
    }

    static final class BottomScreen extends Presentation implements SurfaceHolder.Callback {
        BottomScreen(Context context, Display display) { super(context, display); }
        @Override protected void onCreate(Bundle state) {
            super.onCreate(state);
            SurfaceView view = new SurfaceView(getContext());
            view.getHolder().addCallback(this);
            view.setOnTouchListener(new View.OnTouchListener() {
                @Override public boolean onTouch(View v, MotionEvent e) {
                    int action = e.getActionMasked();
                    nativeBottomTouch(action == MotionEvent.ACTION_POINTER_DOWN ? MotionEvent.ACTION_DOWN : action, e.getX(), e.getY());
                    return true;
                }
            });
            setContentView(view);
            getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            getWindow().setDecorFitsSystemWindows(false);
            android.view.WindowInsetsController c = getWindow().getInsetsController();
            if (c != null) { c.hide(android.view.WindowInsets.Type.systemBars()); c.setSystemBarsBehavior(android.view.WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE); }
        }
        @Override public void surfaceCreated(SurfaceHolder h) { nativeSetBottomSurface(h.getSurface()); }
        @Override public void surfaceChanged(SurfaceHolder h, int format, int w, int hgt) { nativeSetBottomSurface(h.getSurface()); }
        @Override public void surfaceDestroyed(SurfaceHolder h) { nativeSetBottomSurface(null); }
        @Override public boolean dispatchKeyEvent(KeyEvent e) {
            if (e.getAction() != KeyEvent.ACTION_MULTIPLE && nativeKey(e.getKeyCode(), e.getAction() == KeyEvent.ACTION_DOWN)) return true;
            return super.dispatchKeyEvent(e);
        }
        @Override public boolean dispatchGenericMotionEvent(MotionEvent e) {
            return forwardMotion(e) || super.dispatchGenericMotionEvent(e);
        }
    }
}
