// SPDX-License-Identifier: Apache-2.0
package org.hello2goodbye.home;

import android.app.Activity;
import android.app.UiModeManager;
import android.content.ActivityNotFoundException;
import android.content.BroadcastReceiver;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.content.res.Configuration;
import android.graphics.Insets;
import android.graphics.drawable.Drawable;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.text.format.DateFormat;
import android.util.Log;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowInsets;
import android.widget.BaseAdapter;
import android.widget.GridView;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;
import android.window.OnBackInvokedCallback;
import android.window.OnBackInvokedDispatcher;

import java.text.Collator;
import java.util.ArrayList;
import java.util.Date;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * Home screen for the HELLO in a meeting room. The video call apps that are installed appear as
 * large cards in alphabetical order, the first one focused, so that OK on the remote opens it. A
 * row below holds the web browser (for meetings that only have a web client), all apps, Settings
 * and a light/dark switch for the system theme. Time and date are at the top right, and a missing
 * network connection is shown there.
 *
 * Remote: the D-pad moves the frame, OK opens, MENU opens the app's page in Settings, BACK closes
 * the all-apps view. Mouse: click opens, long click opens the Settings page.
 */
public class HomeActivity extends Activity {
    private static final String TAG = "Hello2goodbyeHome";

    /**
     * Video call apps shown as cards when installed, with the name they are known by (the
     * launcher labels are shorter or longer: "Meet", "Teams", "Zoom Workplace").
     */
    private static final Map<String, String> MEETING_APPS = new LinkedHashMap<>();
    static {
        MEETING_APPS.put("com.google.android.apps.tachyon", "Google Meet");
        MEETING_APPS.put("org.jitsi.meet", "Jitsi Meet");
        MEETING_APPS.put("com.microsoft.teams", "Microsoft Teams");
        MEETING_APPS.put("us.zoom.videomeetings", "Zoom");
        MEETING_APPS.put("com.cisco.wx2.android", "Webex");
        MEETING_APPS.put("com.Slack", "Slack");
        MEETING_APPS.put("com.glip.mobile", "RingCentral");
    }

    /** Up to this many cards in one row; more go to a second row with smaller cards. */
    private static final int CARDS_PER_ROW = 5;

    /** Set before the theme switch rebuilds the screen, so that the switch keeps the focus. */
    private static boolean sFocusThemeButton;

    private static final String WEBVIEW_SHELL = "org.chromium.webview_shell";

    private static final class App {
        final ComponentName component;
        final String label;
        final Drawable icon;

        App(ComponentName component, String label, Drawable icon) {
            this.component = component;
            this.label = label;
            this.icon = icon;
        }
    }

    private final ExecutorService loader = Executors.newSingleThreadExecutor();
    private final Handler main = new Handler(Looper.getMainLooper());
    private final List<App> apps = new ArrayList<>();
    private final List<App> meetingApps = new ArrayList<>();
    private final AppAdapter adapter = new AppAdapter();
    private App browser;
    private int generation;
    /** The first card list has been shown and focused. */
    private boolean shown;

    private View content;
    private View allApps;
    private GridView grid;
    private LinearLayout meetings;
    private TextView noMeetingApps;
    private TextView clock;
    private TextView date;
    private TextView network;
    private View browserButton;
    private View themeButton;
    private ConnectivityManager connectivity;

    private final OnBackInvokedCallback closeAllApps = () -> showAllApps(false);

