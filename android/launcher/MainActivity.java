package dev.wess.phoenix.launcher;

import android.app.*;
import android.content.*;
import android.content.pm.*;
import android.graphics.*;
import android.graphics.drawable.*;
import android.net.Uri;
import android.os.*;
import android.provider.Settings;
import android.view.*;
import android.widget.*;
import java.io.*;
import java.net.URL;
import java.security.MessageDigest;
import java.util.*;
import java.util.concurrent.*;

public final class MainActivity extends Activity {
    private static final int BG = 0xff121117, PANEL = 0xff1d1c25, STROKE = 0xff35323f;
    private static final int TEXT = 0xfff7f5fc, MUTED = 0xffb7b2c7, PINK = 0xffffa0b7, GREEN = 0xff7ee8c0;
    private static final int MATCH = -1, WRAP = -2, PICK_APKS = 50;
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private LinearLayout details, container;
    private TextView caption, refresh;
    private boolean busy;

    private int dp(int n) { return Math.round(n * getResources().getDisplayMetrics().density); }

    private LinearLayout box(boolean vertical) {
        LinearLayout l = new LinearLayout(this);
        l.setOrientation(vertical ? LinearLayout.VERTICAL : LinearLayout.HORIZONTAL);
        l.setGravity(Gravity.CENTER_VERTICAL);
        return l;
    }

    private TextView text(String value, int size, int color, boolean bold) {
        TextView t = new TextView(this);
        t.setText(value);
        t.setTextColor(color);
        t.setTextSize(size);
        t.setIncludeFontPadding(false);
        t.setTypeface(Typeface.create("sans-serif" + (bold ? "-medium" : ""), Typeface.NORMAL));
        return t;
    }

    private GradientDrawable shape(int color, int radius) {
        GradientDrawable d = new GradientDrawable();
        d.setCornerRadius(dp(radius));
        d.setColor(color);
        return d;
    }

    private TextView action(String title, boolean primary, View.OnClickListener click) {
        TextView t = text(title, 15, primary ? 0xff301923 : TEXT, true);
        t.setGravity(Gravity.CENTER);
        t.setMinHeight(dp(48));
        t.setPadding(dp(16), dp(6), dp(16), dp(6));
        t.setBackground(new RippleDrawable(android.content.res.ColorStateList.valueOf(0x33ffffff),
                shape(primary ? PINK : STROKE, 13), null));
        t.setOnClickListener(click);
        t.setFocusable(true);
        return t;
    }

    private void add(LinearLayout parent, View child, int margin) {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(MATCH, WRAP);
        lp.topMargin = dp(margin);
        parent.addView(child, lp);
    }

    private void flex(LinearLayout row, View child) {
        row.addView(child, new LinearLayout.LayoutParams(0, WRAP, 1));
    }

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        getWindow().setStatusBarColor(BG);
        getWindow().setNavigationBarColor(BG);
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(BG);
        scroll.setOnApplyWindowInsetsListener((v, insets) -> {
            if (Build.VERSION.SDK_INT >= 30) {
                Insets pad = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                v.setPadding(pad.left, pad.top, pad.right, pad.bottom);
            }
            return insets;
        });
        boolean wide = getResources().getConfiguration().screenWidthDp >= 760;
        int gutter = dp(wide ? 32 : 16);
        container = box(true);
        container.setPadding(gutter, dp(12), gutter, dp(22));
        FrameLayout.LayoutParams outer = new FrameLayout.LayoutParams(
                Math.min(dp(1130), getResources().getDisplayMetrics().widthPixels), WRAP, Gravity.CENTER_HORIZONTAL);
        scroll.addView(container, outer);
        LinearLayout head = box(false);
        ImageView logo = new ImageView(this);
        logo.setImageResource(R.drawable.mark);
        head.addView(logo, dp(33), dp(33));
        TextView brand = text("First Phoenix", 19, TEXT, true);
        brand.setPadding(dp(11), 0, 0, 0);
        flex(head, brand);
        refresh = action("Проверить", false, v -> scan());
        head.addView(refresh);
        add(container, head, 0);

