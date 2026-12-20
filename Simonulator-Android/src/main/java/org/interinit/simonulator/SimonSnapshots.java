package org.interinit.simonulator;

import android.app.AlertDialog;
import android.app.Dialog;
import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Color;
import android.os.Handler;
import android.os.Looper;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.PixelCopy;
import android.view.SurfaceView;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewConfiguration;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.text.DateFormat;
import java.util.Date;
import java.util.function.Consumer;

final class SimonSnapshots {
    private static native void requestSnapshot(int action);
    private static native int snapshotResult();
    private static final int SLOT_COUNT = 10;
    private final SimonActivity activity;
    private final SurfaceView lcd;
    private final File directory;
    private final SharedPreferences preferences;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private Dialog manager;
    private LinearLayout fixedSlot, slots;
    private boolean busy;
    private long formerDefaultTime;
    private Bitmap exitThumbnail;

    SimonSnapshots(SimonActivity activity, SurfaceView lcd) {
        this.activity = activity;
        this.lcd = lcd;
        directory = new File(activity.getFilesDir(), "sta/ibmsimon");
        preferences = activity.getSharedPreferences("snapshots", Context.MODE_PRIVATE);
    }

    void show() {
        manager = new Dialog(activity, android.R.style.Theme_Material_Light_NoActionBar);
        LinearLayout page = new LinearLayout(manager.getContext());
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(dp(18), dp(12), dp(18), 0);
        TextView title = label("快照管理器", 26, Color.BLACK);
        title.setPadding(0, dp(8), 0, dp(14));
        page.addView(title);
        fixedSlot = new LinearLayout(page.getContext());
        fixedSlot.setOrientation(LinearLayout.VERTICAL);
        page.addView(fixedSlot);
        View line = new View(page.getContext());
        line.setBackgroundColor(0xff9e9e9e);
        page.addView(line, new LinearLayout.LayoutParams(-1, dp(1)));
        ScrollView scroll = new ScrollView(page.getContext());
        slots = new LinearLayout(page.getContext());
        slots.setOrientation(LinearLayout.VERTICAL);
        slots.setShowDividers(LinearLayout.SHOW_DIVIDER_MIDDLE);
        android.util.TypedValue divider = new android.util.TypedValue();
        if (page.getContext().getTheme().resolveAttribute(android.R.attr.listDivider, divider, true)) {
            slots.setDividerDrawable(page.getContext().getDrawable(divider.resourceId));
        }
        scroll.addView(slots);
        page.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));
        manager.setContentView(page);
        manager.show();
        manager.getWindow().setLayout(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT);
        refresh();
    }

    void captureBeforeExit(Runnable exit) {
        if (busy) return;
        busy = true;
        formerDefaultTime = stateFile(0).lastModified();
        capture(image -> {
            exitThumbnail = image;
            busy = false;
            exit.run();
        });
    }

    void finishExit() {
        if (stateFile(0).lastModified() == formerDefaultTime) return;
        writeThumbnail(0, exitThumbnail);
    }

    private void refresh() {
        if (manager == null || !manager.isShowing()) return;
        fixedSlot.removeAllViews();
        fixedSlot.addView(row(0));
        slots.removeAllViews();
        for (int slot = 1; slot <= SLOT_COUNT; slot++) slots.addView(row(slot));
    }

    private View row(int slot) {
        File state = stateFile(slot);
        boolean saved = state.isFile();
        LinearLayout row = new LinearLayout(manager.getContext());
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setMinimumHeight(dp(88));
        row.setPadding(dp(6), dp(5), dp(6), dp(5));
        android.util.TypedValue highlight = new android.util.TypedValue();
        row.getContext().getTheme().resolveAttribute(android.R.attr.selectableItemBackground, highlight, true);
        row.setBackgroundResource(highlight.resourceId);
        LinearLayout details = new LinearLayout(row.getContext());
        details.setOrientation(LinearLayout.VERTICAL);
        row.addView(details, new LinearLayout.LayoutParams(0, -2, 1));
        details.addView(label(slot == 0 ? "默认槽位 · 保存并退出" : "槽位 " + slot, 16, Color.BLACK));
        details.addView(label(saved ? DateFormat.getDateTimeInstance().format(new Date(state.lastModified())) : "空白", 13, 0xff555555));
        String note = preferences.getString("note_" + slot, "");
        if (saved) {
            TextView comment = label(note.isEmpty() ? "无备注" : note, 13, 0xff555555);
            comment.setMaxLines(1);
            comment.setEllipsize(TextUtils.TruncateAt.END);
            details.addView(comment);
            registerNotePress(row, slot, note);
            ImageView picture = new ImageView(row.getContext());
            picture.setScaleType(ImageView.ScaleType.FIT_CENTER);
            picture.setContentDescription("屏幕缩略图");
            Bitmap thumbnail = BitmapFactory.decodeFile(thumbFile(slot).getPath());
            if (thumbnail != null) {
                picture.setImageBitmap(thumbnail);
                picture.setOnClickListener(v -> showThumbnail(thumbnail));
                registerNotePress(picture, slot, note);
            }
            row.addView(picture, new LinearLayout.LayoutParams(dp(36), dp(75)));
        }
        row.setOnClickListener(v -> {
            if (busy) return;
            if (state.isFile()) showActions(slot);
            else if (slot == 0) toast("请从返回菜单选择保存并退出");
            else save(slot);
        });
        return row;
    }

    private void registerNotePress(View target, int slot, String note) {
        target.setOnLongClickListener(view -> {
            if (!busy) editNote(slot, note);
            return true;
        });
        // Claim the gesture before system text-extraction overlays can take it.
        int slop = ViewConfiguration.get(target.getContext()).getScaledTouchSlop();
        target.setOnTouchListener(new View.OnTouchListener() {
            private float x, y;
            private boolean held;
            private final Runnable hold = () -> {
                held = true;
                target.cancelPendingInputEvents();
                target.setPressed(false);
                target.performLongClick();
            };

            @Override public boolean onTouch(View view, MotionEvent event) {
                switch (event.getActionMasked()) {
                    case MotionEvent.ACTION_DOWN:
                        held = false;
                        x = event.getX();
                        y = event.getY();
                        ui.postDelayed(hold, 350);
                        break;
                    case MotionEvent.ACTION_MOVE:
                        if (Math.abs(x - event.getX()) > slop || Math.abs(y - event.getY()) > slop) ui.removeCallbacks(hold);
                        break;
                    case MotionEvent.ACTION_UP:
                    case MotionEvent.ACTION_CANCEL:
                        ui.removeCallbacks(hold);
                        break;
                    default:
                        break;
                }
                return held;
            }
        });
    }

    private void showThumbnail(Bitmap thumbnail) {
        ImageView preview = new ImageView(manager.getContext());
        preview.setImageBitmap(thumbnail);
        preview.setScaleType(ImageView.ScaleType.FIT_CENTER);
        preview.setMinimumHeight(dp(320));
        new AlertDialog.Builder(manager.getContext()).setTitle("屏幕缩略图").setView(preview)
                .setPositiveButton("关闭", null).show();
    }

    private void editNote(int slot, String note) {
        EditText input = new EditText(manager.getContext());
        input.setText(note);
        input.setSelectAllOnFocus(false);
        new AlertDialog.Builder(manager.getContext()).setTitle("快照备注").setView(input)
                .setPositiveButton("保存", (d, w) -> {
                    preferences.edit().putString("note_" + slot, input.getText().toString()).apply();
                    refresh();
                }).setNegativeButton("取消", null).show();
    }

    private void showActions(int slot) {
        AlertDialog actions = new AlertDialog.Builder(manager.getContext())
                .setMessage(slot == 0 ? "默认槽位" : "槽位 " + slot)
                .setNeutralButton("取消", null)
                .setPositiveButton("读取", (d, w) -> confirm(false, () -> load(slot)))
                .setNegativeButton("删除", (d, w) -> confirm(true, () -> delete(slot))).show();
        actions.getButton(AlertDialog.BUTTON_NEGATIVE).setTextColor(0xffb00020);
    }

    private void confirm(boolean deletion, Runnable action) {
        String key = deletion ? "skip_delete" : "skip_load";
        if (preferences.getBoolean(key, false)) { action.run(); return; }
        CheckBox skip = new CheckBox(manager.getContext());
        skip.setText("下次不再提示");
        skip.setPaddingRelative(dp(18), 0, 0, 0);
        AlertDialog confirm = new AlertDialog.Builder(manager.getContext())
                .setMessage(deletion ? "确定要删除此快照吗？" : "当前未保存的状态将丢失，继续读取吗？")
                .setView(skip).setNegativeButton("取消", null)
                .setPositiveButton(deletion ? "删除" : "读取", (d, w) -> {
                    if (skip.isChecked()) preferences.edit().putBoolean(key, true).apply();
                    action.run();
                }).show();
        if (deletion) confirm.getButton(AlertDialog.BUTTON_POSITIVE).setTextColor(0xffb00020);
    }

    private void save(int slot) {
        busy = true;
        capture(image -> run(slot + 1, success -> {
            if (success) {
                writeThumbnail(slot, image);
                toast("已保存快照");
            } else toast("保存快照失败");
            refresh();
        }));
    }

    private void load(int slot) {
        busy = true;
        run(-slot - 1, success -> {
            if (success) {
                if (manager != null) manager.dismiss();
                toast("已读取快照");
            } else toast("无法读取快照，存档可能已损坏或与当前版本不兼容");
        });
    }

    private void run(int action, Consumer<Boolean> complete) {
        requestSnapshot(action);
        ui.postDelayed(new Runnable() {
            @Override public void run() {
                if (activity.isFinishing() || activity.isDestroyed()) return;
                int result = snapshotResult();
                if (result == 0) { ui.postDelayed(this, 75); return; }
                busy = false;
                complete.accept(result > 0);
            }
        }, 75);
    }

    private void delete(int slot) {
        File save = stateFile(slot);
        if (save.exists() && !save.delete()) { toast("删除快照失败"); return; }
        thumbFile(slot).delete();
        preferences.edit().remove("note_" + slot).apply();
        refresh();
    }

    private void capture(Consumer<Bitmap> result) {
        if (lcd.getWidth() <= 0 || !lcd.getHolder().getSurface().isValid()) { result.accept(null); return; }
        Bitmap image = Bitmap.createBitmap(96, 307, Bitmap.Config.ARGB_8888);
        try {
            PixelCopy.request(lcd, image, code -> result.accept(code == PixelCopy.SUCCESS ? image : null), ui);
        } catch (IllegalArgumentException ignored) { result.accept(null); }
    }

    private void writeThumbnail(int slot, Bitmap image) {
        File thumb = thumbFile(slot);
        if (image == null) { thumb.delete(); return; }
        try (FileOutputStream stream = new FileOutputStream(thumb)) {
            if (!image.compress(Bitmap.CompressFormat.PNG, 100, stream)) thumb.delete();
        } catch (IOException ignored) { thumb.delete(); }
    }

    private File stateFile(int slot) { return new File(directory, baseName(slot) + ".sta"); }
    private File thumbFile(int slot) { return new File(directory, baseName(slot) + ".png"); }
    private String baseName(int slot) { return slot == 0 ? "android-sleep" : "android-slot-" + slot; }
    private int dp(int value) { return Math.round(value * activity.getResources().getDisplayMetrics().density); }
    private void toast(String text) { Toast.makeText(activity, text, Toast.LENGTH_SHORT).show(); }

    private TextView label(String text, int size, int color) {
        TextView view = new TextView(manager.getContext());
        view.setText(text);
        view.setTextSize(size);
        view.setTextColor(color);
        return view;
    }
}
