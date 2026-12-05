// SPDX-License-Identifier: Apache-2.0
package org.hello2goodbye.home;

import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.net.Uri;

import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Meeting links and codes: what a person types into the link field, and what calendar events
 * carry in their description or location. Each link is opened in the app of its service when that
 * app is installed, else in the web browser.
 *
 * Link forms checked on the HELLO with the installed apps (2026-12-05): meet.google.com/code
 * opens Meet; zoom.us/j/id (also company subdomains) opens Zoom; teams.microsoft.com/l/meetup-join,
 * teams.microsoft.com/meet/id and teams.live.com/meet/id open Teams; meet.jit.si/room opens Jitsi
 * Meet. Nextcloud Talk registers no web links, only nextcloudtalk://[user@]host/[base/]call/token
 * (its DeepLinkHandler), so a Talk web link is rewritten to that form.
 */
final class MeetingLinks {
    static final String MEET = "com.google.android.apps.tachyon";
    static final String ZOOM = "us.zoom.videomeetings";
    static final String TEAMS = "com.microsoft.teams";
    static final String JITSI = "org.jitsi.meet";
    static final String TALK = "com.nextcloud.talk2";

    private static final Pattern WEB_LINK =
            Pattern.compile("https?://[^\\s<>\"'()\\[\\]]+", Pattern.CASE_INSENSITIVE);
    private static final Pattern MEET_CODE = Pattern.compile("[a-z]{3}-?[a-z]{4}-?[a-z]{3}");
    private static final Pattern ZOOM_ID = Pattern.compile("[0-9]{9,11}");
    private static final Pattern TEAMS_ID = Pattern.compile("[0-9]{12,15}");
    /** Talk's room tokens (DeepLinkHandler: 4 to 32 letters and digits). */
    private static final Pattern TALK_PATH =
            Pattern.compile("(.*?)(?:/index\\.php)?/call/([a-zA-Z0-9]{4,32})/?");

    private MeetingLinks() {
    }

    /**
     * What a person typed: a web link (with or without https://), an app link, a Google Meet
     * code, a Zoom meeting ID, or a Teams meeting ID followed by its passcode. Null when it is
     * none of these.
     */
    static Uri parse(String typed) {
        String s = typed.trim();
        if (s.isEmpty()) {
            return null;
        }
        if (s.contains("://")) {
            return Uri.parse(s);
        }
        if (!s.contains(" ") && s.indexOf('.') > 0) {
            return Uri.parse("https://" + s);
        }
        String compact = s.replaceAll("[\\s-]", "").toLowerCase(Locale.ROOT);
        if (MEET_CODE.matcher(compact).matches()) {
            return Uri.parse("https://meet.google.com/" + compact.substring(0, 3) + "-"
                    + compact.substring(3, 7) + "-" + compact.substring(7));
        }
        if (ZOOM_ID.matcher(compact).matches()) {
            return Uri.parse("https://zoom.us/j/" + compact);
        }
        // Teams: "123 456 789 012 AbCdEf", the passcode being the last word
        String[] words = s.split("\\s+");
        if (words.length >= 2) {
            String passcode = words[words.length - 1];
            StringBuilder id = new StringBuilder();
            for (int i = 0; i < words.length - 1; i++) {
                id.append(words[i]);
            }
            if (TEAMS_ID.matcher(id).matches() && !passcode.matches("[0-9]+")) {
                return Uri.parse("https://teams.microsoft.com/meet/" + id + "?p="
                        + Uri.encode(passcode));
            }
        }
        return null;
    }

    /** The first meeting link in a calendar event's text, or null. Other links are ignored. */
    static Uri find(CharSequence... texts) {
        for (CharSequence text : texts) {
            if (text == null) {
                continue;
            }
            Matcher m = WEB_LINK.matcher(text);
            while (m.find()) {
                Uri uri = Uri.parse(trimTrailing(m.group()));
                if (isMeeting(uri)) {
                    return uri;
                }
            }
        }
        return null;
    }

