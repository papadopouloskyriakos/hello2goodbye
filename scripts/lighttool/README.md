# lighttool

Drives the app-controllable lights through Android's LightsService, the way an app with the
`CONTROL_DEVICE_LIGHTS` permission does through `LightsManager`, from the command line with
`app_process` (no app, no UI). The Shell package holds that permission, so it works from
`adb shell` without root. On the HELLO the only such light is the LED ring
(`android/device/solaborate/hello/lights/`).

- `list`: the lights apps can use, with their capabilities;
- `color <RRGGBB> <seconds>`: one colour;
- `blink <seconds> [<on ms> <off ms>]`: white on and off (400 ms each by default), endless;
- `fade <seconds> [<ms>]`: white to dark and back, linear (1 s each way by default);
- `call <seconds>`: posts a notification like the one a video call app shows for a ringing call
  (category `call`, call type incoming) as the Shell package on a silent channel, then cancels it.
  Tests notification listeners such as the home app's `CallLight`.

The light session ends when the tool exits, and the light returns to what it showed before.

Build (on the build host, against the tree's SDK; Java 21 for `d8`):

```
A=~/hello-build/aosp; J=$A/prebuilts/jdk/jdk21/linux-x86
$J/bin/javac --release 11 -cp $A/prebuilts/sdk/current/public/android.jar -d cls LightTool.java
PATH=$J/bin:$PATH $A/out/host/linux-x86/bin/d8 --min-api 28 --output . cls/*.class
mv classes.dex lighttool.dex
```

Run:

```
adb push lighttool.dex /data/local/tmp/
adb shell app_process -cp /data/local/tmp/lighttool.dex /system/bin LightTool list
adb shell app_process -cp /data/local/tmp/lighttool.dex /system/bin LightTool blink 10
```

Verified 2026-12-03 (see `docs/logs/2026-12-03-led-ring.md`).
