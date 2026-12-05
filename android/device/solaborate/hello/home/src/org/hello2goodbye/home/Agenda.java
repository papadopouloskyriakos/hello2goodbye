// SPDX-License-Identifier: Apache-2.0
package org.hello2goodbye.home;

import android.Manifest;
import android.content.ContentResolver;
import android.content.ContentUris;
import android.content.Context;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.net.Uri;
import android.provider.CalendarContract;
import android.provider.CalendarContract.Instances;
import android.util.Log;

import java.util.ArrayList;
import java.util.Calendar;
import java.util.List;

/**
 * Today's video meetings from the calendars synced to the HELLO (CalendarContract). Only events
 * with a meeting link are listed: the screen faces a room, and other appointments of the account
 * are nobody else's business. All-day, declined and cancelled events are left out, and so are
 * meetings that have ended.
 */
final class Agenda {
    private static final String TAG = "Hello2goodbyeHome";

    static final class Meeting {
        final long begin;
        final long end;
        final String title;
        final Uri link;

        Meeting(long begin, long end, String title, Uri link) {
            this.begin = begin;
            this.end = end;
            this.title = title;
            this.link = link;
        }
    }

    /** What the calendar holds for the rest of today. */
    static final class Day {
        /** False without calendar access or without any calendar: the Today list stays hidden. */
        final boolean available;
        final List<Meeting> meetings;

        Day(boolean available, List<Meeting> meetings) {
            this.available = available;
            this.meetings = meetings;
        }
    }

    private static final String[] PROJECTION = {
        Instances.BEGIN, Instances.END, Instances.TITLE, Instances.DESCRIPTION,
        Instances.EVENT_LOCATION,
    };

    // eventStatus and selfAttendeeStatus can be NULL; NULL != 2 would drop the row
    private static final String SELECTION = Instances.ALL_DAY + "=0 AND "
            + Instances.VISIBLE + "=1 AND "
            + "(" + Instances.STATUS + " IS NULL OR " + Instances.STATUS + "!="
            + Instances.STATUS_CANCELED + ") AND "
            + "(" + Instances.SELF_ATTENDEE_STATUS + " IS NULL OR "
            + Instances.SELF_ATTENDEE_STATUS + "!="
            + CalendarContract.Attendees.ATTENDEE_STATUS_DECLINED + ")";

    private Agenda() {
    }

    /** Reads the rest of today; call off the main thread. */
    static Day read(Context context, long now) {
        if (context.checkSelfPermission(Manifest.permission.READ_CALENDAR)
                != PackageManager.PERMISSION_GRANTED) {
            return new Day(false, new ArrayList<>());
        }
        ContentResolver resolver = context.getContentResolver();
        List<Meeting> meetings = new ArrayList<>();
        try {
            try (Cursor calendars = resolver.query(CalendarContract.Calendars.CONTENT_URI,
                    new String[] {CalendarContract.Calendars._ID},
                    CalendarContract.Calendars.VISIBLE + "=1", null, null)) {
                if (calendars == null || calendars.getCount() == 0) {
                    return new Day(false, meetings);
                }
            }
            Calendar day = Calendar.getInstance();
            day.setTimeInMillis(now);
            day.set(Calendar.HOUR_OF_DAY, 0);
            day.set(Calendar.MINUTE, 0);
            day.set(Calendar.SECOND, 0);
            day.set(Calendar.MILLISECOND, 0);
            long start = day.getTimeInMillis();
            day.add(Calendar.DAY_OF_MONTH, 1);
            long endOfDay = day.getTimeInMillis();
            Uri.Builder uri = Instances.CONTENT_URI.buildUpon();
            ContentUris.appendId(uri, start);
            ContentUris.appendId(uri, endOfDay);
            try (Cursor c = resolver.query(uri.build(), PROJECTION, SELECTION, null,
                    Instances.BEGIN + " ASC")) {
                while (c != null && c.moveToNext()) {
                    long begin = c.getLong(0);
                    long end = c.getLong(1);
                    if (end <= now || begin >= endOfDay) {
                        continue;
                    }
                    Uri link = MeetingLinks.find(c.getString(3), c.getString(4));
                    if (link != null) {
                        meetings.add(new Meeting(begin, end, c.getString(2), link));
                    }
                }
            }
        } catch (RuntimeException e) {
            // a provider that is missing or refuses: no list rather than no home screen
            Log.w(TAG, "calendar not readable: " + e);
            return new Day(false, new ArrayList<>());
        }
        return new Day(true, meetings);
    }
}
