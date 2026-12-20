package org.interinit.simonulator;

import android.Manifest;
import android.app.AlertDialog;
import android.content.Context;
import android.content.BroadcastReceiver;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.res.ColorStateList;
import android.content.pm.PackageManager;
import android.os.BatteryManager;
import android.os.Bundle;
import android.os.Build;
import android.os.SystemClock;
import android.graphics.Color;
import android.graphics.Rect;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowInsets;
import android.widget.ArrayAdapter;
import android.widget.ImageButton;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.RelativeLayout;
import android.widget.Spinner;
import android.widget.TextView;
import android.widget.Toast;
import android.window.OnBackInvokedCallback;
import android.window.OnBackInvokedDispatcher;
import java.util.ArrayList;
import java.util.Arrays;
import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLSurface;

public class SimonActivity extends SDLActivity {
    // Matches the bounds of the "Simon Android" view in ibmsimon.lay.
    static final int LCD_WIDTH = 200, LCD_HEIGHT = 640;
    static native void setHostBatteryLow(boolean low);
    static native void setBatteryOverride(int value);
    private static native void setHostRecordingAllowed(boolean allowed);
    private static native void requestAppAction(int action);
    private static native void requestContrastReset();
    private static native String pollNotice();
    static native boolean mameMenuActive();
    private BroadcastReceiver batteryReceiver;
    private Runnable unregisterBack;
    private AlertDialog appMenu;
    private TextView menuNumbers;
    private int menuNumber = -1;
    private TextView sizeHint;
    private boolean fillHeight;
    private final Rect safeInsets = new Rect();
    private SimonCaseHardware hardware;
    private SwitchBridge switchBridge;
    private SimonSnapshots snapshots;
    private View powerLight, phoneLight, glass;
    private ImageButton power, cardEject, contrastReset, syncDock;
    private int lastLights = -1;
    private boolean exitRequested;
    private static native void setPen(int x, int y, boolean down);
    private static native void setSideButtons(int buttons);
    private static final int PHONE_IN_CALL = 1 << 27;
    private static final int SYNC_DOCKED = 1 << 28;
    private static final int CONTRAST_RESET_DONE = 1 << 29;
    private static final long SIDE_INDICATOR_MIN_MS = 180;
    private static final float SIDE_INDICATOR_IDLE_ALPHA = 0.32f;
    private int sideButtons;
    private final SideButton volumeUp = new SideButton(2);
    private final SideButton volumeDown = new SideButton(4);
    private final Runnable releasePower = () -> onNativeKeyUp(KeyEvent.KEYCODE_F10);
    private final Runnable updateLights = new Runnable() {
        @Override public void run() {
            if (appMenu != null && appMenu.isShowing()) updateMenuNumbers();
            int lights = SimonCaseHardware.lights();
            if (lastLights != lights) {
                if (lastLights < 0 || ((lastLights ^ lights) & SYNC_DOCKED) != 0) {
                    boolean docked = (lights & SYNC_DOCKED) != 0;
                    syncDock.setImageResource(docked ? R.drawable.ic_simon_sync_on : R.drawable.ic_simon_sync_off);
                    syncDock.setContentDescription(docked ? "断开虚拟同步座" : "接入虚拟同步座");
                }
                if (lastLights >= 0 && ((lastLights ^ lights) & CONTRAST_RESET_DONE) != 0) {
                    Toast.makeText(SimonActivity.this, "已恢复默认对比度", Toast.LENGTH_SHORT).show();
                }
                phoneLight.setBackgroundColor((lights & 2) != 0 ? 0xffff9410 : 0xff3b240c);
                powerLight.setBackgroundColor((lights & 1) != 0 ? 0xff21e840 : 0xff10371a);
                glass.setBackgroundColor(0xff000000 | ((lights >>> 3) & 0x00ffffff));
                if (switchBridge != null) switchBridge.setPhonePower((lights & 2) != 0);
                lastLights = lights;
            }
            String notice = pollNotice();
            if (notice != null) Toast.makeText(SimonActivity.this, notice, Toast.LENGTH_SHORT).show();
            mLayout.postDelayed(this, 100);
        }
    };

