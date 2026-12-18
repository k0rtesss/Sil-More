package com.silqh.silmore;

import android.app.AlertDialog;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.graphics.Rect;
import android.os.Build;
import android.os.Bundle;
import android.util.LongSparseArray;
import android.util.SparseArray;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLSurface;

import java.io.File;

public class SilMoreActivity extends SDLActivity {
	/** Called only after the native reset request has been durably written. */
	public boolean restartAfterProgressReset() {
		try {
			Intent restart = new Intent(this, SilMoreRestartActivity.class);
			restart.putExtra("old_pid", android.os.Process.myPid());
			restart.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
			startActivity(restart);
			return true;
		} catch (RuntimeException error) {
			android.util.Log.e("SilMore", "Could not restart after progress reset", error);
			return false;
		}
	}

	private static native void onTextInputVisibleFrameChanged();
	private static native void setTouchEventUptime(long uptimeMillis);
	private static native void confirmThumbHold(int token);
	private final LongSparseArray<Long> activeTouchDownTimes = new LongSparseArray<>();
	private SDLSurface touchSurface;

	private static long touchKey(int deviceId, int pointerId) {
		return ((long) deviceId << 32) | (pointerId & 0xffffffffL);
	}

	private void clearTouchDevice(int deviceId) {
		for (int i = activeTouchDownTimes.size() - 1; i >= 0; i--) {
			if ((int) (activeTouchDownTimes.keyAt(i) >> 32) == deviceId)
				activeTouchDownTimes.removeAt(i);
		}
	}

	private void recordTouchEdge(MotionEvent event) {
		int action = event.getActionMasked();
		int device = event.getDeviceId();
		if (action == MotionEvent.ACTION_CANCEL || action == MotionEvent.ACTION_UP) {
			clearTouchDevice(device);
			return;
		}
		if (action == MotionEvent.ACTION_DOWN)
			clearTouchDevice(device);

		int index = event.getActionIndex();
		long key = touchKey(device, event.getPointerId(index));
		if (action == MotionEvent.ACTION_POINTER_UP) {
			activeTouchDownTimes.remove(key);
			return;
		}
		int tool = event.getToolType(index);
		if ((tool == MotionEvent.TOOL_TYPE_FINGER || tool == MotionEvent.TOOL_TYPE_UNKNOWN)
				&& activeTouchDownTimes.size() < 64)
			activeTouchDownTimes.put(key, event.getEventTime());
	}

	/** The animation callback follows the UI thread's input stage. */
	public void requestThumbHoldConfirmation(int device, int pointer,
			long downTime, int token) {
		runOnUiThread(() -> {
			SDLSurface surface = touchSurface;
			if (surface == null || !surface.isAttachedToWindow()) return;
			surface.postOnAnimation(() -> {
				if (touchSurface != surface || !surface.hasWindowFocus()) return;
				Long active = activeTouchDownTimes.get(touchKey(device, pointer));
				if (active != null && active.longValue() == downTime)
					confirmThumbHold(token);
			});
		});
	}

	@Override
	protected SDLSurface createSDLSurface(Context context) {
		touchSurface = new SDLSurface(context) {
			@Override
			public boolean onTouch(View view, MotionEvent event) {
				switch (event.getActionMasked()) {
					case MotionEvent.ACTION_DOWN:
					case MotionEvent.ACTION_UP:
					case MotionEvent.ACTION_POINTER_DOWN:
					case MotionEvent.ACTION_POINTER_UP:
					case MotionEvent.ACTION_CANCEL:
						break;
					default:
						return super.onTouch(view, event);
				}
				recordTouchEdge(event);
				// SDL still owns pointer routing, touch state, and pinch gestures.
				setTouchEventUptime(event.getEventTime());
				try {
					return super.onTouch(view, event);
				} finally {
					setTouchEventUptime(0);
				}
			}
		};
		return touchSurface;
	}

	private PlayGamesAchievements playGamesAchievements;
	private PlayGamesCloudSaves playGamesCloudSaves;
	private File gameConfig;
	private volatile GameDialogText dialogText = GameDialogText.ENGLISH;

	public boolean preparePlayGamesCloudSaves(String path) {
		gameConfig = new File(path, "sil_sdl.json");
		dialogText = GameDialogText.load(getAssets(), gameConfig, dialogText);
		return playGamesCloudSaves.prepare(path);
	}

	public boolean isPlayGamesCloudSavesAvailable() {
		return playGamesCloudSaves.isConfigured();
	}

