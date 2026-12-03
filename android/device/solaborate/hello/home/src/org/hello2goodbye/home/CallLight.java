// SPDX-License-Identifier: Apache-2.0
package org.hello2goodbye.home;

import android.app.Notification;
import android.hardware.lights.ColorSequence;
import android.hardware.lights.Light;
import android.hardware.lights.LightState;
import android.hardware.lights.LightsManager;
import android.hardware.lights.LightsRequest;
import android.hardware.lights.MultiLightEffect;
import android.service.notification.NotificationListenerService;
import android.service.notification.StatusBarNotification;
import android.util.Log;

/**
 * Blinks the LED ring around the camera while a call rings.
 *
 * Video call apps announce an incoming call with a notification of category "call": with
 * Notification.CallStyle it carries the call type "incoming", older ones open a full-screen
 * screen instead. While such a notification is shown, this listener asks LightsManager to blink
 * the ring (the light of type APPLICATION that the HELLO's light HAL offers); when it goes away
 * (answered, declined, missed), it closes the session and the ring returns to what it showed
 * before. The camera light has priority in the light HAL, so the ring stays steady white while the
 * camera is on.
 *
 * Only a notification's category, call type and full-screen intent are read; nothing is stored or
 * logged except the posting app's package name.
 */
public class CallLight extends NotificationListenerService {
    private static final String TAG = "CallLight";
    private static final int WHITE = 0xffffffff;
    private static final int DARK = 0xff000000;
    private static final long BLINK_MS = 400;

    private LightsManager.LightsSession mSession;

    static boolean isIncomingCall(Notification n) {
        if (!Notification.CATEGORY_CALL.equals(n.category)) return false;
        int type = n.extras.getInt(Notification.EXTRA_CALL_TYPE, 0);
        if (type != 0) return type == Notification.CallStyle.CALL_TYPE_INCOMING;
        return n.fullScreenIntent != null;
    }

    @Override
    public void onListenerConnected() {
        update();
    }

    @Override
    public void onListenerDisconnected() {
        setBlinking(false, null);
    }

    @Override
    public void onNotificationPosted(StatusBarNotification sbn) {
        update();
    }

    @Override
    public void onNotificationRemoved(StatusBarNotification sbn) {
        update();
    }

    @Override
    public void onDestroy() {
        setBlinking(false, null);
        super.onDestroy();
    }

    private void update() {
        StatusBarNotification[] active;
        try {
            active = getActiveNotifications();
        } catch (RuntimeException e) {
            Log.w(TAG, "cannot read the notifications: " + e);
            return;
        }
        String caller = null;
        if (active != null) {
            for (StatusBarNotification sbn : active) {
                if (isIncomingCall(sbn.getNotification())) {
                    caller = sbn.getPackageName();
                    break;
                }
            }
        }
        setBlinking(caller != null, caller);
    }

    private void setBlinking(boolean on, String caller) {
        if (on == (mSession != null)) return;
        if (!on) {
            mSession.close();
            mSession = null;
            Log.i(TAG, "incoming call over: ring released");
            return;
        }
        LightsManager lights = getSystemService(LightsManager.class);
        Light ring = null;
        if (lights != null) {
            for (Light l : lights.getLights()) {
                if (l.getType() == Light.LIGHT_TYPE_APPLICATION) ring = l;
            }
        }
        if (ring == null) {
            Log.w(TAG, "incoming call (" + caller + "), but no light to blink");
            return;
        }
        LightsRequest request;
        if (ring.hasAnimationControl()) {
            ColorSequence blink = new ColorSequence.Builder()
                    .setInterpolationMode(ColorSequence.INTERPOLATION_MODE_NONE)
                    .addControlPoint(0, WHITE)
                    .addControlPoint(BLINK_MS, DARK)
                    .addControlPoint(BLINK_MS, WHITE)
                    .build();
            request = new LightsRequest.Builder()
                    .setEffect(new MultiLightEffect.Builder()
                            .addLightSequence(ring, blink)
                            .setIterations(0)
                            .build())
                    .build();
        } else {
            request = new LightsRequest.Builder()
                    .addLight(ring, new LightState.Builder().setColor(WHITE).build())
                    .build();
        }
        mSession = lights.openSession();
        mSession.requestLights(request);
        Log.i(TAG, "incoming call (" + caller + "): ring blinks");
    }
}
