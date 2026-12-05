// SPDX-License-Identifier: Apache-2.0
package org.hello2goodbye.home;

import android.content.Context;
import android.graphics.Color;
import android.util.Log;

import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.TimeZone;

/**
 * The home screen's background: a sky that follows the sun where the HELLO is. Two colours, at the
 * top (zenith) and the bottom (horizon) of the screen, chosen by the sun's elevation: deep indigo
 * at night, violet and rose in twilight, a warm horizon at sunrise and sunset, blue by day. It
 * changes too slowly to see, so nothing stands still on the TV all day.
 *
 * <p>The place comes from the time zone (the coordinates of its principal city, res/raw/zones.txt
 * from the IANA time zone database), so no location permission or network is needed. Time zones
 * without a place, such as GMT on a new install, get a day of twelve hours at the equator, on the
 * time zone's offset.
 *
 * <p>Every colour keeps the skin's text readable: on the dark skin text 11:1 and secondary text
 * 5.3:1 or more, on the light skin 13.8:1 and 5.1:1 (WCAG 2 contrast, checked for every
 * elevation from -90 to 90 degrees and every point between top and bottom).
 */
final class Daylight {
    private static final String TAG = "Hello2goodbyeHome";

    /** Sun elevation in degrees, then the top and the bottom colour, dark skin. */
    private static final int[][] DARK = {
            {-90, 0x121A2C, 0x1E1C36}, // night
            {-12, 0x152040, 0x2E2448}, // nautical twilight: violet low down
            {-5, 0x1C2A50, 0x45283C}, // civil twilight: rose
            {0, 0x1F3054, 0x4C2C1C}, // the sun on the horizon: ember
            {6, 0x1E3458, 0x43301E}, // low sun
            {18, 0x183658, 0x1C3848}, // day
            {90, 0x16365C, 0x1A3846},
    };

    /** The same for the light skin: pale tints, as light as the old flat background. */
    private static final int[][] LIGHT = {
            {-90, 0xECECF6, 0xEEEDF5},
            {-12, 0xEBEAF7, 0xF3EBF4},
            {-5, 0xEAEDF8, 0xFAEBEC},
            {0, 0xE9EFF8, 0xFCEDDE},
            {6, 0xE6F0F9, 0xFBF0E0},
            {18, 0xE4F0FA, 0xF1F5F7},
            {90, 0xE2EFFA, 0xF2F6F8},
    };

    private String zone;
    private double latitude;
    private double longitude;

    /** Top and bottom colour (opaque ARGB) for now, for the dark or the light skin. */
    int[] colours(Context context, long millis, boolean dark) {
        return colours(elevation(context, millis), dark);
    }

    double elevation(Context context, long millis) {
        place(context);
        return sunElevation(millis, latitude, longitude);
    }

    static int[] colours(double elevation, boolean dark) {
        int[][] keys = dark ? DARK : LIGHT;
        if (elevation <= keys[0][0]) {
            return new int[] {opaque(keys[0][1]), opaque(keys[0][2])};
        }
        for (int i = 1; i < keys.length; i++) {
            if (elevation <= keys[i][0]) {
                double t = (elevation - keys[i - 1][0]) / (keys[i][0] - keys[i - 1][0]);
                return new int[] {mix(keys[i - 1][1], keys[i][1], t),
                        mix(keys[i - 1][2], keys[i][2], t)};
            }
        }
        int[] last = keys[keys.length - 1];
        return new int[] {opaque(last[1]), opaque(last[2])};
    }

    /**
     * The sun's elevation above the horizon in degrees, without refraction: the low-precision
     * formulas of the Astronomical Almanac (good to about 0.01 degree for this century).
     */
    static double sunElevation(long millis, double latitude, double longitude) {
        double n = millis / 86400000.0 + 2440587.5 - 2451545.0; // days since J2000.0
        double meanLongitude = (280.460 + 0.9856474 * n) % 360;
        double anomaly = Math.toRadians((357.528 + 0.9856003 * n) % 360);
        double eclipticLongitude = Math.toRadians(meanLongitude + 1.915 * Math.sin(anomaly)
                + 0.020 * Math.sin(2 * anomaly));
        double obliquity = Math.toRadians(23.439 - 0.0000004 * n);
        double rightAscension = Math.atan2(Math.cos(obliquity) * Math.sin(eclipticLongitude),
                Math.cos(eclipticLongitude));
        double declination = Math.asin(Math.sin(obliquity) * Math.sin(eclipticLongitude));
        double siderealHours = (18.697374558 + 24.06570982441908 * n) % 24;
        double hourAngle = Math.toRadians(siderealHours * 15 + longitude) - rightAscension;
        double lat = Math.toRadians(latitude);
        return Math.toDegrees(Math.asin(Math.sin(lat) * Math.sin(declination)
                + Math.cos(lat) * Math.cos(declination) * Math.cos(hourAngle)));
    }

    private void place(Context context) {
        TimeZone tz = TimeZone.getDefault();
        String id = tz.getID();
        if (id.equals(zone)) {
            return;
        }
        zone = id;
        String canonical = android.icu.util.TimeZone.getCanonicalID(id);
        double[] found = null;
        try (BufferedReader in = new BufferedReader(new InputStreamReader(
                context.getResources().openRawResource(R.raw.zones), StandardCharsets.US_ASCII))) {
            for (String line; (line = in.readLine()) != null; ) {
                if (line.startsWith("#")) {
                    continue;
                }
                String[] f = line.split(" ");
                if (f.length == 3 && (f[0].equals(id) || f[0].equals(canonical))) {
                    found = new double[] {Double.parseDouble(f[1]), Double.parseDouble(f[2])};
                    break;
                }
            }
        } catch (IOException | RuntimeException e) {
            Log.w(TAG, "time zone places not readable: " + e);
        }
        if (found != null) {
            latitude = found[0];
            longitude = found[1];
        } else {
            latitude = 0;
            longitude = tz.getRawOffset() / 3600000.0 * 15;
        }
    }

    private static int mix(int a, int b, double t) {
        int r = (int) Math.round(Color.red(a) + (Color.red(b) - Color.red(a)) * t);
        int g = (int) Math.round(Color.green(a) + (Color.green(b) - Color.green(a)) * t);
        int bl = (int) Math.round(Color.blue(a) + (Color.blue(b) - Color.blue(a)) * t);
        return Color.rgb(r, g, bl);
    }

    private static int opaque(int rgb) {
        return 0xff000000 | rgb;
    }
}