        FrameLayout hero = new FrameLayout(this);
        hero.setClipToOutline(true);
        hero.setBackground(shape(0xff291c37, 21));
        ImageView image = new ImageView(this);
        image.setImageResource(R.drawable.dusk);
        image.setScaleType(ImageView.ScaleType.CENTER_CROP);
        if (!wide) {
            image.setScaleType(ImageView.ScaleType.MATRIX);
            image.addOnLayoutChangeListener((v, l, t, r, b, oldL, oldT, oldR, oldB) -> {
                float width = image.getDrawable().getIntrinsicWidth();
                float height = image.getDrawable().getIntrinsicHeight();
                float scale = Math.max((r-l) / width, (b-t) / height);
                Matrix m = new Matrix();
                m.setScale(scale, scale);
                m.postTranslate(((r-l) - width * scale) * 0.70f, ((b-t) - height * scale) / 2);
                image.setImageMatrix(m);
            });
        }
        hero.addView(image, MATCH, MATCH);
        LinearLayout intro = box(true);
        intro.setPadding(dp(wide ? 32 : 18), dp(16), dp(14), dp(16));
        if (!wide) intro.setBackground(new GradientDrawable(GradientDrawable.Orientation.LEFT_RIGHT,
                new int[]{0xf5261d35, 0x95261d35, 0x00261d35}));
        TextView by = text("BY WESS_ON", 11, PINK, true);
        by.setLetterSpacing(0.17f);
        add(intro, by, 0);
        TextView heading = text("Discord Phoenix", wide ? 36 : 27, TEXT, true);
        heading.setTypeface(Typeface.DEFAULT_BOLD);
        heading.setLetterSpacing(-0.035f);
        add(intro, heading, 6);
        caption = text("Проверяем устройство…", 14, TEXT, false);
        add(intro, caption, 8);
        hero.addView(intro, MATCH, MATCH);
        LinearLayout.LayoutParams hp = new LinearLayout.LayoutParams(MATCH, dp(wide ? 181 : 148));
        hp.topMargin = dp(18);
        container.addView(hero, hp);
        details = box(!wide);
        details.setGravity(Gravity.TOP);
        add(container, details, 18);
        setContentView(scroll);
    }

    private LinearLayout panel(String title, boolean second) {
        LinearLayout panel = box(true);
        GradientDrawable background = shape(PANEL, 20);
        background.setStroke(dp(1), STROKE);
        panel.setBackground(background);
        panel.setGravity(Gravity.TOP);
        panel.setPadding(dp(21), dp(19), dp(21), dp(20));
        boolean wide = details.getOrientation() == LinearLayout.HORIZONTAL;
        LinearLayout.LayoutParams lp = wide ? new LinearLayout.LayoutParams(0, MATCH, 1)
                                            : new LinearLayout.LayoutParams(MATCH, WRAP);
        if (second && wide) lp.leftMargin = dp(18);
        if (second && !wide) lp.topMargin = dp(16);
        details.addView(panel, lp);
        add(panel, text(title, 21, TEXT, true), 0);
        return panel;
    }

    private void line(LinearLayout panel, String name, String value, int color) {
        LinearLayout row = box(false);
        flex(row, text(name, 14, MUTED, false));
        TextView detail = text(value, 14, color, true);
        detail.setGravity(Gravity.END);
        detail.setMaxWidth(dp(190));
        row.addView(detail);
        add(panel, row, 17);
    }

    private void divider(LinearLayout panel) {
        View divider = new View(this);
        divider.setBackgroundColor(STROKE);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(MATCH, dp(1));
        lp.topMargin = dp(19);
        panel.addView(divider, lp);
    }

    @Override protected void onResume() {
        super.onResume();
        scan();
    }

    @Override protected void onDestroy() {
        worker.shutdownNow();
        super.onDestroy();
    }

    private Parity verifier() throws IOException {
        return new Parity(getAssets().open("parity-v30.sha256"));
    }

    private static final class State {
        long free;
        String reason;
        String version = "Не установлен";
        boolean identical;
    }

    private State inspect() throws Exception {
        State s = new State();
        s.free = new StatFs(Environment.getDataDirectory().getPath()).getAvailableBytes();
        if (!Parity.compatible(Build.VERSION.SDK_INT, Build.SUPPORTED_ABIS)) {
            s.reason = "Нужны Android 13 или новее и ARM64.";
            return s;
        }
        try {
            PackageInfo app = getPackageManager().getPackageInfo(Parity.PACKAGE, PackageManager.GET_SIGNING_CERTIFICATES);
            s.version = String.valueOf(app.getLongVersionCode());
            android.content.pm.Signature[] signatures = app.signingInfo.getApkContentsSigners();
            if (signatures.length != 1 || !Parity.hex(MessageDigest.getInstance("SHA-256")
                    .digest(signatures[0].toByteArray())).equals(Parity.SIGNER)) {
                s.reason = "Подпись Discord отличается. Обновить его этим комплектом нельзя.";
                return s;
            }
            if (app.getLongVersionCode() > Parity.VERSION) {
                s.reason = "Установлена более новая версия Discord.";
                return s;
            }
            if (app.getLongVersionCode() == Parity.VERSION) {
                Parity check = verifier();
                List<String> files = new ArrayList<>();
                files.add(app.applicationInfo.publicSourceDir);
                if (app.applicationInfo.splitPublicSourceDirs != null)
                    Collections.addAll(files, app.applicationInfo.splitPublicSourceDirs);
                try {
                    for (String path : files) {
                        try (InputStream stream = new FileInputStream(path)) { check.verify(stream, null); }
                    }
                    check.finish();
                    s.identical = true;
                } catch (IOException mismatch) {
                    // Older parity builds share the same Discord version and certificate.
                    s.version += " · другой комплект";
                }
            }
        } catch (PackageManager.NameNotFoundException absent) {
            // A clean install is possible.
        }
        if (!s.identical && s.free < Parity.BYTES) s.reason = "Недостаточно места для комплекта APK.";
        return s;
    }

    private void scan() {
        if (busy) return;
        busy = true;
        refresh.setEnabled(false);
        caption.setText("Проверяем устройство…");
        details.removeAllViews();
        worker.execute(() -> {
            try {
                State state = inspect();
                runOnUiThread(() -> render(state));
            } catch (Exception ex) {
                runOnUiThread(() -> error(ex));
            }
        });
    }

    private void render(State s) {
        if (isDestroyed()) return;
        busy = false;
        refresh.setEnabled(true);
        boolean ok = s.reason == null;
        caption.setText(ok ? (s.identical ? "Устройство готово к запуску" : "Можно установить parity-v30")
                           : "Требуется проверка");
        LinearLayout device = panel("Устройство", false);
        line(device, "Модель", "nabu".equals(Build.DEVICE) ? "Xiaomi Pad 5" : Build.MODEL, TEXT);
        line(device, "Android", Build.VERSION.RELEASE + "  ·  API " + Build.VERSION.SDK_INT,
                Build.VERSION.SDK_INT >= Parity.API ? GREEN : PINK);
        boolean arm = Arrays.asList(Build.SUPPORTED_ABIS).contains("arm64-v8a");
        line(device, "Архитектура", arm ? "arm64-v8a" : Build.SUPPORTED_ABIS[0], arm ? GREEN : PINK);
        line(device, "Свободно", String.format(Locale.getDefault(), "%.1f ГБ", s.free / 1073741824d), TEXT);
        divider(device);
        add(device, text("Требования Phoenix", 14, TEXT, true), 14);
        add(device, text("Android 13 (API 33) или новее и 64-битный процессор ARM.", 14, MUTED, false), 10);

        LinearLayout app = panel("Сборка Phoenix", true);
        line(app, "Комплект", "parity-v30", TEXT);
        line(app, "Discord", s.version, TEXT);
        line(app, "Формат", "Split APK", TEXT);
        line(app, "Проверка APK", s.identical ? "6 из 6 совпали" : "Не подтверждено", s.identical ? GREEN : MUTED);
        divider(app);
        add(app, text(ok ? (s.identical ? "✓  Установлена проверенная сборка" : "Скачайте ZIP по ссылке или выберите шесть APK.")
                         : s.reason, 14, ok ? (s.identical ? GREEN : MUTED) : PINK, true), 14);
        if (ok) {
            add(app, action(s.identical ? "Запустить Discord" : "Скачать и установить", true, v -> {
                if (s.identical) {
                    Intent launch = getPackageManager().getLaunchIntentForPackage(Parity.PACKAGE);
                    if (launch != null) startActivity(launch); else scan();
                } else sourceDialog(false);
            }), 16);
            if (!s.identical) add(app, action("Выбрать 6 APK", false, v -> pick()), 10);
            else add(device, action("Проверить загрузку", false, v -> sourceDialog(true)), 14);
        }
    }

    private void sourceDialog(boolean verifyOnly) {
        EditText field = new EditText(this);
        field.setSingleLine();
        field.setHint("Автоматически · First Phoenix");
        field.setInputType(android.text.InputType.TYPE_CLASS_TEXT |
                android.text.InputType.TYPE_TEXT_VARIATION_URI);
        field.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO);
        AlertDialog dialog = new AlertDialog.Builder(this).setTitle("Загрузка parity-v30")
                .setMessage("Загрузка с сервера First Phoenix · 244 МиБ. Оставьте поле пустым или укажите свою ссылку на ZIP. " + (verifyOnly
                        ? "Проверка без установки." : "После сверки SHA-256 Android запросит подтверждение."))
                .setView(field).setNegativeButton("Отмена", null)
                .setPositiveButton("Скачать", null).create();
        dialog.show();
        dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v -> {
            try {
                String source = field.getText().toString().trim();
                URL url = Download.url(source.isEmpty()
                        ? "https://first-phoenix-updates.qwerdtroan.workers.dev/parity-v30.zip" : source);
                if (verifyOnly || permission()) begin(null, url, verifyOnly);
                dialog.dismiss();
            } catch (IOException e) {
                field.setError(e.getMessage());
            }
        });
    }

    private boolean permission() {
        if (!getPackageManager().canRequestPackageInstalls()) {
            new AlertDialog.Builder(this).setTitle("Установка приложений")
                .setMessage("Для передачи APK установщику Android разрешите установку из First Phoenix. Затем вернитесь и повторите действие.")
                .setNegativeButton("Отмена", null)
                .setPositiveButton("Открыть настройки", (d, i) -> startActivity(new Intent(
                        Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:" + getPackageName()))))
                .show();
            return false;
        }
        return true;
    }

    private void pick() {
        if (!permission()) return;
        Intent picker = new Intent(Intent.ACTION_OPEN_DOCUMENT).setType("*/*")
                .addCategory(Intent.CATEGORY_OPENABLE).putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
        startActivityForResult(picker, PICK_APKS);
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request != PICK_APKS || result != RESULT_OK || data == null || busy) return;
        ClipData clip = data.getClipData();
        if (clip == null || clip.getItemCount() != 6) {
            Toast.makeText(this, "Выберите ровно шесть APK", Toast.LENGTH_LONG).show();
            return;
        }
        List<Uri> uris = new ArrayList<>();
        for (int i = 0; i < 6; i++) {
            Uri uri = clip.getItemAt(i).getUri();
            if (uri == null || !"content".equals(uri.getScheme())) return;
            uris.add(uri);
        }
        begin(uris, null, false);
    }

    private void progress(int percent) {
        runOnUiThread(() -> caption.setText("Загрузка и проверка · " + percent + "%"));
    }

    private void begin(List<Uri> uris, URL url, boolean verifyOnly) {
        if (busy) return;
        busy = true;
        refresh.setEnabled(false);
        details.removeAllViews();
        caption.setText("Сверяем SHA-256 всех APK…");
        worker.execute(() -> {
            try {
                if (verifyOnly) {
                    Parity check = verifier();
                    Download.fetch(url, (i, input) -> check.verify(input, null), this::progress);
                    check.finish();
                } else install(uris, url);
                runOnUiThread(() -> {
                    busy = false;
                    refresh.setEnabled(true);
                    caption.setText(verifyOnly ? "Проверено · 6 из 6 APK совпали" : "Комплект передан установщику Android");
                    if (verifyOnly) add(details, action("Вернуться", false, v -> scan()), 0);
                });
            } catch (Exception ex) {
                runOnUiThread(() -> error(url == null || ex instanceof Download.SourceError ? ex : new IOException(
                        "Проверьте интернет и прямую ссылку на ZIP. Ссылка могла истечь или SHA-256 не совпадает.")));
            }
        });
    }

    private void install(List<Uri> uris, URL url) throws Exception {
        State state = inspect();
        if (state.reason != null || state.identical) throw new IOException("Повторите проверку устройства");
        PackageInstaller installer = getPackageManager().getPackageInstaller();
        PackageInstaller.SessionParams params = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
        params.setAppPackageName(Parity.PACKAGE);
        params.setSize(Parity.BYTES);
        if (Build.VERSION.SDK_INT >= 31) params.setRequireUserAction(PackageInstaller.SessionParams.USER_ACTION_REQUIRED);
        int id = installer.createSession(params);
        boolean committed = false;
        try (PackageInstaller.Session session = installer.openSession(id)) {
            Parity check = verifier();
            Download.Sink sink = (i, input) -> {
                try (OutputStream output = session.openWrite("part" + i + ".apk", 0, -1)) {
                    check.verify(input, output);
                    session.fsync(output);
                }
            };
            if (url != null) Download.fetch(url, sink, this::progress);
            else for (int i = 0; i < uris.size(); i++) {
                try (InputStream input = getContentResolver().openInputStream(uris.get(i))) {
                    sink.write(i, input);
                }
            }
            check.finish();
            if (isDestroyed()) throw new IOException("Окно закрыто");
            int flags = PendingIntent.FLAG_UPDATE_CURRENT;
            if (Build.VERSION.SDK_INT >= 31) flags |= PendingIntent.FLAG_MUTABLE;
            PendingIntent callback = PendingIntent.getActivity(this, id, new Intent(this, InstallResult.class), flags);
            session.commit(callback.getIntentSender());
            committed = true;
        } finally {
            if (!committed) installer.abandonSession(id);
        }
    }

    private void error(Exception ex) {
        if (isDestroyed()) return;
        busy = false;
        refresh.setEnabled(true);
        caption.setText("Проверка не завершена");
        add(details, text("Проверьте комплект и повторите попытку. " + ex.getMessage(), 15, PINK, false), 0);
    }
}
