package org.interinit.simonulator;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ContentResolver;
import android.content.Context;
import android.content.SharedPreferences;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import android.widget.Toast;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Spinner;
import android.widget.ArrayAdapter;

import java.io.IOException;
import java.util.List;
import java.util.UUID;

/** The case's card slot and 33-pin connector control the actual MAME devices. */
public final class SimonCaseHardware {
    private static final int PICK_CARD = 0x5343;
    private static final int SLOT = 1, MOUNTED = 2, BUSY = 4;
    private static final int DOCK = 3;
    private static final String[] CONNECTORS = {"RJ11 电话线适配器", "外置键盘", "虚拟同步座"};
    private final Activity activity;
    private String cardError;
    private SimonSyncLink syncLink;
    private final Handler ui = new Handler(Looper.getMainLooper());

    public SimonCaseHardware(Activity activity) {
        this.activity = activity;
    }

    public static native int lights();
    private static native int status();
    private static native String cardName();
    // The native queue takes ownership of the descriptor even on rejection.
    private static native boolean insert(int fd, String name);
    private static native void startupCard(int fd, String label);
    private static native boolean change(int connector);
    private static native boolean setSyncDock(int mode);
    private static native String takeResult();

    private static final int CARD_GRANTS = Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION;

    static void restoreCard(Context context, List<String> arguments) {
        SharedPreferences saved = context.getSharedPreferences("card", Context.MODE_PRIVATE);
        String uri = saved.getString("uri", null);
        if (uri == null) return;
        try (ParcelFileDescriptor file = context.getContentResolver().openFileDescriptor(Uri.parse(uri), "rw")) {
            if (file == null) throw new IOException("无法打开卡镜像");
            int fd = file.detachFd();
            startupCard(fd, saved.getString("label", "SRAM"));
            arguments.add("-sram");
            arguments.add("/proc/self/fd/" + fd);
        } catch (IOException | SecurityException e) {
            new Handler(Looper.getMainLooper()).post(() -> Toast.makeText(context,
                    "上次使用的存储卡现不可访问，请重新选择镜像。", Toast.LENGTH_LONG).show());
        }
    }

    private void forgetCard() {
        SharedPreferences saved = activity.getSharedPreferences("card", Context.MODE_PRIVATE);
        String uri = saved.getString("uri", null);
        saved.edit().clear().apply();
        if (uri != null) {
            try { activity.getContentResolver().releasePersistableUriPermission(Uri.parse(uri), CARD_GRANTS); }
            catch (SecurityException ignored) { /* The provider may already have revoked access. */ }
        }
    }

    public void showCard() {
        int state = status();
        if ((state & BUSY) != 0) { toast("正在操作存储卡或配件"); return; }
        if ((state & SLOT) == 0) { toast("SRAM 卡槽尚未就绪"); return; }
        AlertDialog.Builder menu = new AlertDialog.Builder(activity).setTitle("PC 卡槽");
        if ((state & MOUNTED) != 0) {
            menu.setMessage(cardName()).setPositiveButton("拔出并保存", (d, w) -> finish(change(-1), () -> { if ((status() & MOUNTED) == 0) forgetCard(); }));
        } else {
            menu.setMessage((cardError == null ? "" : cardError + "\n\n") +
                    "未插卡。选择可写的 SRAM 原始卡镜像。默认卡型为 1.8 MB（1,835,008 字节）。")
                    .setPositiveButton("选择镜像", (d, w) -> {
                        Intent pick = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
                                .setType("*/*").addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION |
                                        Intent.FLAG_GRANT_WRITE_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
                        activity.startActivityForResult(pick, PICK_CARD);
                    });
        }
        menu.setNegativeButton("取消", null).show();
    }