    private final BroadcastReceiver packageReceiver = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            load();
        }
    };

    private final BroadcastReceiver timeReceiver = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            updateClock();
        }
    };

    private final ConnectivityManager.NetworkCallback networkCallback =
            new ConnectivityManager.NetworkCallback() {
        @Override
        public void onCapabilitiesChanged(Network net, NetworkCapabilities caps) {
            boolean ok = caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET)
                    && caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED);
            main.post(() -> network.setVisibility(ok ? View.GONE : View.VISIBLE));
        }

        @Override
        public void onLost(Network net) {
            main.post(() -> network.setVisibility(View.VISIBLE));
        }
    };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.home);
        content = findViewById(R.id.content);
        allApps = findViewById(R.id.all_apps);
        grid = findViewById(R.id.apps);
        meetings = findViewById(R.id.meetings);
        noMeetingApps = findViewById(R.id.no_meeting_apps);
        clock = findViewById(R.id.clock);
        date = findViewById(R.id.date);
        network = findViewById(R.id.network);
        connectivity = getSystemService(ConnectivityManager.class);

        ((ImageView) findViewById(R.id.background)).setAlpha(
                getResources().getFloat(R.dimen.background_alpha));
        applyInsets();

        grid.setAdapter(adapter);
        grid.setOnItemClickListener((parent, view, position, id) -> launch(apps.get(position)));
        grid.setOnItemLongClickListener((parent, view, position, id) -> {
            showDetails(apps.get(position));
            return true;
        });

        browserButton = findViewById(R.id.action_browser);
        setupAction(browserButton, R.string.browser, getDrawable(R.drawable.ic_apps),
                v -> {
                    if (browser != null) {
                        launch(browser);
                    }
                });
        setupAction(findViewById(R.id.action_apps), R.string.all_apps,
                getDrawable(R.drawable.ic_apps), v -> showAllApps(true));
        setupAction(findViewById(R.id.action_settings), R.string.settings,
                getDrawable(R.drawable.ic_settings), v -> openSettings());
        themeButton = findViewById(R.id.action_theme);
        boolean dark = isDark();
        // the button offers the other skin
        setupAction(themeButton, dark ? R.string.light_theme : R.string.dark_theme,
                getDrawable(dark ? R.drawable.ic_light : R.drawable.ic_dark), v -> toggleTheme());

        IntentFilter packages = new IntentFilter();
        packages.addAction(Intent.ACTION_PACKAGE_ADDED);
        packages.addAction(Intent.ACTION_PACKAGE_REMOVED);
        packages.addAction(Intent.ACTION_PACKAGE_CHANGED);
        packages.addDataScheme("package");
        registerReceiver(packageReceiver, packages, Context.RECEIVER_NOT_EXPORTED);

        // Back on the home screen has nowhere to go
        getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                OnBackInvokedDispatcher.PRIORITY_DEFAULT, () -> { });
        load();
    }

    @Override
    protected void onStart() {
        super.onStart();
        network.setVisibility(View.VISIBLE);
        connectivity.registerDefaultNetworkCallback(networkCallback);
    }

    @Override
    protected void onStop() {
        connectivity.unregisterNetworkCallback(networkCallback);
        super.onStop();
    }

    @Override
    protected void onResume() {
        super.onResume();
        IntentFilter time = new IntentFilter();
        time.addAction(Intent.ACTION_TIME_TICK);
        time.addAction(Intent.ACTION_TIME_CHANGED);
        time.addAction(Intent.ACTION_TIMEZONE_CHANGED);
        time.addAction(Intent.ACTION_DATE_CHANGED);
        registerReceiver(timeReceiver, time, Context.RECEIVER_NOT_EXPORTED);
        updateClock();
        if (shown && allApps.getVisibility() != View.VISIBLE && getCurrentFocus() == null) {
            focusFirst();
        }
    }

    @Override
    protected void onPause() {
        unregisterReceiver(timeReceiver);
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        unregisterReceiver(packageReceiver);
        loader.shutdownNow();
        super.onDestroy();
    }

    @Override
    protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        // HOME pressed while already home: close all apps, back to the first card
        showAllApps(false);
        focusFirst();
    }

    @Override
    public boolean onKeyDown(int keyCode, KeyEvent event) {
        if (keyCode == KeyEvent.KEYCODE_MENU) {
            App app = null;
            if (allApps.getVisibility() == View.VISIBLE) {
                int position = grid.getSelectedItemPosition();
                if (position >= 0 && position < apps.size()) {
                    app = apps.get(position);
                }
            } else if (getCurrentFocus() != null && getCurrentFocus().getTag() instanceof App) {
                app = (App) getCurrentFocus().getTag();
            }
            if (app != null) {
                showDetails(app);
                return true;
            }
        }
        return super.onKeyDown(keyCode, event);
    }

    /** Draws under the system bars (the banner fills the screen); the content keeps clear. */
    private void applyInsets() {
        final float dp = getResources().getDisplayMetrics().density;
        findViewById(R.id.root).setOnApplyWindowInsetsListener((v, insets) -> {
            Insets bars = insets.getInsets(WindowInsets.Type.systemBars());
            content.setPadding(bars.left + (int) (64 * dp), bars.top + (int) (28 * dp),
                    bars.right + (int) (64 * dp), bars.bottom + (int) (32 * dp));
            allApps.setPadding(bars.left + (int) (64 * dp), bars.top + (int) (32 * dp),
                    bars.right + (int) (64 * dp), bars.bottom);
            return WindowInsets.CONSUMED;
        });
    }

    private void setupAction(View button, int label, Drawable icon, View.OnClickListener click) {
        ((TextView) button.findViewById(R.id.label)).setText(label);
        ((ImageView) button.findViewById(R.id.icon)).setImageDrawable(icon);
        button.setOnClickListener(click);
        button.setOnFocusChangeListener(this::animateFocus);
    }

    private void animateFocus(View v, boolean focused) {
        float scale = focused ? 1.06f : 1f;
        v.animate().scaleX(scale).scaleY(scale)
                .translationZ(focused ? 12 * getResources().getDisplayMetrics().density : 0)
                .setDuration(120).start();
    }

    private void focusFirst() {
        if (sFocusThemeButton) {
            sFocusThemeButton = false;
            themeButton.requestFocus();
        } else if (meetings.getChildCount() > 0) {
            View row = meetings.getChildAt(0);
            ((ViewGroup) row).getChildAt(0).requestFocus();
        } else {
            findViewById(R.id.action_apps).requestFocus();
        }
    }

    private void showAllApps(boolean show) {
        if (show == (allApps.getVisibility() == View.VISIBLE)) {
            return;
        }
        OnBackInvokedDispatcher dispatcher = getOnBackInvokedDispatcher();
        if (show) {
            allApps.setVisibility(View.VISIBLE);
            content.setVisibility(View.INVISIBLE);
            dispatcher.registerOnBackInvokedCallback(
                    OnBackInvokedDispatcher.PRIORITY_DEFAULT + 1, closeAllApps);
            grid.setSelection(0);
            grid.requestFocus();
        } else {
            dispatcher.unregisterOnBackInvokedCallback(closeAllApps);
            allApps.setVisibility(View.GONE);
            content.setVisibility(View.VISIBLE);
            findViewById(R.id.action_apps).requestFocus();
        }
    }

    private boolean isDark() {
        return (getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK)
                == Configuration.UI_MODE_NIGHT_YES;
    }

    /**
     * Switches the system theme, so that the call apps follow; the screen is then built again
     * with the other skin. Without the permission (an update installed over the system app does
     * not get privileged permissions it did not have) only this app switches.
     */
    private void toggleTheme() {
        int mode = isDark() ? UiModeManager.MODE_NIGHT_NO : UiModeManager.MODE_NIGHT_YES;
        UiModeManager ui = getSystemService(UiModeManager.class);
        sFocusThemeButton = true;
        // Without the permission setNightMode() does not throw: it logs "Night mode locked" and
        // does nothing (UiModeManagerService), so check first.
        // (the constant is a system API, not in the public SDK this app is built against)
        if (checkSelfPermission("android.permission.MODIFY_DAY_NIGHT_MODE")
                == PackageManager.PERMISSION_GRANTED) {
            ui.setNightMode(mode);
        } else {
            Log.w(TAG, "no MODIFY_DAY_NIGHT_MODE: switching only this app's theme");
            ui.setApplicationNightMode(mode);
        }
    }

    private void openSettings() {
        try {
            startActivity(new Intent(Settings.ACTION_SETTINGS)
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
        } catch (ActivityNotFoundException e) {
            Toast.makeText(this, getString(R.string.cannot_open, getString(R.string.settings)),
                    Toast.LENGTH_SHORT).show();
        }
    }

    /** Reads the launchable apps off the main thread; only the newest request is shown. */
    private void load() {
        final int request = ++generation;
        loader.execute(() -> {
            PackageManager pm = getPackageManager();
            Intent intent = new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER);
            List<App> all = new ArrayList<>();
            List<App> calls = new ArrayList<>();
            for (ResolveInfo info : pm.queryIntentActivities(intent, 0)) {
                String pkg = info.activityInfo.packageName;
                if (pkg.equals(getPackageName())) {
                    continue;
                }
                ComponentName component = new ComponentName(pkg, info.activityInfo.name);
                Drawable icon = info.loadIcon(pm);
                all.add(new App(component, info.loadLabel(pm).toString(), icon));
                String name = MEETING_APPS.get(pkg);
                if (name != null) {
                    calls.add(new App(component, name, icon));
                }
            }
            Collator collator = Collator.getInstance();
            all.sort((a, b) -> collator.compare(a.label, b.label));
            calls.sort((a, b) -> collator.compare(a.label, b.label));
            App web = findBrowser(pm);
            main.post(() -> {
                if (request != generation) {
                    return;
                }
                apps.clear();
                apps.addAll(all);
                adapter.notifyDataSetChanged();
                meetingApps.clear();
                meetingApps.addAll(calls);
                browser = web;
                showMeetingApps();
            });
        });
    }

    /** The default web browser, or the first one if none is the default. */
    private App findBrowser(PackageManager pm) {
        Intent view = new Intent(Intent.ACTION_VIEW, Uri.parse("https://example.org/"))
                .addCategory(Intent.CATEGORY_BROWSABLE);
        ResolveInfo choice = pm.resolveActivity(view, PackageManager.MATCH_DEFAULT_ONLY);
        String pkg = null;
        if (choice != null && choice.activityInfo != null
                && !"android".equals(choice.activityInfo.packageName)) {
            pkg = choice.activityInfo.packageName;
        } else {
            List<ResolveInfo> all = pm.queryIntentActivities(view, 0);
            if (!all.isEmpty()) {
                pkg = all.get(0).activityInfo.packageName;
            }
        }
        if (pkg == null) {
            return null;
        }
        Intent launch = pm.getLaunchIntentForPackage(pkg);
        if (launch == null || launch.getComponent() == null) {
            return null;
        }
        try {
            // Until a real browser is installed, the only one is AOSP's WebView test shell, whose
            // name ("WebView Shell") means nothing to a user: show it as "Web browser".
            String label = WEBVIEW_SHELL.equals(pkg) ? getString(R.string.browser)
                    : pm.getApplicationLabel(pm.getApplicationInfo(pkg, 0)).toString();
            return new App(launch.getComponent(), label, pm.getApplicationIcon(pkg));
        } catch (PackageManager.NameNotFoundException e) {
            return null;
        }
    }

    private void showMeetingApps() {
        // focus the first card when the list first appears, and again if the focused card goes
        View focused = getCurrentFocus();
        boolean refocus = !shown || focused == null || focused.getTag() instanceof App;
        shown = true;
        meetings.removeAllViews();
        int count = meetingApps.size();
        noMeetingApps.setVisibility(count == 0 ? View.VISIBLE : View.GONE);
        float dp = getResources().getDisplayMetrics().density;
        // up to four: large cards; five or more: smaller ones, five per row
        boolean large = count <= 4;
        int width = (int) ((large ? 248 : 200) * dp);
        int height = (int) ((large ? 232 : 184) * dp);
        int icon = (int) ((large ? 112 : 88) * dp);
        int gap = (int) ((large ? 32 : 24) * dp);
        LinearLayout row = null;
        for (int i = 0; i < count; i++) {
            if (i % CARDS_PER_ROW == 0) {
                row = new LinearLayout(this);
                row.setOrientation(LinearLayout.HORIZONTAL);
                LinearLayout.LayoutParams rp = new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
                if (i > 0) {
                    rp.topMargin = gap;
                }
                meetings.addView(row, rp);
            }
            App app = meetingApps.get(i);
            View card = getLayoutInflater().inflate(R.layout.meeting_tile, row, false);
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(width, height);
            if (i % CARDS_PER_ROW > 0) {
                lp.leftMargin = gap;
            }
            ImageView image = card.findViewById(R.id.icon);
            image.getLayoutParams().width = icon;
            image.getLayoutParams().height = icon;
            image.setImageDrawable(app.icon);
            TextView label = card.findViewById(R.id.label);
            label.setText(app.label);
            if (!large) {
                label.setTextSize(20);
            }
            card.setTag(app);
            card.setContentDescription(app.label);
            card.setOnClickListener(v -> launch(app));
            card.setOnLongClickListener(v -> {
                showDetails(app);
                return true;
            });
            card.setOnFocusChangeListener(this::animateFocus);
            row.addView(card, lp);
        }

        browserButton.setVisibility(browser != null ? View.VISIBLE : View.GONE);
        if (browser != null) {
            ((TextView) browserButton.findViewById(R.id.label)).setText(browser.label);
            ((ImageView) browserButton.findViewById(R.id.icon)).setImageDrawable(browser.icon);
        }
        if (refocus && allApps.getVisibility() != View.VISIBLE) {
            focusFirst();
        }
    }

    private void launch(App app) {
        Intent intent = new Intent(Intent.ACTION_MAIN)
                .addCategory(Intent.CATEGORY_LAUNCHER)
                .setComponent(app.component)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_RESET_TASK_IF_NEEDED);
        try {
            startActivity(intent);
        } catch (ActivityNotFoundException | SecurityException e) {
            Toast.makeText(this, getString(R.string.cannot_open, app.label), Toast.LENGTH_SHORT)
                    .show();
        }
    }

    private void showDetails(App app) {
        Intent intent = new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                Uri.fromParts("package", app.component.getPackageName(), null))
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        try {
            startActivity(intent);
        } catch (ActivityNotFoundException e) {
            Toast.makeText(this, getString(R.string.cannot_open, app.label), Toast.LENGTH_SHORT)
                    .show();
        }
    }

    private void updateClock() {
        Date now = new Date();
        clock.setText(DateFormat.getTimeFormat(this).format(now));
        date.setText(DateFormat.format(
                DateFormat.getBestDateTimePattern(Locale.getDefault(), "EEEEdMMMM"), now));
    }

    private final class AppAdapter extends BaseAdapter {
        @Override
        public int getCount() {
            return apps.size();
        }

        @Override
        public Object getItem(int position) {
            return apps.get(position);
        }

        @Override
        public long getItemId(int position) {
            return position;
        }

        @Override
        public View getView(int position, View convertView, ViewGroup parent) {
            View tile = convertView != null ? convertView
                    : getLayoutInflater().inflate(R.layout.tile, parent, false);
            App app = apps.get(position);
            ((ImageView) tile.findViewById(R.id.icon)).setImageDrawable(app.icon);
            ((TextView) tile.findViewById(R.id.label)).setText(app.label);
            return tile;
        }
    }
}
