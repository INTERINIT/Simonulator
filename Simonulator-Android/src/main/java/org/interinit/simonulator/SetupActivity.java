package org.interinit.simonulator;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.Settings;
import android.text.InputType;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.widget.*;
import java.io.*;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;

public class SetupActivity extends Activity {
    private static final int BIOS = 1, FLASH = 2, MICROPHONE = 3, RUN_SIMON = 40;
    private static final int HEADER_BACKGROUND = 0xff0b152a;
    private EditText address, port;
    private TextView status;
    private Button permissionsButton, start;
    private File romDir;
    private SharedPreferences settings;
    private SharedPreferences permissionHistory;

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        settings = getSharedPreferences("switch", MODE_PRIVATE);
        permissionHistory = getSharedPreferences("permissions", MODE_PRIVATE);
        romDir = new File(getFilesDir(), "roms/ibmsimon");
        File savedState = new File(getFilesDir(), "sta/ibmsimon/android-sleep.sta");
        if (savedState.isFile() && canStart()) {
            launch(settings.getString("address", ""), settings.getString("port", "5555"));
            return;
        }
        showSetup();
    }

    @Override protected void onResume() {
        super.onResume();
        if (status != null) updateStatus();
    }

    private void showSetup() {
        getWindow().setStatusBarColor(HEADER_BACKGROUND);
        getWindow().getDecorView().setSystemUiVisibility(
                getWindow().getDecorView().getSystemUiVisibility() & ~View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR);
        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.setBackgroundColor(Color.WHITE);
        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.addView(setupHeader(), new LinearLayout.LayoutParams(-1, -2));
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setPadding(dp(20), dp(24), dp(20), dp(24));
        page.addView(layout);
        scroll.addView(page);
        if (Build.VERSION.SDK_INT >= 35) {
            getWindow().setDecorFitsSystemWindows(false);
            FrameLayout safePage = new FrameLayout(this);
            safePage.setBackgroundColor(HEADER_BACKGROUND);
            safePage.addView(scroll, new FrameLayout.LayoutParams(-1, -1));
            safePage.setOnApplyWindowInsetsListener((view, insets) -> {
                android.graphics.Insets bars = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                int keyboard = insets.getInsets(WindowInsets.Type.ime()).bottom;
                view.setPadding(bars.left, bars.top, bars.right, Math.max(bars.bottom, keyboard));
                return WindowInsets.CONSUMED;
            });
            setContentView(safePage);
        } else {
            scroll.setFitsSystemWindows(true);
            setContentView(scroll);
        }
        label(layout, "交换机地址");
        address = new EditText(this);
        address.setSingleLine();
        address.setHint("192.168.1.10");
        address.setText(settings.getString("address", ""));
        layout.addView(address);
        label(layout, "端口");
        port = new EditText(this);
        port.setInputType(InputType.TYPE_CLASS_NUMBER);
        port.setText(settings.getString("port", "5555"));
        layout.addView(port);
        button(layout, "导入 BIOS", () -> select(BIOS));
        button(layout, "导入 1 MB Flash ROM", () -> select(FLASH));
        permissionsButton = button(layout, "获取所需权限", this::requestRequiredPermissions);
        status = label(layout, "");
        status.setSingleLine();
        start = button(layout, "启动 Simon", this::startSimon);
        updateStatus();
    }

    private FrameLayout setupHeader() {
        FrameLayout header = new FrameLayout(this) {
            @Override protected void onMeasure(int widthSpec, int heightSpec) {
                int height = Math.min(dp(360), Math.round(MeasureSpec.getSize(widthSpec) * 0.71f));
                super.onMeasure(widthSpec, MeasureSpec.makeMeasureSpec(height, MeasureSpec.EXACTLY));
            }
        };
        ImageView art = new ImageView(this);
        art.setImageResource(R.drawable.setup_header);
        art.setScaleType(ImageView.ScaleType.CENTER_CROP);
        art.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
        header.addView(art, new FrameLayout.LayoutParams(-1, -1));
        View shade = new View(this);
        shade.setBackground(new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,
                new int[]{0x000c1020, 0x120c1020, 0xdb0c1020}));
        header.addView(shade, new FrameLayout.LayoutParams(-1, -1));
        LinearLayout titles = new LinearLayout(this);
        titles.setOrientation(LinearLayout.VERTICAL);
        titles.setPadding(dp(28), 0, dp(24), dp(24));
        TextView title = label(titles, "Simonulator");
        title.setTextSize(38);
        title.setTextColor(Color.WHITE);
        if (Build.VERSION.SDK_INT >= 28) title.setAccessibilityHeading(true);
        TextView subtitle = label(titles, "智能手机的起点，将在此重生");
        subtitle.setTextSize(15);
        subtitle.setTextColor(0xffece8f7);
        subtitle.setPadding(0, dp(3), 0, 0);
        header.addView(titles, new FrameLayout.LayoutParams(-1, -2, Gravity.BOTTOM));
        return header;
    }

    private int dp(int value) { return Math.round(value * getResources().getDisplayMetrics().density); }

    private TextView label(LinearLayout layout, String value) {
        TextView text = new TextView(this);
        text.setText(value);
        layout.addView(text);
        return text;
    }

    private Button button(LinearLayout layout, String name, Runnable action) {
        Button button = new Button(this);
        button.setText(name);
        button.setOnClickListener(v -> action.run());
        layout.addView(button);
        return button;
    }

    private void updateStatus() {
        boolean bios = romFile(BIOS).isFile();
        boolean flash = romFile(FLASH).isFile();
        boolean permissions = hasRequiredPermissions();
        status.setText("BIOS " + (bios ? "✓" : "待导入") + "  ·  Flash " + (flash ? "✓" : "待导入")
                + "  ·  权限 " + (permissions ? "已补全" : "待授权"));
        permissionsButton.setEnabled(!permissions);
        start.setEnabled(bios && flash && permissions);
    }

    private File romFile(int which) {
        return new File(romDir, which == BIOS ? "simonbios.bin" : "simonflash.bin");
    }

    private boolean canStart() {
        return romFile(BIOS).isFile() && romFile(FLASH).isFile() && hasRequiredPermissions();
    }

    private boolean hasRequiredPermissions() {
        return checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED;
    }

    private void requestRequiredPermissions() {
        if (hasRequiredPermissions()) {
            updateStatus();
        } else if (permissionHistory.getBoolean("microphoneDenied", false)
                && !shouldShowRequestPermissionRationale(Manifest.permission.RECORD_AUDIO)) {
            startActivity(new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                    Uri.fromParts("package", getPackageName(), null)));
        } else {
            requestPermissions(new String[]{Manifest.permission.RECORD_AUDIO}, MICROPHONE);
        }
    }

    private void select(int which) {
        startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), which);
    }

    @Override protected void onActivityResult(int which, int result, Intent data) {
        super.onActivityResult(which, result, data);
        if (which == RUN_SIMON && result == RESULT_OK) {
            finishAndRemoveTask();
            return;
        }
        if (which == RUN_SIMON && result == RESULT_FIRST_USER) {
            showSetup();
            return;
        }
        if (result != RESULT_OK || data == null || (which != BIOS && which != FLASH)) return;
        File temporary = null;
        try {
            Files.createDirectories(romDir.toPath());
            temporary = File.createTempFile("import-", ".part", romDir);
            int size = 0;
            int expected = which == BIOS ? SimonRomFormat.BIOS_SIZE : SimonRomFormat.FLASH_SIZE;
            try (InputStream in = getContentResolver().openInputStream(data.getData());
                 OutputStream out = new FileOutputStream(temporary)) {
                if (in == null) throw new IOException("无法打开文件");
                byte[] chunk = new byte[16384];
                int count;
                while ((count = in.read(chunk)) != -1) {
                    size += count;
                    if (size > expected) throw new IOException("文件过大");
                    out.write(chunk, 0, count);
                }
            }
            String romName = which == BIOS ? "BIOS" : "Flash ROM";
            if (size != expected) throw new IOException("所选 " + romName + " 的文件长度不符");
            byte[] image = Files.readAllBytes(temporary.toPath());
            if (!(which == BIOS ? SimonRomFormat.isBios(image) : SimonRomFormat.isFlash(image))) {
                throw new IOException("未识别到 Simon " + romName + " 的格式特征");
            }
            Files.move(temporary.toPath(), romFile(which).toPath(),
                    StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
            updateStatus();
        } catch (IOException e) {
            Toast.makeText(this, e.getMessage(), Toast.LENGTH_LONG).show();
        } finally {
            if (temporary != null) temporary.delete();
        }
    }

    private void startSimon() {
        if (!canStart()) {
            updateStatus();
            return;
        }
        String host = address.getText().toString().trim(), value = port.getText().toString().trim();
        if (!host.isEmpty() && !host.matches("[A-Za-z0-9][A-Za-z0-9.-]{0,252}")) {
            address.setError("请输入交换机的 IPv4 地址或主机名");
            return;
        }
        int number;
        try { number = Integer.parseInt(value); } catch (NumberFormatException e) { number = 0; }
        if (number < 1 || number > 65535) { port.setError("有效范围为 1 到 65535"); return; }
        settings.edit().putString("address", host).putString("port", value).apply();
        launch(host, value);
    }

    @Override public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(request, permissions, results);
        if (request == MICROPHONE) {
            if (results.length != 0) {
                permissionHistory.edit().putBoolean("microphoneDenied", !hasRequiredPermissions()).apply();
            }
            updateStatus();
        }
    }

    private void launch(String host, String portValue) {
        // Pass the saved endpoint explicitly: SDL runs in its own process.
        Intent intent = new Intent(this, SimonActivity.class);
        intent.putExtra("host", host);
        intent.putExtra("port", portValue);
        startActivityForResult(intent, RUN_SIMON);
    }
}