    public void ejectCard() {
        int state = status();
        if ((state & BUSY) != 0) { toast("正在操作存储卡或配件"); return; }
        if ((state & MOUNTED) == 0) { toast("PC 卡槽没有已插入的卡"); return; }
        new AlertDialog.Builder(activity).setTitle("弹出 PC 卡")
                .setMessage("保存并弹出 " + cardName() + "？")
                .setPositiveButton("弹出", (dialog, which) -> finish(change(-1), () -> {
                    if ((status() & MOUNTED) == 0) forgetCard();
                })).setNegativeButton("取消", null).show();
    }

    void toggleDock() {
        if ((status() >> 3) - 1 == DOCK) finish(setSyncDock(-1), this::refreshSyncBridge);
        else attachDock();
    }

    void applySyncSettings() {
        if ((status() >> 3) - 1 == DOCK) attachDock();
    }

    static String syncCode(SharedPreferences settings) {
        String code = settings.getString("syncCode", "");
        if (code.isEmpty()) {
            code = UUID.randomUUID().toString().replace("-", "");
            settings.edit().putString("syncCode", code).apply();
        }
        return code;
    }

    private void attachDock() {
        SharedPreferences settings = activity.getSharedPreferences("switch", Context.MODE_PRIVATE);
        boolean wireless = settings.getBoolean("syncWireless", false);
        if (wireless && settings.getString("address", "").isEmpty()) {
            toast("请先在连接设置中填写无线同步的交换机地址");
            if ((status() >> 3) - 1 == DOCK) finish(setSyncDock(-1), this::refreshSyncBridge);
            return;
        }
        finish(setSyncDock(wireless ? 1 : 0), this::refreshSyncBridge);
    }

    private void refreshSyncBridge() {
        stopSyncBridge();
        SharedPreferences settings = activity.getSharedPreferences("switch", Context.MODE_PRIVATE);
        if ((status() >> 3) - 1 == DOCK && settings.getBoolean("syncWireless", false)) {
            syncLink = new SimonSyncLink(settings.getString("address", ""),
                    Integer.parseInt(settings.getString("port", "5555")), syncCode(settings));
        }
    }

    void stopSyncBridge() {
        if (syncLink != null) syncLink.stop();
        syncLink = null;
    }

    private int connectorChoice(int connector) {
        if (connector == DOCK) return 2;
        return connector == 2 ? 0 : 1;
    }

    private void chooseConnector(int item, int current) {
        if (item == connectorChoice(current) && current > 0) return;
        if (item == 2) attachDock();
        else finish(change(item == 0 ? 2 : 1), this::refreshSyncBridge);
    }

    public void showConnector() {
        int state = status();
        int selected = (state >> 3) - 1;
        if (selected < 0) { toast("配件接口尚未就绪"); return; }
        if ((state & BUSY) != 0) { toast("正在操作存储卡或配件"); return; }
        new AlertDialog.Builder(activity).setTitle("33针接口")
                .setSingleChoiceItems(CONNECTORS, connectorChoice(selected), (d, item) -> {
                    d.dismiss();
                    chooseConnector(item, selected);
                }).setNegativeButton("取消", null).show();
    }

    public void showAccessories() {
        android.content.SharedPreferences preferences = activity.getSharedPreferences("accessories", Context.MODE_PRIVATE);
        LinearLayout content = new LinearLayout(activity);
        content.setOrientation(LinearLayout.VERTICAL);
        int padding = Math.round(20 * activity.getResources().getDisplayMetrics().density);
        content.setPadding(padding, 0, padding, 0);
        TextView card = new TextView(activity);
        card.setText("PC卡镜像名: " + ((status() & MOUNTED) != 0 ? cardName() : "未选择"));
        content.addView(card);
        android.widget.Button choose = new android.widget.Button(activity);
        choose.setText("选择镜像");
        choose.setOnClickListener(v -> showCard());
        content.addView(choose);
        spinner(content, "SRAM备用电池状态", new String[]{"满电", "低电量"},
                preferences.getInt("backupBattery", 0), item ->
                        preferences.edit().putInt("backupBattery", item).apply());
        int current = (status() >> 3) - 1;
        spinner(content, "33针接口", CONNECTORS, connectorChoice(current), item ->
                chooseConnector(item, (status() >> 3) - 1));
        spinner(content, "电池电池状态", new String[]{"满电", "低电量"},
                preferences.getInt("mainBattery", 0), item -> {
                    preferences.edit().putInt("mainBattery", item).apply();
                    SimonActivity.setBatteryOverride(item);
                });
        android.widget.ScrollView scroll = new android.widget.ScrollView(activity);
        scroll.addView(content);
        new AlertDialog.Builder(activity).setTitle("配件管理").setView(scroll)
                .setPositiveButton("完成", null).show();
    }