	public int checkpointPlayGamesCloudSaves(String path) {
		dialogText = GameDialogText.load(getAssets(), gameConfig, dialogText);
		playGamesCloudSaves.checkpoint(path);
		return 0;
	}

	/** JNI calls run on SDL's game thread; provider work belongs to the UI thread. */
	public void syncPlayGamesAchievements(long[] unlockedMasks) {
		runOnUiThread(() -> playGamesAchievements.sync(unlockedMasks));
	}

	public long getPlayGamesAchievementMask(int word) {
		return playGamesAchievements.unlockedMask(word);
	}

	public boolean isPlayGamesAchievementsAvailable() {
		return playGamesAchievements.isConfigured();
	}

	public boolean showPlayGamesAchievements() {
		if (!playGamesAchievements.isConfigured()) return false;
		dialogText = GameDialogText.load(getAssets(), gameConfig, dialogText);
		runOnUiThread(() -> playGamesAchievements.show());
		return true;
	}

	// Native text panels use the measured visible area, including the IME.
	public int getTextInputVisibleBottom() {
		View decor = getWindow().getDecorView();
		Rect visible = new Rect();
		int[] location = new int[2];
		decor.getWindowVisibleDisplayFrame(visible);
		decor.getLocationOnScreen(location);
		return Math.max(0, Math.min(decor.getHeight(), visible.bottom - location[1]));
	}

	@Override
	protected void messageboxCreateAndShow(Bundle args) {
		GameDialogText text = dialogText;
		String title = text.text(args.getString("title"));
		if (!text.text("Choose Orientation").equals(title)
				&& !text.text("Choose Font Size").equals(title)) {
			super.messageboxCreateAndShow(args);
			return;
		}

		// These choices precede the game renderer and its font settings.
		// Fit scalable Android text to the dialog's actual screen constraints.
		int padding = Math.round(20 * getResources().getDisplayMetrics().density);
		AlertDialog dialog = new AlertDialog.Builder(this).create();
		dialog.setCancelable(false);
		dialog.setOnDismissListener(unused -> {
			synchronized (messageboxSelection) {
				messageboxSelection.notify();
			}
		});

		LinearLayout content = new LinearLayout(this) {
			@Override
			protected void onMeasure(int widthSpec, int heightSpec) {
				TextView heading = (TextView) getChildAt(0);
				TextView message = (TextView) getChildAt(1);
				int naturalHeight = View.MeasureSpec.makeMeasureSpec(
						0, View.MeasureSpec.UNSPECIFIED);
				int availableHeight = View.MeasureSpec.getMode(heightSpec)
						== View.MeasureSpec.UNSPECIFIED ? Integer.MAX_VALUE
						: View.MeasureSpec.getSize(heightSpec);
				// Start large on every measure so rotation can enlarge text again.
				// Only text scales; native button dimensions stay unchanged.
				for (float bodySp = 22; bodySp >= 1; bodySp -= 0.5f) {
					heading.setTextSize(TypedValue.COMPLEX_UNIT_SP, bodySp * 26 / 22);
					message.setTextSize(TypedValue.COMPLEX_UNIT_SP, bodySp);
					super.onMeasure(widthSpec, naturalHeight);
					if (getMeasuredHeight() <= availableHeight) break;
				}
				super.onMeasure(widthSpec, heightSpec);
			}
		};
		content.setOrientation(LinearLayout.VERTICAL);
		content.setPadding(padding, padding, padding, padding);
		TextView heading = new TextView(this);
		heading.setText(title);
		heading.setTextSize(TypedValue.COMPLEX_UNIT_SP, 26);
		heading.setPadding(0, 0, 0, padding);
		content.addView(heading);
		TextView message = new TextView(this);
		message.setText(text.text(args.getString("message")));
		message.setTextSize(TypedValue.COMPLEX_UNIT_SP, 22);
		message.setPadding(0, 0, 0, padding);
		content.addView(message);

		int[] ids = args.getIntArray("buttonIds");
		int[] flags = args.getIntArray("buttonFlags");
		String[] labels = args.getStringArray("buttonTexts");
		SparseArray<Button> keys = new SparseArray<>();
		LinearLayout buttons = new LinearLayout(this);
		buttons.setOrientation(LinearLayout.HORIZONTAL);
		buttons.setGravity(Gravity.CENTER);
		for (int i = 0; i < labels.length; i++) {
			final int id = ids[i];
			Button button = new Button(this);
			button.setText(text.text(labels[i]));
			button.setOnClickListener(view -> {
				messageboxSelection[0] = id;
				dialog.dismiss();
			});
			if ((flags[i] & 1) != 0) keys.put(KeyEvent.KEYCODE_ENTER, button);
			if ((flags[i] & 2) != 0) keys.put(KeyEvent.KEYCODE_ESCAPE, button);
			buttons.addView(button);
		}
		content.addView(buttons);
		dialog.setView(content);
		dialog.setOnKeyListener((unused, keyCode, event) -> {
			Button button = keys.get(keyCode);
			if (button == null) return false;
			if (event.getAction() == KeyEvent.ACTION_UP) button.performClick();
			return true;
		});
		dialog.show();
	}

