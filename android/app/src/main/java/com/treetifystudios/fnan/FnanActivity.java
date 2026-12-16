package com.treetifystudios.fnan;

import android.app.NativeActivity;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.graphics.Insets;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.os.Build;
import android.os.Bundle;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.os.VibratorManager;
import android.util.DisplayMetrics;
import android.view.Display;
import android.view.DisplayCutout;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

public class FnanActivity extends NativeActivity {
    private AudioManager audioManager;
    private AudioFocusRequest focusRequest;
    private boolean noisyReceiverRegistered = false;

    private final AudioManager.OnAudioFocusChangeListener audioFocusListener = focusChange -> {
        // SFML NativeActivity lifecycle handles pause/resume cleanly on focus/audio changes
    };

    private final BroadcastReceiver becomingNoisyReceiver = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            if (AudioManager.ACTION_AUDIO_BECOMING_NOISY.equals(intent.getAction())) {
                // Headphone / Bluetooth disconnect: re-request clean audio routing on resume
                requestAudioFocus();
            }
        }
    };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setVolumeControlStream(AudioManager.STREAM_MUSIC);
        audioManager = (AudioManager) getSystemService(Context.AUDIO_SERVICE);
        configureImmersiveWindow();
        requestAudioFocus();
    }

    @Override
    protected void onResume() {
        super.onResume();
        configureImmersiveWindow();
        requestAudioFocus();
        if (!noisyReceiverRegistered) {
            IntentFilter filter = new IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY);
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                registerReceiver(becomingNoisyReceiver, filter, Context.RECEIVER_NOT_EXPORTED);
            } else {
                registerReceiver(becomingNoisyReceiver, filter);
            }
            noisyReceiverRegistered = true;
        }
    }

    @Override
    protected void onPause() {
        if (noisyReceiverRegistered) {
            try {
                unregisterReceiver(becomingNoisyReceiver);
            } catch (IllegalArgumentException ignored) {
            }
            noisyReceiverRegistered = false;
        }
        abandonAudioFocus();
        super.onPause();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            configureImmersiveWindow();
        }
    }

    // Called from C++ PlatformAndroid.cpp via JNI
    public void configureImmersiveWindow() {
        runOnUiThread(() -> {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
                WindowManager.LayoutParams lp = getWindow().getAttributes();
                lp.layoutInDisplayCutoutMode =
                        WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
                getWindow().setAttributes(lp);
            }

            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                getWindow().setDecorFitsSystemWindows(false);
                WindowInsetsController controller = getWindow().getInsetsController();
                if (controller != null) {
                    controller.hide(WindowInsets.Type.statusBars() | WindowInsets.Type.navigationBars());
                    controller.setSystemBarsBehavior(
                            WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                }
            } else {
                @SuppressWarnings("deprecation")
                int flags = View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                        | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                        | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_FULLSCREEN;
                getWindow().getDecorView().setSystemUiVisibility(flags);
            }
        });
    }

    // Called from C++ PlatformAndroid.cpp via JNI
    public void setKeepScreenOn(final boolean keepOn) {
        runOnUiThread(() -> {
            if (keepOn) {
                getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            } else {
                getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            }
        });
    }

    // Called from C++ PlatformAndroid.cpp via JNI
    public void requestAudioFocus() {
        if (audioManager == null) return;
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            AudioAttributes attrs = new AudioAttributes.Builder()
                    .setUsage(AudioAttributes.USAGE_GAME)
                    .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION)
                    .build();
            focusRequest = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                    .setAudioAttributes(attrs)
                    .setAcceptsDelayedFocusGain(true)
                    .setOnAudioFocusChangeListener(audioFocusListener)
                    .build();
            audioManager.requestAudioFocus(focusRequest);
        } else {
            @SuppressWarnings("deprecation")
            int unused = audioManager.requestAudioFocus(
                    audioFocusListener, AudioManager.STREAM_MUSIC, AudioManager.AUDIOFOCUS_GAIN);
        }
    }

    private void abandonAudioFocus() {
        if (audioManager == null) return;
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            if (focusRequest != null) {
                audioManager.abandonAudioFocusRequest(focusRequest);
            }
        } else {
            @SuppressWarnings("deprecation")
            int unused = audioManager.abandonAudioFocus(audioFocusListener);
        }
    }

    // Called from C++ PlatformAndroid.cpp via JNI
    public float[] getSafeAreaInsetsNormalized() {
        float[] res = new float[]{0f, 0f, 0f, 0f};
        try {
        View decor = getWindow() != null ? getWindow().getDecorView() : null;
        if (decor == null) return res;
        int w = decor.getWidth();
        int h = decor.getHeight();
        if (w <= 1 || h <= 1) return res;

        int left = 0, right = 0, top = 0, bottom = 0;
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            WindowInsets wi = decor.getRootWindowInsets();
            if (wi != null) {
                DisplayCutout cutout = wi.getDisplayCutout();
                if (cutout != null) {
                    left = Math.max(left, cutout.getSafeInsetLeft());
                    right = Math.max(right, cutout.getSafeInsetRight());
                    top = Math.max(top, cutout.getSafeInsetTop());
                    bottom = Math.max(bottom, cutout.getSafeInsetBottom());
                }
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                    Insets sysGest = wi.getInsets(WindowInsets.Type.systemGestures());
                    bottom = Math.max(bottom, Math.min(sysGest.bottom, h / 14));
                }
            }
        }
        res[0] = Math.min(0.12f, (float) left / (float) w);
        res[1] = Math.min(0.12f, (float) right / (float) w);
        res[2] = Math.min(0.12f, (float) top / (float) h);
        res[3] = Math.min(0.12f, (float) bottom / (float) h);
        } catch (Throwable ignored) {}
        return res;
    }

    // Called from C++ PlatformAndroid.cpp via JNI
    public void triggerHaptic(int kind) {
        Vibrator vibrator = null;
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            VibratorManager vm = (VibratorManager) getSystemService(Context.VIBRATOR_MANAGER_SERVICE);
            if (vm != null) vibrator = vm.getDefaultVibrator();
        } else {
            @SuppressWarnings("deprecation")
            Vibrator v = (Vibrator) getSystemService(Context.VIBRATOR_SERVICE);
            vibrator = v;
        }
        if (vibrator == null || !vibrator.hasVibrator()) return;

        long durationMs;
        int amplitude;
        switch (kind) {
            case 0: // Light
                durationMs = 12;
                amplitude = 70;
                break;
            case 1: // Medium
                durationMs = 26;
                amplitude = 140;
                break;
            case 2: // Heavy
                durationMs = 45;
                amplitude = 210;
                break;
            default: // Jumpscare
                durationMs = 120;
                amplitude = 255;
                break;
        }

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            vibrator.vibrate(VibrationEffect.createOneShot(durationMs, amplitude));
        } else {
            @SuppressWarnings("deprecation")
            long ms = durationMs;
            vibrator.vibrate(ms);
        }
    }

    // Called from C++ PlatformAndroid.cpp via JNI
    public float getDisplayDensity() {
        DisplayMetrics dm = getResources().getDisplayMetrics();
        return dm != null ? Math.max(1.0f, dm.density) : 2.0f;
    }

    // Called from C++ PlatformAndroid.cpp via JNI
    public int[] getRealDisplaySize() {
        DisplayMetrics dm = new DisplayMetrics();
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            android.view.WindowMetrics wm = getWindowManager().getCurrentWindowMetrics();
            return new int[]{wm.getBounds().width(), wm.getBounds().height()};
        } else {
            @SuppressWarnings("deprecation")
            Display display = getWindowManager().getDefaultDisplay();
            if (display != null) {
                @SuppressWarnings("deprecation")
                boolean ignored = true;
                display.getRealMetrics(dm);
                return new int[]{dm.widthPixels, dm.heightPixels};
            }
        }
        return new int[]{1920, 1080};
    }
}