    private void spinner(LinearLayout parent, String title, String[] values, int selected,
            java.util.function.IntConsumer changed) {
        TextView label = new TextView(activity);
        label.setText(title);
        parent.addView(label);
        Spinner spinner = new Spinner(activity);
        spinner.setAdapter(new ArrayAdapter<>(activity, android.R.layout.simple_spinner_dropdown_item, values));
        parent.addView(spinner);
        spinner.setSelection(selected);
        spinner.setOnItemSelectedListener(new android.widget.AdapterView.OnItemSelectedListener() {
            private boolean initialized;
            @Override public void onItemSelected(android.widget.AdapterView<?> parent, android.view.View view, int position, long id) {
                if (initialized) changed.accept(position);
                initialized = true;
            }
            @Override public void onNothingSelected(android.widget.AdapterView<?> parent) { }
        });
    }

    public boolean onActivityResult(int requestCode, int resultCode, Intent data) {
        if (requestCode != PICK_CARD) return false;
        if (resultCode != Activity.RESULT_OK || data == null || data.getData() == null) return true;
        Uri uri = data.getData();
        new Thread(() -> {
            ContentResolver resolver = activity.getContentResolver();
            try (ParcelFileDescriptor card = resolver.openFileDescriptor(uri, "rw")) {
                if (card == null) throw new IOException("无法打开此文件");
                String label = uri.getLastPathSegment();
                try (Cursor cursor = resolver.query(uri, new String[]{OpenableColumns.DISPLAY_NAME}, null, null, null)) {
                    if (cursor != null && cursor.moveToFirst()) label = cursor.getString(0);
                }
                String name = label == null ? "SRAM" : label;
                if (!activity.isDestroyed()) {
                    boolean queued = insert(card.detachFd(), name);
                    ui.post(() -> finish(queued, () -> {
                        if ((status() & MOUNTED) == 0) return;
                        try {
                            resolver.takePersistableUriPermission(uri, CARD_GRANTS);
                            activity.getSharedPreferences("card", Context.MODE_PRIVATE).edit()
                                    .putString("uri", uri.toString()).putString("label", name).apply();
                        } catch (SecurityException e) {
                            toast("此文件提供方仅授予临时访问权限，下次启动时须重新插卡。");
                        }
                    }));
                }
            } catch (IOException | SecurityException e) {
                ui.post(() -> {
                    cardError = "无法打开可写镜像：" + e.getLocalizedMessage();
                    toast(cardError);
                });
            }
        }, "Simon card picker").start();
        return true;
    }

    private void finish(boolean queued, Runnable completed) {
        if (!queued) { toast("设备状态已改变，请重新打开配件菜单"); return; }
        ui.postDelayed(new Runnable() {
            @Override public void run() {
                if (activity.isDestroyed() || activity.isFinishing()) return;
                String result = takeResult();
                if (result != null) {
                    if (completed != null) completed.run();
                    cardError = result.startsWith("插卡失败") || result.startsWith("文件提供方") ? result : null;
                    toast(result);
                }
                else if ((status() & BUSY) != 0) ui.postDelayed(this, 100);
            }
        }, 100);
    }

    private void toast(String text) {
        if (!activity.isDestroyed()) Toast.makeText(activity, text, Toast.LENGTH_LONG).show();
    }
}