    /** Punctuation that ends a sentence is not part of a link written in it. */
    private static String trimTrailing(String link) {
        int end = link.length();
        while (end > 0 && ".,;:!?".indexOf(link.charAt(end - 1)) >= 0) {
            end--;
        }
        return link.substring(0, end);
    }

    private static boolean isMeeting(Uri uri) {
        String host = host(uri);
        String path = uri.getPath() == null ? "" : uri.getPath();
        if (host.equals("meet.google.com")) {
            return MEET_CODE.matcher(path.replace("/", "").toLowerCase(Locale.ROOT)).matches();
        }
        if (host.equals("zoom.us") || host.endsWith(".zoom.us")) {
            return path.startsWith("/j/") || path.startsWith("/w/") || path.startsWith("/my/");
        }
        if (host.equals("teams.microsoft.com")) {
            return path.startsWith("/l/meetup-join/") || path.startsWith("/meet/");
        }
        if (host.equals("teams.live.com")) {
            return path.startsWith("/meet/");
        }
        if (host.equals("meet.jit.si") || host.equals("8x8.vc")) {
            return path.length() > 1;
        }
        if (host.endsWith(".webex.com")) {
            return true;
        }
        return TALK_PATH.matcher(path).matches();
    }

    /** The app made for this link, or null for links that only a browser opens. */
    static String service(Uri uri) {
        String host = host(uri);
        String scheme = uri.getScheme() == null ? "" : uri.getScheme().toLowerCase(Locale.ROOT);
        if (scheme.equals("nextcloudtalk")) {
            return TALK;
        }
        if (host.equals("meet.google.com")) {
            return MEET;
        }
        if (host.equals("zoom.us") || host.endsWith(".zoom.us") || scheme.startsWith("zoom")) {
            return ZOOM;
        }
        if (host.equals("teams.microsoft.com") || host.equals("teams.live.com")) {
            return TEAMS;
        }
        if (host.equals("meet.jit.si") || host.equals("8x8.vc")) {
            return JITSI;
        }
        if (uri.getPath() != null && TALK_PATH.matcher(uri.getPath()).matches()) {
            return TALK;
        }
        return null;
    }

    /**
     * The intent that opens the link: in its service's app when installed, else whatever Android
     * opens it with (the default browser, or an app verified for the link).
     */
    static Intent intent(Context context, Uri uri) {
        PackageManager pm = context.getPackageManager();
        String app = service(uri);
        if (TALK.equals(app) && !"nextcloudtalk".equals(uri.getScheme())) {
            Matcher m = TALK_PATH.matcher(uri.getPath());
            if (m.matches()) {
                Uri talk = Uri.parse("nextcloudtalk://" + uri.getEncodedAuthority() + m.group(1)
                        + "/call/" + m.group(2));
                Intent in = view(talk).setPackage(TALK);
                if (pm.resolveActivity(in, 0) != null) {
                    return in;
                }
            }
            return view(uri);
        }
        if (app != null) {
            Intent in = view(uri).setPackage(app);
            if (pm.resolveActivity(in, 0) != null) {
                return in;
            }
        }
        return view(uri);
    }

    /** The package an intent from intent() starts, or null when Android would ask. */
    static String opener(Context context, Intent intent) {
        if (intent.getPackage() != null) {
            return intent.getPackage();
        }
        ResolveInfo info = context.getPackageManager()
                .resolveActivity(intent, PackageManager.MATCH_DEFAULT_ONLY);
        if (info == null || info.activityInfo == null
                || "android".equals(info.activityInfo.packageName)) {
            return null;
        }
        return info.activityInfo.packageName;
    }

    private static Intent view(Uri uri) {
        return new Intent(Intent.ACTION_VIEW, uri)
                .addCategory(Intent.CATEGORY_BROWSABLE)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
    }

    private static String host(Uri uri) {
        return uri.getHost() == null ? "" : uri.getHost().toLowerCase(Locale.ROOT);
    }
}
