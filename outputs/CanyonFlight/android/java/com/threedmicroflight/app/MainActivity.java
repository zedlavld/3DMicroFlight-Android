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
 *  Presentation and forwards its surface, touches and any gamepad input it receives. */
public class MainActivity extends NativeActivity {
    static { System.loadLibrary("3dmicroflight"); }

    static native void nativeSetBottomSurface(Object surface);
    static native void nativeBottomTouch(int action, float x, float y);
    static native boolean nativeKey(int keyCode, boolean down);
    static native void nativeFontAtlas(byte[] alpha, int w, int h, float[] meta);
    static native void nativeMotion(float x, float y, float z, float rz, float hatX, float hatY, float lt, float rt);

    private BottomScreen bottom;

    @Override protected void onCreate(Bundle state) {
        buildFontAtlas(); // before super.onCreate starts the native thread
        super.onCreate(state);
        LiveWeather.start(getExternalFilesDir(null));
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    }
    @Override protected void onResume() { super.onResume(); immersive(); showBottom(); }
    @Override protected void onPause() {
        if (bottom != null) { bottom.dismiss(); bottom = null; }
        super.onPause();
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
        // files/phone_layout: test the single-screen (phone) layout on a two-screen device
        if (new java.io.File(getExternalFilesDir(null), "phone_layout").exists()) return;
        DisplayManager dm = (DisplayManager) getSystemService(Context.DISPLAY_SERVICE);
        Display target = null;
        Display[] presentation = dm.getDisplays(DisplayManager.DISPLAY_CATEGORY_PRESENTATION);
        if (presentation.length > 0) target = presentation[0];
        if (target == null) for (Display d : dm.getDisplays()) if (d.getDisplayId() != Display.DEFAULT_DISPLAY) { target = d; break; }
        if (target == null) return; // single screen: the lower screen is drawn over the top one
        try { bottom = new BottomScreen(this, target); bottom.show(); }
        catch (RuntimeException e) { bottom = null; }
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