    private class SideButton {
        private final int mask;
        private ImageView indicator;
        private long pressedAt;
        private boolean inCall;
        private final Runnable release = this::releaseButton;
        private final Runnable dim = this::dimIndicator;

        SideButton(int mask) {
            this.mask = mask;
        }

        void addIndicator(boolean pointsDown, String description) {
            indicator = new ImageView(SimonActivity.this);
            indicator.setImageResource(R.drawable.ic_simon_key_indicator);
            if (pointsDown) indicator.setRotation(180);
            indicator.setContentDescription(description);
            dimIndicator();
            mLayout.addView(indicator);
        }

        void down() {
            mLayout.removeCallbacks(release);
            mLayout.removeCallbacks(dim);
            pressedAt = SystemClock.uptimeMillis();
            inCall = (SimonCaseHardware.lights() & PHONE_IN_CALL) != 0;
            sideButtons |= mask;
            setSideButtons(sideButtons);
            indicator.setAlpha(1.0f);
        }

        void up(boolean canceled) {
            long held = SystemClock.uptimeMillis() - pressedAt;
            // Give PHONE.EXE one polling window to see a quick Android press.
            long releaseDelay = inCall && !canceled ? 550 - held : 0;
            if (releaseDelay > 0) mLayout.postDelayed(release, releaseDelay);
            else releaseButton();

            // A quick tap is still visible, even when Android delivers both
            // key events in one display frame. A hold stays lit until release.
            long dimDelay = canceled ? 0 : SIDE_INDICATOR_MIN_MS - held;
            if (dimDelay > 0) mLayout.postDelayed(dim, dimDelay);
            else dimIndicator();
        }

        void clear() {
            mLayout.removeCallbacks(release);
            mLayout.removeCallbacks(dim);
            releaseButton();
            dimIndicator();
        }

        private void dimIndicator() {
            indicator.setAlpha(SIDE_INDICATOR_IDLE_ALPHA);
        }