	private volatile int gameRequestedOrientation =
			ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED;

	@Override
	protected void onCreate(Bundle savedInstanceState) {
		playGamesAchievements = new PlayGamesAchievements(this, key -> dialogText.text(key));
		playGamesCloudSaves = new PlayGamesCloudSaves(this, key -> dialogText.text(key),
				() -> dialogText.dateFormat());
		super.onCreate(savedInstanceState);
		applyFullscreenLayout();
		getWindow().getDecorView().getViewTreeObserver().addOnGlobalLayoutListener(
				() -> onTextInputVisibleFrameChanged());
	}

	@Override
	protected void onResume() {
		super.onResume();
		playGamesAchievements.onResume();
		playGamesCloudSaves.onResume();
		applyFullscreenLayout();
		applyGameOrientation();
	}

	@Override
	protected void onPause() {
		activeTouchDownTimes.clear();
		playGamesCloudSaves.onPause();
		playGamesAchievements.onPause();
		super.onPause();
	}

	@Override
	protected void onDestroy() {
		touchSurface = null;
		playGamesCloudSaves.onDestroy();
		super.onDestroy();
	}

	@Override
	public void onWindowFocusChanged(boolean hasFocus) {
		super.onWindowFocusChanged(hasFocus);
		if (hasFocus) {
			applyFullscreenLayout();
		}
	}

	@Override
	public void setOrientationBis(int w, int h, boolean resizable, String hint) {
		int orientation = getGameOrientationFromHint(hint);

		if (orientation != ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED) {
			requestGameOrientation(
					orientation == ActivityInfo.SCREEN_ORIENTATION_USER_PORTRAIT);
		} else if (gameRequestedOrientation !=
				ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED) {
			applyGameOrientation();
		} else {
			super.setOrientationBis(w, h, resizable, hint);
		}
	}

    /** Called from native code after it updates SDL_HINT_ORIENTATIONS. */
    public void requestGameOrientation(final boolean portrait) {
		gameRequestedOrientation = portrait
				? ActivityInfo.SCREEN_ORIENTATION_USER_PORTRAIT
				: ActivityInfo.SCREEN_ORIENTATION_USER_LANDSCAPE;
		applyGameOrientation();
    }

	private int getGameOrientationFromHint(String hint) {
		if (hint == null) {
			return ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED;
		}

		boolean landscape = hint.contains("LandscapeLeft")
				|| hint.contains("LandscapeRight");
		boolean portrait = hint.contains("Portrait");

		if (landscape == portrait) {
			return ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED;
		}
		return portrait
				? ActivityInfo.SCREEN_ORIENTATION_USER_PORTRAIT
				: ActivityInfo.SCREEN_ORIENTATION_USER_LANDSCAPE;
	}

	private void applyGameOrientation() {
		final int orientation = gameRequestedOrientation;
		if (orientation == ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED) {
			return;
		}

        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                setRequestedOrientation(orientation);
            }
        });
	}

	private void applyFullscreenLayout() {
		View decorView = getWindow().getDecorView();

		if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
			WindowManager.LayoutParams attrs = getWindow().getAttributes();
			attrs.layoutInDisplayCutoutMode =
					Build.VERSION.SDK_INT >= Build.VERSION_CODES.R
							? WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS
							: WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
			getWindow().setAttributes(attrs);
		}

		if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
			getWindow().setDecorFitsSystemWindows(false);
			WindowInsetsController controller = decorView.getWindowInsetsController();
			if (controller != null) {
				controller.hide(WindowInsets.Type.statusBars() | WindowInsets.Type.navigationBars());
				controller.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
			}
		} else {
			decorView.setSystemUiVisibility(
					View.SYSTEM_UI_FLAG_FULLSCREEN
							| View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
							| View.SYSTEM_UI_FLAG_LAYOUT_STABLE
							| View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
							| View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
							| View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
			getWindow().addFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN);
		}
	}

	@Override
	protected String[] getLibraries() {
		return new String[] { "SDL3", "main" };
	}
}
