package org.interinit.simonulator;

import android.animation.Animator;
import android.animation.AnimatorListenerAdapter;
import android.animation.ValueAnimator;
import android.app.AlertDialog;
import android.app.Dialog;
import android.graphics.Color;
import android.graphics.drawable.Drawable;
import android.text.method.LinkMovementMethod;
import android.text.util.Linkify;
import android.view.Gravity;
import android.view.ViewGroup;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;
import java.io.IOException;
import java.io.InputStream;
import java.util.Random;

final class SimonAbout {
    private static final int[] RAINBOW = {0xffff4141, 0xffff9833, 0xffffdf48,
            0xff55db69, 0xff50b7ff, 0xff7775ff, 0xffd974ff};
    private final SimonActivity activity;
    private final Random random = new Random();
    private AlertDialog about;
    private ValueAnimator fade;
    private int step;

    SimonAbout(SimonActivity activity) { this.activity = activity; }

    void show() {
        step = 0;
        LinearLayout box = new LinearLayout(activity);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(dp(24), dp(8), dp(24), dp(8));
        box.addView(text("1.0.1 20261129", 16));
        LinearLayout byline = new LinearLayout(activity);
        byline.setGravity(Gravity.CENTER_VERTICAL);
        byline.addView(text("By  ", 16));
        TextView author = text("INTERINIT", 26);
        author.setTextColor(Color.WHITE);
        byline.addView(author, new LinearLayout.LayoutParams(-2, dp(48)));
        author.setGravity(Gravity.CENTER_VERTICAL);
        author.setOnClickListener(v -> advance(author));
        box.addView(byline);
        TextView repository = text("https://github.com/INTERINIT/Simonulator", 15);
        Linkify.addLinks(repository, Linkify.WEB_URLS);
        repository.setMovementMethod(LinkMovementMethod.getInstance());
        box.addView(repository);
        about = new AlertDialog.Builder(activity).setTitle("关于 Simonulator").setView(box)
                .setPositiveButton("确定", null).show();
        about.setOnDismissListener(d -> cancelFade());
    }

    private void advance(TextView author) {
        if (step >= RAINBOW.length) return;
        cancelFade();
        int color = RAINBOW[step++];
        author.setTextColor(color);
        if (step == RAINBOW.length) {
            author.postDelayed(() -> {
                if (!about.isShowing()) return;
                about.dismiss();
                showSlides();
            }, 160);
            return;
        }
        fade = ValueAnimator.ofArgb(color, Color.WHITE);
        fade.setStartDelay(650);
        fade.setDuration(1450);
        fade.addUpdateListener(animation -> author.setTextColor((int) animation.getAnimatedValue()));
        fade.addListener(new AnimatorListenerAdapter() {
            @Override public void onAnimationEnd(Animator animation) { step = 0; }
        });
        fade.start();
    }

    private void cancelFade() {
        if (fade == null) return;
        fade.removeAllListeners();
        fade.cancel();
        fade = null;
    }

    private void showSlides() {
        final String[] files;
        try { files = activity.getAssets().list("slides"); }
        catch (IOException error) { show(); return; }
        if (files == null || files.length == 0) { show(); return; }
        Dialog slides = new Dialog(activity, android.R.style.Theme_Material_NoActionBar);
        LinearLayout content = new LinearLayout(activity);
        content.setOrientation(LinearLayout.VERTICAL);
        content.setBackgroundColor(Color.BLACK);
        TextView title = text("点击抽方糖老婆", 23);
        title.setGravity(Gravity.CENTER);
        title.setPadding(0, dp(12), 0, dp(10));
        content.addView(title, new LinearLayout.LayoutParams(-1, -2));
        ImageView image = new ImageView(activity);
        image.setScaleType(ImageView.ScaleType.FIT_CENTER);
        image.setContentDescription("彩蛋幻灯片");
        content.addView(image, new LinearLayout.LayoutParams(-1, 0, 1));
        final int[] current = {-1};
        Runnable next = () -> {
            int index = current[0] >= 0 && files.length > 1
                    ? (current[0] + 1 + random.nextInt(files.length - 1)) % files.length : random.nextInt(files.length);
            try (InputStream input = activity.getAssets().open("slides/" + files[index])) {
                image.setImageDrawable(Drawable.createFromStream(input, null));
                current[0] = index;
            } catch (IOException error) {
                Toast.makeText(activity, "图片读取失败", Toast.LENGTH_SHORT).show();
            }
        };
        image.setOnClickListener(v -> next.run());
        title.setOnClickListener(v -> next.run());
        image.setOnLongClickListener(v -> { slides.dismiss(); return true; });
        title.setOnLongClickListener(v -> { slides.dismiss(); return true; });
        slides.setOnDismissListener(d -> { if (!activity.isFinishing() && !activity.isDestroyed()) show(); });
        slides.setContentView(content);
        slides.show();
        slides.getWindow().setLayout(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT);
        next.run();
    }

    private int dp(int value) { return Math.round(value * activity.getResources().getDisplayMetrics().density); }

    private TextView text(String value, int size) {
        TextView view = new TextView(activity);
        view.setText(value);
        view.setTextSize(size);
        view.setTextColor(Color.WHITE);
        return view;
    }
}