        private void releaseButton() {
            sideButtons &= ~mask;
            setSideButtons(sideButtons);
        }
    }

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (mBrokenLibraries) return;
        setBatteryOverride(getSharedPreferences("accessories", MODE_PRIVATE).getInt("mainBattery", 0));
        // SDL initially requests a decorated window. Enter immersive mode
        // before sizing the surface, including on exactly 640-pixel panels.
        setWindowStyle(true);
        hardware = new SimonCaseHardware(this);
        installControls();
        if (Build.VERSION.SDK_INT >= 33) {
            unregisterBack = GestureBack.register(this);
        }
        batteryReceiver = new BroadcastReceiver() {
            @Override public void onReceive(Context context, Intent intent) {
                updateBatteryLevel(intent);
            }
        };
        IntentFilter filter = new IntentFilter(Intent.ACTION_BATTERY_CHANGED);
        Intent current = registerReceiver(batteryReceiver, filter);
        if (current != null) updateBatteryLevel(current);
    }

    private static class GestureBack {
        static Runnable register(SimonActivity owner) {
            OnBackInvokedCallback callback = owner::openMenu;
            OnBackInvokedDispatcher dispatcher = owner.getOnBackInvokedDispatcher();
            dispatcher.registerOnBackInvokedCallback(OnBackInvokedDispatcher.PRIORITY_DEFAULT, callback);
            return () -> dispatcher.unregisterOnBackInvokedCallback(callback);
        }
    }

    private void installControls() {
        snapshots = new SimonSnapshots(this, mSurface);
        fillHeight = getSharedPreferences("display", MODE_PRIVATE).getBoolean("fillHeight", false);
        mLayout.setBackgroundColor(Color.BLACK);
        sizeHint = new TextView(this);
        sizeHint.setText("请扩大窗口，或在返回菜单中选择铺满高度");
        sizeHint.setTextColor(Color.WHITE);
        sizeHint.setGravity(Gravity.CENTER);
        mLayout.addView(sizeHint, new RelativeLayout.LayoutParams(-1, -1));
        glass = new View(this);
        mLayout.addView(glass, 0);
        power = addCaseButton(R.drawable.ic_simon_power, "Simon 电源", () -> {
            mLayout.removeCallbacks(releasePower);
            onNativeKeyDown(KeyEvent.KEYCODE_F10);
            mLayout.postDelayed(releasePower, 100);
        });
        cardEject = addCaseButton(R.drawable.ic_pc_card_eject, "PC卡弹出", () -> hardware.ejectCard());
        contrastReset = addCaseButton(R.drawable.ic_simon_contrast, "恢复默认对比度", () -> {
            requestContrastReset();
            if (lastLights >= 0 && (lastLights & 1) == 0) {
                Toast.makeText(this, "Simon 唤醒后将恢复默认对比度", Toast.LENGTH_SHORT).show();
            }
        });
        syncDock = addCaseButton(R.drawable.ic_simon_sync_off, "接入虚拟同步座", () -> hardware.toggleDock());
        phoneLight = new View(this);
        phoneLight.setContentDescription("电话电源指示灯");
        powerLight = new View(this);
        powerLight.setContentDescription("整机电源指示灯");
        mLayout.addView(phoneLight);
        mLayout.addView(powerLight);
        volumeUp.addIndicator(false, "音量上键输入指示");
        volumeDown.addIndicator(true, "音量下键输入指示");
        mLayout.setOnApplyWindowInsetsListener((view, insets) -> {
            if (Build.VERSION.SDK_INT >= 30) {
                android.graphics.Insets safe = insets.getInsets(
                        WindowInsets.Type.displayCutout() | WindowInsets.Type.systemBars());
                safeInsets.set(safe.left, safe.top, safe.right, safe.bottom);
            } else if (Build.VERSION.SDK_INT >= 28 && insets.getDisplayCutout() != null) {
                android.view.DisplayCutout cutout = insets.getDisplayCutout();
                safeInsets.set(cutout.getSafeInsetLeft(), cutout.getSafeInsetTop(),
                        cutout.getSafeInsetRight(), cutout.getSafeInsetBottom());
            } else safeInsets.setEmpty();
            sizeControls(view.getWidth(), view.getHeight());
            return insets;
        });
        mLayout.requestApplyInsets();
        mLayout.addOnLayoutChangeListener((v, l, t, r, b, oldL, oldT, oldR, oldB) -> {
            if (r - l != oldR - oldL || b - t != oldB - oldT) sizeControls(r - l, b - t);
        });
    }

    private ImageButton addCaseButton(int icon, String description, Runnable action) {
        ImageButton button = new ImageButton(this);
        button.setImageResource(icon);
        button.setImageTintList(new ColorStateList(
                new int[][]{new int[]{android.R.attr.state_pressed}, new int[]{}},
                new int[]{0xffababab, 0xffffffff}));
        button.setScaleType(ImageView.ScaleType.CENTER_INSIDE);
        button.setBackgroundColor(Color.TRANSPARENT);
        button.setPadding(0, 0, 0, 0);
        button.setContentDescription(description);
        button.setOnClickListener(v -> action.run());
        mLayout.addView(button);
        return button;
    }

    private void sizeControls(int width, int height) {
        width -= safeInsets.left + safeInsets.right;
        height -= safeInsets.top + safeInsets.bottom;
        if (width <= 0 || height <= 0) return;
        int button = Math.min(Math.round(44 * getResources().getDisplayMetrics().density), width / 6);
        int lamp = Math.max(4, button / 4);
        int pad = Math.max(2, button / 10);
        int rail = button + pad * 2;
        int lightsOffset = pad + (button - lamp) / 2;
        int oldArrowHeight = Math.max(3, (rail - lightsOffset - lamp - pad - Math.max(1, pad / 2)) / 2);
        int arrowWidth = Math.round(1.6f * lamp);
        int arrowHeight = Math.round(1.6f * oldArrowHeight);
        int arrowGap = Math.max(2, pad + pad / 2);
        int arrowsOffset = lightsOffset + lamp + 2 * pad;
        int topRail = Math.max(rail, arrowsOffset + 2 * arrowHeight + arrowGap + pad);
        // Put controls above or beside the panel, whichever leaves more room for the LCD.
        final int rimUnits = 3;
        int fitWidth = LCD_WIDTH + (fillHeight ? 2 * rimUnits : 0);
        int fitHeight = LCD_HEIGHT + (fillHeight ? 2 * rimUnits : 0);
        float sideFit = Math.min((width - 2f * rail) / fitWidth, (float)height / fitHeight);
        float topFit = Math.min((float)width / fitWidth, (height - 2f * topRail) / fitHeight);
        int step = Math.round(1.2f * (button + pad));
        boolean sideControls = sideFit >= topFit && height >= 3 * step + button + 2 * pad;
        float fit = sideControls ? sideFit : topFit;
        float scale = fillHeight ? fit : (int)fit;
        boolean fits = scale > 0;
        sizeHint.setVisibility(fits ? View.GONE : View.VISIBLE);
        mSurface.setVisibility(fits ? View.VISIBLE : View.INVISIBLE);
        glass.setVisibility(fits ? View.VISIBLE : View.INVISIBLE);
        int left = safeInsets.left + pad;
        int top = safeInsets.top + pad;
        int stepX = sideControls ? 0 : step;
        int stepY = sideControls ? step : 0;
        place(power, left, top, button, button);
        place(cardEject, left + stepX, top + stepY, button, button);
        place(contrastReset, left + 2 * stepX, top + 2 * stepY, button, button);
        place(syncDock, left + 3 * stepX, top + 3 * stepY, button, button);
        int lightsY = safeInsets.top + lightsOffset;
        int right = safeInsets.left + width - pad;
        place(phoneLight, right - 2 * lamp - pad, lightsY, lamp, lamp);
        place(powerLight, right - lamp, lightsY, lamp, lamp);
        int arrowsX = right - lamp - (pad + arrowWidth) / 2;
        int arrowsY = safeInsets.top + arrowsOffset;
        place(volumeUp.indicator, arrowsX, arrowsY, arrowWidth, arrowHeight);
        place(volumeDown.indicator, arrowsX, arrowsY + arrowHeight + arrowGap, arrowWidth, arrowHeight);
        if (!fits) return;
        int rim = Math.max(1, Math.round(rimUnits * scale));
        int w = Math.round(LCD_WIDTH * scale), h = Math.round(LCD_HEIGHT * scale);
        if (fillHeight) {
            w = Math.min(width - 2 * rim, w);
            h = Math.min(height - 2 * rim, h);
        }
        int x = safeInsets.left + (width - w) / 2, y = safeInsets.top + (height - h) / 2;
        place(glass, x - rim, y - rim, w + 2 * rim, h + 2 * rim);
        place(mSurface, x, y, w, h);
    }

    private void place(View view, int left, int top, int width, int height) {
        RelativeLayout.LayoutParams params = new RelativeLayout.LayoutParams(width, height);
        params.leftMargin = left;
        params.topMargin = top;
        view.setLayoutParams(params);
    }

    @Override public void onBackPressed() { openMenu(); }

    private void openMenu() {
        if (appMenu != null && appMenu.isShowing()) return;
        LinearLayout heading = new LinearLayout(this);
        heading.setOrientation(LinearLayout.VERTICAL);
        float density = getResources().getDisplayMetrics().density;
        int side = Math.round(24 * density);
        heading.setPadding(side, Math.round(20 * density), side, Math.round(8 * density));
        TextView title = new TextView(this);
        title.setText("Simonulator");
        title.setTextSize(20);
        title.setTextColor(Color.WHITE);
        heading.addView(title);
        menuNumbers = new TextView(this);
        menuNumbers.setTextSize(13);
        menuNumbers.setTextColor(0xffbdbdbd);
        menuNumbers.setPadding(0, Math.round(4 * density), 0, 0);
        heading.addView(menuNumbers);
        menuNumber = -1;
        updateMenuNumbers();
        appMenu = new AlertDialog.Builder(this).setCustomTitle(heading)
                .setItems(new String[]{"继续", "RESET", "显示模式", "连接设置", "配件管理", "快照管理器", "帮助", "关于 Simonulator", "保存并退出"}, (dialog, item) -> {
                    if (item == 1) requestAppAction(5);
                    else if (item == 2) chooseDisplayMode();
                    else if (item == 3) editConnection();
                    else if (item == 4) hardware.showAccessories();
                    else if (item == 5) snapshots.show();
                    else if (item == 6) showHelp();
                    else if (item == 7) new SimonAbout(this).show();
                    else if (item == 8) snapshots.captureBeforeExit(() -> {
                        exitRequested = true;
                        requestAppAction(3);
                    });
                }).show();
    }

    private void updateMenuNumbers() {
        int mobile = switchBridge == null ? 0 : switchBridge.mobileNumber();
        if (menuNumber == mobile) return;
        menuNumber = mobile;
        menuNumbers.setText(mobile == 0 ? "无线号码　—　　座机号码　—"
                : "无线号码　" + mobile + "　　座机号码　" + (mobile + 1000));
    }

    private void showHelp() {
        new AlertDialog.Builder(this).setTitle("帮助")
                .setItems(new String[]{"常用号码", "基础操作"}, (dialog, item) -> {
                    String title = item == 0 ? "常用号码" : "基础操作";
                    String help = item == 0
                            ? "5551000　数据回声\n5551001　Simon Mail 邮局\n5551003　SimonWeber 网关\n5552000　自助数字寻呼"
                            : "左侧从上到下为电源、弹出 PC 卡、恢复对比度和同步座。音量键对应右侧三角指示。\n\n"
                            + "返回键打开菜单。RESET 模拟机身重置孔。配件管理可选择 PC 卡镜像及 33 针配件。\n\n"
                            + "连接交换机后，在 Simon 内重新开启 Phone Power。同步座使用 Filer 中的 Link PC。\n\n"
                            + "点空槽保存快照，长按存档可编辑备注。保存并退出会更新顶部默认槽位，下次启动从该槽位恢复。";
                    new AlertDialog.Builder(this).setTitle(title).setMessage(help).setPositiveButton("确定", null).show();
                }).setNegativeButton("关闭", null).show();
    }

    private void editConnection() {
        android.content.SharedPreferences settings = getSharedPreferences("switch", MODE_PRIVATE);
        android.widget.LinearLayout form = new android.widget.LinearLayout(this);
        form.setOrientation(android.widget.LinearLayout.VERTICAL);
        int padding = Math.round(20 * getResources().getDisplayMetrics().density);
        form.setPadding(padding, 0, padding, 0);
        android.widget.EditText host = new android.widget.EditText(this);
        host.setSingleLine();
        host.setHint("交换机地址");
        host.setText(settings.getString("address", ""));
        form.addView(host);
        android.widget.EditText port = new android.widget.EditText(this);
        port.setSingleLine();
        port.setInputType(android.text.InputType.TYPE_CLASS_NUMBER);
        port.setHint("端口");
        port.setText(settings.getString("port", "5555"));
        form.addView(port);
        TextView syncLabel = new TextView(this);
        syncLabel.setText("同步连接方式");
        form.addView(syncLabel);
        Spinner syncMode = new Spinner(this);
        syncMode.setAdapter(new ArrayAdapter<>(this, android.R.layout.simple_spinner_dropdown_item,
                new String[]{"无线", "有线"}));
        syncMode.setSelection(settings.getBoolean("syncWireless", false) ? 0 : 1);
        form.addView(syncMode);
        TextView syncDetails = new TextView(this);
        syncDetails.setTextIsSelectable(true);
        form.addView(syncDetails);
        syncMode.setOnItemSelectedListener(new android.widget.AdapterView.OnItemSelectedListener() {
            @Override public void onItemSelected(android.widget.AdapterView<?> parent, View view, int position, long id) {
                syncDetails.setText(position == 0 ? "交给电脑端的配对码\n" + SimonCaseHardware.syncCode(settings)
                        : "用 USB-C 连接电脑并开启 USB 调试");
            }
            @Override public void onNothingSelected(android.widget.AdapterView<?> parent) { }
        });
        new AlertDialog.Builder(this).setTitle("连接设置").setView(form)
                .setPositiveButton("保存", (dialog, which) -> {
                    String address = host.getText().toString().trim();
                    String portText = port.getText().toString().trim();
                    int number;
                    try { number = Integer.parseInt(portText); } catch (NumberFormatException e) { number = 0; }
                    if ((!address.isEmpty() && !address.matches("[A-Za-z0-9][A-Za-z0-9.-]{0,252}")) || number < 1 || number > 65535) {
                        new AlertDialog.Builder(this).setMessage("请输入有效的交换机地址和 1–65535 端口").setPositiveButton("确定", null).show();
                        return;
                    }
                    boolean wireless = syncMode.getSelectedItemPosition() == 0;
                    boolean targetChanged = !address.equals(settings.getString("address", ""))
                            || !portText.equals(settings.getString("port", "5555"));
                    boolean syncChanged = wireless != settings.getBoolean("syncWireless", false) || (wireless && targetChanged);
                    settings.edit().putString("address", address).putString("port", portText)
                            .putBoolean("syncWireless", wireless).apply();
                    if (switchBridge != null) switchBridge.updateTarget(address, number);
                    if (syncChanged) hardware.applySyncSettings();
                    Toast.makeText(this, targetChanged ? "已保存。电话将在重新开启 Phone Power 时连接新地址。"
                            : "已保存连接设置", Toast.LENGTH_LONG).show();
                }).setNegativeButton("取消", null).show();
    }

    @Override public void finish() {
        if (exitRequested) {
            snapshots.finishExit();
            setResult(RESULT_OK);
        }
        super.finish();
    }

    private void chooseDisplayMode() {
        new AlertDialog.Builder(this).setTitle("显示模式")
                .setSingleChoiceItems(new String[]{"整数像素", "铺满高度"}, fillHeight ? 1 : 0, (dialog, item) -> {
                    fillHeight = item == 1;
                    getSharedPreferences("display", MODE_PRIVATE).edit().putBoolean("fillHeight", fillHeight).apply();
                    sizeControls(mLayout.getWidth(), mLayout.getHeight());
                    dialog.dismiss();
                }).show();
    }

    private void updateBatteryLevel(Intent battery) {
        // The Android low flag can stay set while charging. A powered Simon
        // should see usable external power even if the host cell is nearly flat.
        if (battery.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0) != 0) {
            setHostBatteryLow(false);
            return;
        }
        if (battery.hasExtra(BatteryManager.EXTRA_BATTERY_LOW)) {
            setHostBatteryLow(battery.getBooleanExtra(BatteryManager.EXTRA_BATTERY_LOW, false));
            return;
        }
        // Older Android releases publish the percentage and plug state only.
        int threshold = getResources().getIdentifier("config_lowBatteryWarningLevel", "integer", "android");
        int level = battery.getIntExtra(BatteryManager.EXTRA_LEVEL, -1);
        int scale = battery.getIntExtra(BatteryManager.EXTRA_SCALE, 0);
        if (threshold != 0 && level >= 0 && scale > 0) {
            setHostBatteryLow(100L * level <= (long) scale * getResources().getInteger(threshold));
        }
    }

    @Override protected void onDestroy() {
        if (batteryReceiver != null) unregisterReceiver(batteryReceiver);
        if (unregisterBack != null) unregisterBack.run();
        if (switchBridge != null) switchBridge.stop();
        if (hardware != null) hardware.stopSyncBridge();
        super.onDestroy();
    }

    @Override protected void onResume() {
        super.onResume();
        if (glass != null) updateLights.run();
        if (!mBrokenLibraries) setHostRecordingAllowed(
                checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED);
    }

    @Override protected void onPause() {
        if (glass != null) {
            mLayout.removeCallbacks(updateLights);
            mLayout.removeCallbacks(releasePower);
            releasePower.run();
            volumeUp.clear();
            volumeDown.clear();
            setPen(0, 0, false);
        }
        if (!mBrokenLibraries) setHostRecordingAllowed(false);
        super.onPause();
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        if (hardware == null || !hardware.onActivityResult(request, result, data))
            super.onActivityResult(request, result, data);
    }

    @Override protected String[] getArguments() {
        String dir = getFilesDir().getAbsolutePath();
        ArrayList<String> args = new ArrayList<>(Arrays.asList("ibmsimon",
                "-rompath", dir + "/roms", "-cfg_directory", dir + "/cfg",
                "-nvram_directory", dir + "/nvram", "-state_directory", dir + "/sta",
                "-skip_gameinfo", "-noui_active", "-keepaspect", "-unevenstretch", "-nofilter",
                "-view", "Simon Android", "-video", "accel", "-prescale", "1", "-autoframeskip",
                "-sound", "sdl", "-mouse", "-lightgun_device", "lightgun", "-pcmcia", "melcard_1800k"));
        android.content.SharedPreferences settings = getSharedPreferences("switch", MODE_PRIVATE);
        String host = settings.getString("address", getIntent().getStringExtra("host"));
        String port = settings.getString("port", getIntent().getStringExtra("port"));
        switchBridge = new SwitchBridge(host == null ? "" : host, Integer.parseInt(port == null ? "5555" : port));
        int bridgePort = switchBridge.start();
        args.add("-bitb");
        args.add("socket.127.0.0.1:" + bridgePort);
        SimonSession.prepare(this, args);
        return args.toArray(new String[0]);
    }

    @Override protected SDLSurface createSDLSurface(Context context) {
        return new SDLSurface(context) {
            private int finger = -1;
            private boolean menuTouch;
            private float penX, penY;

            @Override public boolean onTouch(View view, MotionEvent event) {
                int action = event.getActionMasked();
                if (action == MotionEvent.ACTION_CANCEL) {
                    if (finger >= 0) sendPen(MotionEvent.ACTION_UP);
                    finger = -1;
                    return true;
                }
                int index = event.getActionIndex();
                if (action == MotionEvent.ACTION_DOWN) {
                    finger = event.getPointerId(index);
                    menuTouch = mameMenuActive();
                } else if (action == MotionEvent.ACTION_MOVE) {
                    index = event.findPointerIndex(finger);
                    if (index < 0) return true;
                } else if (event.getPointerId(index) != finger) return true;
                if (action == MotionEvent.ACTION_POINTER_UP || action == MotionEvent.ACTION_UP) {
                    finger = -1;
                    action = MotionEvent.ACTION_UP;
                }
                penX = event.getX(index);
                penY = event.getY(index);
                sendPen(action);
                return true;
            }

            private void sendPen(int action) {
                boolean down = action != MotionEvent.ACTION_UP;
                if (menuTouch) {
                    onNativeMouse(down ? MotionEvent.BUTTON_PRIMARY : 0, action, penX, penY, false);
                } else {
                    // Portrait LCD rows run along the digitizer's native X axis.
                    int x = Math.min(639, Math.max(0, (int)(penY * LCD_HEIGHT / Math.max(1,getHeight()))));
                    int y = 199 - Math.min(199, Math.max(0, (int)(penX * LCD_WIDTH / Math.max(1,getWidth()))));
                    setPen(x, y, down);
                }
            }
        };
    }

    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        int code = event.getKeyCode();
        if (code == KeyEvent.KEYCODE_BACK) {
            if (event.getAction() == KeyEvent.ACTION_UP && !event.isCanceled()) openMenu();
            return true;
        }
        if (glass != null && (code == KeyEvent.KEYCODE_VOLUME_UP || code == KeyEvent.KEYCODE_VOLUME_DOWN)) {
            SideButton side = code == KeyEvent.KEYCODE_VOLUME_UP ? volumeUp : volumeDown;
            if (event.getAction() == KeyEvent.ACTION_UP) side.up(event.isCanceled());
            else if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) side.down();
            return true;
        }
        return super.dispatchKeyEvent(event);
    }
}
