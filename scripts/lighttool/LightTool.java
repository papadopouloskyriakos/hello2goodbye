// SPDX-License-Identifier: Apache-2.0
//
// Drives the device's app-controllable lights through Android's LightsService, the same way an
// app with CONTROL_DEVICE_LIGHTS does through LightsManager. Run with app_process as the shell
// user (the Shell package holds that permission). "call" posts an incoming-call notification as
// the Shell package instead, to test a notification listener such as the home app's CallLight.
// See README.md.

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.graphics.drawable.Icon;
import android.hardware.lights.ColorSequence;
import android.hardware.lights.Light;
import android.hardware.lights.LightState;
import android.hardware.lights.MultiLightEffect;
import android.os.Binder;
import android.os.IBinder;

import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.Collections;
import java.util.List;

public class LightTool {
    private static Object service;

    private static Object call(String name, Class<?>[] types, Object... args) throws Exception {
        Method m = service.getClass().getMethod(name, types);
        return m.invoke(service, args);
    }

    private static void usage() {
        System.err.println("usage: LightTool list");
        System.err.println("       LightTool color <RRGGBB> <seconds>");
        System.err.println("       LightTool blink <seconds> [<on ms> <off ms>]   white, endless");
        System.err.println("       LightTool fade <seconds> [<ms>]                white <-> dark, linear");
        System.err.println("       LightTool call <seconds>   incoming-call notification from the Shell");
        System.exit(2);
    }

    private static IBinder getService(String name) throws Exception {
        return (IBinder) Class.forName("android.os.ServiceManager")
                .getMethod("getService", String.class).invoke(null, name);
    }

    private static void setField(Object o, String name, Object value) throws Exception {
        Field f = o.getClass().getDeclaredField(name);
        f.setAccessible(true);
        f.set(o, value);
    }

    // A notification like the ones video call apps post for a ringing call (category call, call
    // type incoming), posted as the Shell package on a low-importance channel (no sound, no
    // heads-up), then cancelled.
    private static void call(long seconds) throws Exception {
        final String pkg = "com.android.shell", channel = "lighttool_call", tag = "lighttool";
        Object nm = Class.forName("android.app.INotificationManager$Stub")
                .getMethod("asInterface", IBinder.class).invoke(null, getService("notification"));
        Class<?> slice = Class.forName("android.content.pm.ParceledListSlice");
        Object channels = slice.getConstructor(List.class).newInstance(Collections.singletonList(
                new NotificationChannel(channel, "LightTool test call",
                        NotificationManager.IMPORTANCE_LOW)));
        nm.getClass().getMethod("createNotificationChannels", String.class, slice)
                .invoke(nm, pkg, channels);

        Notification n = new Notification();
        n.category = Notification.CATEGORY_CALL;
        n.extras.putInt(Notification.EXTRA_CALL_TYPE, Notification.CallStyle.CALL_TYPE_INCOMING);
        n.extras.putString(Notification.EXTRA_TITLE, "LightTool test call");
        setField(n, "mChannelId", channel);
        setField(n, "mSmallIcon",
                Icon.createWithResource("android", android.R.drawable.ic_dialog_info));
        nm.getClass().getMethod("enqueueNotificationWithTag", String.class, String.class,
                String.class, int.class, Notification.class, int.class)
                .invoke(nm, pkg, pkg, tag, 1, n, 0);
        System.out.println("incoming-call notification posted as " + pkg + " for " + seconds + " s");
        try {
            Thread.sleep(seconds * 1000);
        } finally {
            nm.getClass().getMethod("cancelNotificationWithTag", String.class, String.class,
                    String.class, int.class, int.class).invoke(nm, pkg, pkg, tag, 1, 0);
            System.out.println("notification cancelled");
        }
    }

    public static void main(String[] args) throws Exception {
        if (args.length >= 2 && args[0].equals("call")) {
            call(Long.parseLong(args[1]));
            return;
        }
        // ILightsManager is not public: the service binder, then its proxy, by reflection
        service = Class.forName("android.hardware.lights.ILightsManager$Stub")
                .getMethod("asInterface", IBinder.class).invoke(null, getService("lights"));

        @SuppressWarnings("unchecked")
        List<Light> lights = (List<Light>) call("getLights", new Class<?>[0]);
        if (args.length == 0 || args[0].equals("list")) {
            for (Light l : lights) {
                System.out.printf("id %d ordinal %d type %d name %s rgb %b animation %b"
                        + " min update %d ms%n", l.getId(), l.getOrdinal(), l.getType(),
                        l.getName(), l.hasRgbControl(), l.hasAnimationControl(),
                        l.getMinUpdatePeriodMillis());
            }
            System.out.println(lights.size() + " light(s)");
            return;
        }
        if (args.length < 2) usage();

        Light ring = null;
        for (Light l : lights) {
            if (l.getType() == Light.LIGHT_TYPE_APPLICATION) ring = l;
        }
        if (ring == null) {
            System.err.println("no light of type APPLICATION");
            System.exit(1);
        }

        final int white = 0xffffffff, dark = 0xff000000;
        final IBinder token = new Binder();
        call("openSession", new Class<?>[] {IBinder.class, int.class}, token, 0);
        try {
            long seconds;
            switch (args[0]) {
                case "color": {
                    if (args.length < 3) usage();
                    int color = 0xff000000 | Integer.parseInt(args[1], 16);
                    seconds = Long.parseLong(args[2]);
                    call("setLightStates",
                            new Class<?>[] {IBinder.class, int[].class, LightState[].class},
                            token, new int[] {ring.getId()},
                            new LightState[] {new LightState.Builder().setColor(color).build()});
                    break;
                }
                case "blink":
                case "fade": {
                    boolean blink = args[0].equals("blink");
                    seconds = Long.parseLong(args[1]);
                    long on = args.length > 2 ? Long.parseLong(args[2]) : (blink ? 400 : 1000);
                    long off = args.length > 3 ? Long.parseLong(args[3]) : on;
                    ColorSequence sequence = new ColorSequence.Builder()
                            .setInterpolationMode(blink ? ColorSequence.INTERPOLATION_MODE_NONE
                                    : ColorSequence.INTERPOLATION_MODE_LINEAR)
                            .addControlPoint(0, blink ? white : dark)
                            .addControlPoint(on, blink ? dark : white)
                            .addControlPoint(off, blink ? white : dark)
                            .build();
                    MultiLightEffect effect = new MultiLightEffect.Builder()
                            .addLightSequence(ring, sequence)
                            .setIterations(0)
                            .build();
                    call("setLightEffect", new Class<?>[] {IBinder.class, MultiLightEffect.class},
                            token, effect);
                    break;
                }
                default:
                    usage();
                    return;
            }
            System.out.println(args[0] + " on light " + ring.getId() + " for " + seconds + " s");
            Thread.sleep(seconds * 1000);
        } finally {
            call("closeSession", new Class<?>[] {IBinder.class}, token);
            System.out.println("session closed");
        }
    }
}
