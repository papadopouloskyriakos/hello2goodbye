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
import android.database.ContentObserver;
import android.graphics.Color;
import android.graphics.Insets;
import android.graphics.Outline;
import android.graphics.Typeface;
import android.graphics.drawable.AdaptiveIconDrawable;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.InsetDrawable;
import android.graphics.drawable.LayerDrawable;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.provider.CalendarContract;
import android.provider.Settings;
import android.text.Editable;
import android.text.SpannableStringBuilder;
import android.text.Spanned;
import android.text.TextWatcher;
import android.text.format.DateFormat;
import android.text.style.ForegroundColorSpan;
import android.text.style.TypefaceSpan;
import android.util.Log;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewOutlineProvider;
import android.view.WindowInsets;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.BaseAdapter;
import android.widget.EditText;
import android.widget.FrameLayout;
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
 * Home screen for the HELLO in a meeting room, laid out as a title card: whatever the remote is
 * on (an app, a meeting's Join, a button) is named in large type above a row of the installed
 * video call apps, so that the room can read from the sofa what OK will open. On the right are
 * today's video meetings from the synced calendar, each with Join, and a field for a meeting link
 * or code. Wordmark and clock at the top; network state and quiet buttons (browser, all apps,
 * Settings, light/dark) at the bottom. A meeting that starts within ten minutes takes the focus,
 * so that one press of OK joins it.
 *
 * Remote: the D-pad moves, OK opens, MENU opens an app's page in Settings, BACK closes the
 * all-apps view. Mouse: pointing names the item, a click opens it, a long click opens the
 * Settings page.
 */
public class HomeActivity extends Activity {
    private static final String TAG = "Hello2goodbyeHome";

    /**
     * Video call apps shown in the icon row when installed, with the name they are known by (the
     * launcher labels are shorter or longer: "Meet", "Teams", "Zoom Workplace").
     */
    private static final Map<String, String> MEETING_APPS = new LinkedHashMap<>();
    static {
        MEETING_APPS.put(MeetingLinks.MEET, "Google Meet");
        MEETING_APPS.put(MeetingLinks.JITSI, "Jitsi Meet");
        MEETING_APPS.put(MeetingLinks.TEAMS, "Microsoft Teams");
        MEETING_APPS.put(MeetingLinks.TALK, "Nextcloud Talk");
        MEETING_APPS.put(MeetingLinks.ZOOM, "Zoom");
        MEETING_APPS.put("com.cisco.wx2.android", "Webex");
        MEETING_APPS.put("com.Slack", "Slack");
        MEETING_APPS.put("com.glip.mobile", "RingCentral");
    }

    /** A meeting this close to its start (or running) takes the focus. */
    private static final long SOON_MS = 10 * 60 * 1000;
    /** ... but only when nobody has touched the remote for this long. */
    private static final long IDLE_MS = 60 * 1000;
    /** Meetings listed by name; the rest are counted. */
    private static final int AGENDA_ROWS = 2;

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

    /** What the title card shows for a view. */
    private static final class Card {
        final CharSequence title;
        final CharSequence hint;

        Card(CharSequence title, CharSequence hint) {
            this.title = title;
            this.hint = hint;
        }
    }

    private final ExecutorService loader = Executors.newSingleThreadExecutor();
    private final Handler main = new Handler(Looper.getMainLooper());
    private final List<App> apps = new ArrayList<>();
    private final List<App> meetingApps = new ArrayList<>();
    private final AppAdapter adapter = new AppAdapter();
    private App browser;
    private int appsGeneration;
    private int agendaGeneration;
    /** The icon row has been shown and focused once. */
    private boolean shown;
    private long lastInput;
    /** The Join of a meeting that starts soon, if one is listed. */
    private View soonJoin;

    private View content;
    private View allApps;
    private GridView grid;
    private LinearLayout icons;
    private TextView title;
    private TextView hint;
    private LinearLayout today;
    private LinearLayout agenda;
    private TextView agendaNote;
    private TextView joinLabel;
    private EditText link;
    private TextView linkJoin;
    private TextView clock;
    private TextView date;
    private TextView status;
    private TextView browserButton;
    private ImageView themeButton;
    private ConnectivityManager connectivity;
    private CharSequence shownTitle = "";
    private CharSequence shownHint = "";

    private final OnBackInvokedCallback closeAllApps = () -> showAllApps(false);

    private final BroadcastReceiver packageReceiver = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            loadApps();
        }
    };

    private final BroadcastReceiver timeReceiver = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            updateClock();
            loadAgenda();
        }
    };

    private final ContentObserver calendarObserver = new ContentObserver(main) {
        @Override
        public void onChange(boolean selfChange) {
            // a sync writes many rows: read once it has settled
            main.removeCallbacks(reloadAgenda);
            main.postDelayed(reloadAgenda, 2000);
        }
    };
    private final Runnable reloadAgenda = this::loadAgenda;
    private boolean observingCalendar;

    private final ConnectivityManager.NetworkCallback networkCallback =
            new ConnectivityManager.NetworkCallback() {
        @Override
        public void onCapabilitiesChanged(Network net, NetworkCapabilities caps) {
            main.post(() -> showNetwork(caps));
        }

        @Override
        public void onLost(Network net) {
            main.post(() -> showNetwork(null));
        }
    };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.home);
        content = findViewById(R.id.content);
        allApps = findViewById(R.id.all_apps);
        grid = findViewById(R.id.apps);
        icons = findViewById(R.id.icons);
        title = findViewById(R.id.title);
        hint = findViewById(R.id.hint);
        today = findViewById(R.id.today);
        agenda = findViewById(R.id.agenda);
        agendaNote = findViewById(R.id.agenda_note);
        joinLabel = findViewById(R.id.join_label);
        link = findViewById(R.id.link);
        linkJoin = findViewById(R.id.link_join);
        clock = findViewById(R.id.clock);
        date = findViewById(R.id.date);
        status = findViewById(R.id.status);
        browserButton = findViewById(R.id.action_browser);
        themeButton = findViewById(R.id.action_theme);
        connectivity = getSystemService(ConnectivityManager.class);

        ((TextView) findViewById(R.id.wordmark)).setText(wordmark());
        applyInsets();

        grid.setAdapter(adapter);
        grid.setOnItemClickListener((parent, view, position, id) -> launch(apps.get(position)));
        grid.setOnItemLongClickListener((parent, view, position, id) -> {
            showDetails(apps.get(position));
            return true;
        });

        setupAction(browserButton, null, v -> {
            if (browser != null) {
                launch(browser);
            }
        });
        setupAction(findViewById(R.id.action_apps), new Card(getString(R.string.all_apps),
                getString(R.string.all_apps_hint)), v -> showAllApps(true));
        setupAction(findViewById(R.id.action_settings), new Card(getString(R.string.settings),
                getString(R.string.settings_hint)), v -> openSettings());
        boolean dark = isDark();
        // the button offers the other skin
        themeButton.setImageResource(dark ? R.drawable.ic_light : R.drawable.ic_dark);
        themeButton.setContentDescription(getString(dark ? R.string.to_light : R.string.to_dark));
        setupAction(themeButton, new Card(getString(dark ? R.string.to_light : R.string.to_dark),
                getString(R.string.theme_hint)), v -> toggleTheme());

        setupLinkField();

        IntentFilter packages = new IntentFilter();
        packages.addAction(Intent.ACTION_PACKAGE_ADDED);
        packages.addAction(Intent.ACTION_PACKAGE_REMOVED);
        packages.addAction(Intent.ACTION_PACKAGE_CHANGED);
        packages.addDataScheme("package");
        registerReceiver(packageReceiver, packages, Context.RECEIVER_NOT_EXPORTED);

        // Back on the home screen has nowhere to go
        getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                OnBackInvokedDispatcher.PRIORITY_DEFAULT, () -> { });
        loadApps();
    }

    @Override
    protected void onStart() {
        super.onStart();
        showNetwork(null);
        connectivity.registerDefaultNetworkCallback(networkCallback);
        try {
            getContentResolver().registerContentObserver(CalendarContract.CONTENT_URI, true,
                    calendarObserver);
            observingCalendar = true;
        } catch (SecurityException e) {
            Log.w(TAG, "calendar changes not observable: " + e);
        }
    }

    @Override
    protected void onStop() {
        connectivity.unregisterNetworkCallback(networkCallback);
        if (observingCalendar) {
            getContentResolver().unregisterContentObserver(calendarObserver);
            observingCalendar = false;
        }
        main.removeCallbacks(reloadAgenda);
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
        loadAgenda();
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
        // HOME pressed while already home: close all apps, back to the start
        showAllApps(false);
        link.setText("");
        focusFirst();
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        lastInput = SystemClock.uptimeMillis();
        return super.dispatchKeyEvent(event);
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        lastInput = SystemClock.uptimeMillis();
        return super.dispatchGenericMotionEvent(event);
    }

    @Override
    public boolean dispatchTouchEvent(MotionEvent event) {
        lastInput = SystemClock.uptimeMillis();
        return super.dispatchTouchEvent(event);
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

    /** Draws under the system bars; the content keeps clear of them. */
    private void applyInsets() {
        final float dp = getResources().getDisplayMetrics().density;
        findViewById(R.id.root).setOnApplyWindowInsetsListener((v, insets) -> {
            Insets bars = insets.getInsets(WindowInsets.Type.systemBars());
            content.setPadding(bars.left + (int) (72 * dp), bars.top + (int) (26 * dp),
                    bars.right + (int) (72 * dp), bars.bottom + (int) (28 * dp));
            allApps.setPadding(bars.left + (int) (72 * dp), bars.top + (int) (36 * dp),
                    bars.right + (int) (72 * dp), bars.bottom);
            return WindowInsets.CONSUMED;
        });
    }

    /** "hello2goodbye" as in the boot animation: Roboto, the 2 bold in the accent colour. */
    private CharSequence wordmark() {
        SpannableStringBuilder s = new SpannableStringBuilder();
        append(s, "hello", new ForegroundColorSpan(getColor(R.color.wm_hello)));
        append(s, "2", new ForegroundColorSpan(getColor(R.color.wm_two)),
                new TypefaceSpan(Typeface.create(Typeface.SANS_SERIF, 700, false)));
        append(s, "goodbye", new ForegroundColorSpan(getColor(R.color.wm_goodbye)));
        return s;
    }

    private static void append(SpannableStringBuilder s, String text, Object... spans) {
        int start = s.length();
        s.append(text);
        for (Object span : spans) {
            s.setSpan(span, start, s.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        }
    }

    // ---- the title card -------------------------------------------------------------------

    /** Every focusable item names itself in the title card under the remote's focus or a pointer. */
    private void bindCard(View v, Card card) {
        v.setTag(R.id.card, card);
        v.setOnHoverListener((view, event) -> {
            if (event.getAction() == MotionEvent.ACTION_HOVER_ENTER) {
                showCard(view);
            } else if (event.getAction() == MotionEvent.ACTION_HOVER_EXIT) {
                showCard(getCurrentFocus());
            }
            return false;
        });
    }

    private void onItemFocus(View v, boolean focused) {
        if (focused) {
            showCard(v);
        }
    }

    private void showCard(View v) {
        Card card = v == null ? null : (Card) v.getTag(R.id.card);
        if (card == null) {
            card = defaultCard();
        }
        setCard(card.title, card.hint);
    }

    private Card defaultCard() {
        if (meetingApps.isEmpty()) {
            return new Card(getString(R.string.no_meeting_apps),
                    getString(R.string.no_meeting_apps_hint));
        }
        return new Card(meetingApps.get(0).label, getString(R.string.press_ok));
    }

    /** A short fade marks the change, so that the eye notices it from across the room. */
    private void setCard(CharSequence newTitle, CharSequence newHint) {
        boolean titleChanged = !newTitle.toString().equals(shownTitle.toString());
        boolean hintChanged = !newHint.toString().equals(shownHint.toString());
        if (titleChanged) {
            shownTitle = newTitle;
            title.setText(newTitle);
            title.setAlpha(0.25f);
            title.setTranslationY(6 * getResources().getDisplayMetrics().density);
            title.animate().alpha(1f).translationY(0).setDuration(160).start();
        }
        if (hintChanged) {
            shownHint = newHint;
            hint.setText(newHint);
            if (!titleChanged) {
                hint.setAlpha(0.25f);
                hint.animate().alpha(1f).setDuration(160).start();
            }
        }
    }

    // ---- buttons ---------------------------------------------------------------------------

    private void setupAction(View button, Card card, View.OnClickListener click) {
        bindCard(button, card);
        button.setOnClickListener(click);
        button.setOnFocusChangeListener(this::onItemFocus);
    }

    private void focusFirst() {
        if (sFocusThemeButton) {
            sFocusThemeButton = false;
            themeButton.requestFocus();
        } else if (soonJoin != null) {
            soonJoin.requestFocus();
        } else if (icons.getChildCount() > 0) {
            icons.getChildAt(0).requestFocus();
        } else {
            findViewById(R.id.action_apps).requestFocus();
        }
        showCard(getCurrentFocus());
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

    private void showNetwork(NetworkCapabilities caps) {
        int text;
        boolean bad;
        if (caps == null) {
            text = R.string.net_none;
            bad = true;
        } else if (!caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET)
                || !caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_VALIDATED)) {
            text = R.string.net_no_internet;
            bad = true;
        } else if (caps.hasTransport(NetworkCapabilities.TRANSPORT_WIFI)) {
            text = R.string.net_wifi;
            bad = false;
        } else if (caps.hasTransport(NetworkCapabilities.TRANSPORT_ETHERNET)) {
            text = R.string.net_ethernet;
            bad = false;
        } else {
            text = R.string.net_connected;
            bad = false;
        }
        status.setText(text);
        status.setTextColor(getColor(bad ? R.color.alarm : R.color.mist));
        status.setTypeface(Typeface.create(getResources().getFont(R.font.ahn), bad ? 600 : 400,
                false));
    }

    // ---- the link field --------------------------------------------------------------------

    private void setupLinkField() {
        Card fieldCard = new Card(getString(R.string.join_title), getString(R.string.join_hint));
        bindCard(link, fieldCard);
        link.setOnFocusChangeListener(this::onItemFocus);
        link.setOnEditorActionListener((v, action, event) -> {
            if (action == EditorInfo.IME_ACTION_GO || action == EditorInfo.IME_ACTION_DONE
                    || (event != null && event.getKeyCode() == KeyEvent.KEYCODE_ENTER
                            && event.getAction() == KeyEvent.ACTION_DOWN)) {
                joinTyped();
                return true;
            }
            return false;
        });
        link.addTextChangedListener(new TextWatcher() {
            @Override
            public void beforeTextChanged(CharSequence s, int start, int count, int after) {
            }

            @Override
            public void onTextChanged(CharSequence s, int start, int before, int count) {
            }

            @Override
            public void afterTextChanged(Editable s) {
                joinLabel.setText(R.string.join_field_label);
                joinLabel.setTextColor(getColor(R.color.mist));
                linkJoin.setTag(R.id.card, typedCard());
            }
        });
        setupAction(linkJoin, typedCard(), v -> joinTyped());
    }

    /** The Join next to the field names the app the typed link would open in. */
    private Card typedCard() {
        Uri uri = MeetingLinks.parse(link.getText().toString());
        if (uri == null) {
            return new Card(getString(R.string.join_title), getString(R.string.join_hint));
        }
        return new Card(openerLabel(MeetingLinks.intent(this, uri)), uri.toString());
    }

    private void joinTyped() {
        Uri uri = MeetingLinks.parse(link.getText().toString());
        if (uri == null) {
            joinLabel.setText(R.string.join_not_understood);
            joinLabel.setTextColor(getColor(R.color.alarm));
            return;
        }
        getSystemService(InputMethodManager.class).hideSoftInputFromWindow(link.getWindowToken(), 0);
        if (open(MeetingLinks.intent(this, uri), uri.toString())) {
            link.setText("");
        }
    }

    private boolean open(Intent intent, String what) {
        try {
            startActivity(intent);
            return true;
        } catch (ActivityNotFoundException | SecurityException e) {
            Toast.makeText(this, getString(R.string.cannot_open, what), Toast.LENGTH_SHORT).show();
            return false;
        }
    }

    /** The name of the app an intent opens: the known name of a call app, else its label. */
    private String openerLabel(Intent intent) {
        String pkg = MeetingLinks.opener(this, intent);
        if (pkg == null) {
            return browser != null ? browser.label : getString(R.string.web_browser);
        }
        String known = MEETING_APPS.get(pkg);
        if (known != null) {
            return known;
        }
        if (WEBVIEW_SHELL.equals(pkg)) {
            return getString(R.string.web_browser);
        }
        PackageManager pm = getPackageManager();
        try {
            return pm.getApplicationLabel(pm.getApplicationInfo(pkg, 0)).toString();
        } catch (PackageManager.NameNotFoundException e) {
            return getString(R.string.web_browser);
        }
    }

    // ---- today's meetings ------------------------------------------------------------------

    private void loadAgenda() {
        final int request = ++agendaGeneration;
        final long now = System.currentTimeMillis();
        loader.execute(() -> {
            Agenda.Day day = Agenda.read(this, now);
            List<Intent> intents = new ArrayList<>();
            List<String> openers = new ArrayList<>();
            for (Agenda.Meeting m : day.meetings) {
                Intent in = MeetingLinks.intent(this, m.link);
                intents.add(in);
                openers.add(openerLabel(in));
            }
            main.post(() -> {
                if (request == agendaGeneration && !isDestroyed()) {
                    showAgenda(day, intents, openers, now);
                }
            });
        });
    }

    private void showAgenda(Agenda.Day day, List<Intent> intents, List<String> openers, long now) {
        View focused = getCurrentFocus();
        boolean focusInAgenda = focused != null && isInside(focused, agenda);
        agenda.removeAllViews();
        soonJoin = null;
        today.setVisibility(day.available ? View.VISIBLE : View.GONE);
        if (!day.available) {
            if (focusInAgenda) {
                focusFirst();
            }
            return;
        }
        java.text.DateFormat time = DateFormat.getTimeFormat(this);
        int rows = Math.min(AGENDA_ROWS, day.meetings.size());
        View firstJoin = null;
        for (int i = 0; i < rows; i++) {
            Agenda.Meeting m = day.meetings.get(i);
            Intent intent = intents.get(i);
            View row = getLayoutInflater().inflate(R.layout.meeting_row, agenda, false);
            boolean running = m.begin <= now;
            String when = running ? getString(R.string.now) : time.format(new Date(m.begin));
            String name = m.title == null || m.title.trim().isEmpty()
                    ? getString(R.string.untitled_meeting) : m.title.trim();
            TextView whenView = row.findViewById(R.id.time);
            whenView.setText(when);
            if (running) {
                whenView.setTextColor(getColor(R.color.ember));
            }
            ((TextView) row.findViewById(R.id.name)).setText(name);
            ((TextView) row.findViewById(R.id.opener)).setText(openers.get(i));
            View join = row.findViewById(R.id.join);
            join.setContentDescription(getString(R.string.join) + " " + name);
            String hintText = running ? getString(R.string.meeting_running_hint, name)
                    : getString(R.string.meeting_hint, when, name);
            setupAction(join, new Card(openers.get(i), hintText), v -> open(intent, name));
            agenda.addView(row);
            View rule = new View(this);
            rule.setBackgroundColor(getColor(R.color.rule));
            agenda.addView(rule, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, Math.max(1,
                            (int) getResources().getDisplayMetrics().density)));
            if (i == 0) {
                firstJoin = join;
                if (m.begin - now <= SOON_MS) {
                    soonJoin = join;
                }
            }
        }
        int more = day.meetings.size() - rows;
        if (rows == 0) {
            agendaNote.setText(R.string.nothing_today);
            agendaNote.setVisibility(View.VISIBLE);
        } else if (more > 0) {
            agendaNote.setText(getResources().getQuantityString(R.plurals.more_today, more, more));
            agendaNote.setVisibility(View.VISIBLE);
        } else {
            agendaNote.setVisibility(View.GONE);
        }

        // keep the remote where it was; move it to a meeting about to start only when the room
        // has left the remote alone for a while
        boolean idle = SystemClock.uptimeMillis() - lastInput > IDLE_MS;
        if (soonJoin != null && allApps.getVisibility() != View.VISIBLE
                && (idle || focused == null)) {
            soonJoin.requestFocus();
        } else if (focusInAgenda) {
            // the focused meeting is gone (ended, moved, deleted): the next one, else the apps
            if (firstJoin != null) {
                firstJoin.requestFocus();
            } else {
                focusFirst();
            }
        }
        showCard(getCurrentFocus());
    }

    private static boolean isInside(View v, View parent) {
        for (View p = v; p != null; p = p.getParent() instanceof View ? (View) p.getParent() : null) {
            if (p == parent) {
                return true;
            }
        }
        return false;
    }

    // ---- apps ------------------------------------------------------------------------------

    /** Reads the launchable apps off the main thread; only the newest request is shown. */
    private void loadApps() {
        final int request = ++appsGeneration;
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
                if (request != appsGeneration || isDestroyed()) {
                    return;
                }
                apps.clear();
                apps.addAll(all);
                adapter.notifyDataSetChanged();
                meetingApps.clear();
                meetingApps.addAll(calls);
                browser = web;
                showMeetingApps();
                // the openers of listed meetings may have changed with the installed apps
                loadAgenda();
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
            String label = WEBVIEW_SHELL.equals(pkg) ? getString(R.string.web_browser)
                    : pm.getApplicationLabel(pm.getApplicationInfo(pkg, 0)).toString();
            return new App(launch.getComponent(), label, pm.getApplicationIcon(pkg));
        } catch (PackageManager.NameNotFoundException e) {
            return null;
        }
    }

    /** The call apps as bare icons in one row, sized so that they fit the left column. */
    private void showMeetingApps() {
        View focused = getCurrentFocus();
        boolean refocus = !shown || focused == null || focused.getTag() instanceof App;
        shown = true;
        icons.removeAllViews();
        float dp = getResources().getDisplayMetrics().density;
        int count = meetingApps.size();
        // left column: 1136 dp of content minus the right column (440) and the gap (36), plus
        // the 12 dp the row reaches left for the focus ring
        int available = 672;
        int iconDp = count == 0 ? 96 : Math.max(56, Math.min(96, available / count - 34));
        int pad = 12;
        for (int i = 0; i < count; i++) {
            App app = meetingApps.get(i);
            FrameLayout cell = new FrameLayout(this);
            int p = (int) (pad * dp);
            cell.setPadding(p, p, p, p);
            cell.setForeground(getDrawable(R.drawable.icon_focus));
            cell.setFocusable(true);
            cell.setClickable(true);
            ImageView image = new ImageView(this);
            image.setImageDrawable(shaped(app.icon));
            image.setScaleType(ImageView.ScaleType.FIT_CENTER);
            if (app.icon instanceof AdaptiveIconDrawable) {
                roundCorners(image, 22f / 96f);
            }
            cell.addView(image, new FrameLayout.LayoutParams(
                    (int) (iconDp * dp), (int) (iconDp * dp)));
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            if (i > 0) {
                lp.leftMargin = (int) (10 * dp);
            }
            cell.setTag(app);
            cell.setContentDescription(app.label);
            bindCard(cell, new Card(app.label, getString(R.string.press_ok)));
            cell.setOnClickListener(v -> launch(app));
            cell.setOnLongClickListener(v -> {
                showDetails(app);
                return true;
            });
            cell.setOnFocusChangeListener((v, has) -> {
                float scale = has ? 1.12f : 1f;
                v.animate().scaleX(scale).scaleY(scale).setDuration(120).start();
                onItemFocus(v, has);
            });
            icons.addView(cell, lp);
        }

        browserButton.setVisibility(browser != null ? View.VISIBLE : View.GONE);
        if (browser != null) {
            bindCard(browserButton, new Card(browser.label, getString(R.string.browser_hint)));
        }
        if (refocus && allApps.getVisibility() != View.VISIBLE) {
            focusFirst();
        } else {
            showCard(getCurrentFocus());
        }
    }

    /**
     * App icons in one shape: an adaptive icon's layers drawn into a rounded square (the
     * system's own mask would make them circles), other icons as they are.
     */
    private static Drawable shaped(Drawable icon) {
        // a copy per view: the icon row and the all-apps grid draw the same app at other sizes,
        // and a drawable has one set of bounds
        Drawable.ConstantState state = icon.getConstantState();
        Drawable own = state != null ? state.newDrawable().mutate() : icon;
        if (!(own instanceof AdaptiveIconDrawable)) {
            return own;
        }
        AdaptiveIconDrawable a = (AdaptiveIconDrawable) own;
        Drawable bg = a.getBackground() != null ? a.getBackground() : new ColorDrawable(Color.WHITE);
        Drawable fg = a.getForeground() != null ? a.getForeground()
                : new ColorDrawable(Color.TRANSPARENT);
        // the layers are 1.5 times the visible icon (AdaptiveIconDrawable's extra inset)
        return new InsetDrawable(new LayerDrawable(new Drawable[] {bg, fg}),
                -AdaptiveIconDrawable.getExtraInsetFraction());
    }

    private static void roundCorners(View v, float fraction) {
        v.setOutlineProvider(new ViewOutlineProvider() {
            @Override
            public void getOutline(View view, Outline outline) {
                outline.setRoundRect(0, 0, view.getWidth(), view.getHeight(),
                        view.getWidth() * fraction);
            }
        });
        v.setClipToOutline(true);
    }

    private void launch(App app) {
        Intent intent = new Intent(Intent.ACTION_MAIN)
                .addCategory(Intent.CATEGORY_LAUNCHER)
                .setComponent(app.component)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_RESET_TASK_IF_NEEDED);
        open(intent, app.label);
    }

    private void showDetails(App app) {
        Intent intent = new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                Uri.fromParts("package", app.component.getPackageName(), null))
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        open(intent, app.label);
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
            ImageView image = tile.findViewById(R.id.icon);
            image.setImageDrawable(shaped(app.icon));
            if (app.icon instanceof AdaptiveIconDrawable) {
                roundCorners(image, 22f / 96f);
            } else {
                image.setClipToOutline(false);
            }
            ((TextView) tile.findViewById(R.id.label)).setText(app.label);
            return tile;
        }
    }
}
