# Echo test: TV sound back into the microphone, scored by WebRTC's echo canceller

Measures what a call app's echo canceller gets on the HELLO: a far-end signal is played through
the call-audio path to the TV, the microphone records the room at the same time, and WebRTC's
audio processing (AEC3, the echo canceller of Chrome, WebView and libwebrtc apps) is run on the
recording afterwards, with the far end as its reference, in the order a call app would hand the
two streams over. Nobody needs to be in the room; the TV plays test speech for 45 s per run.

Verified 2026-12-05 on the HELLO with a TV (results in
[../../docs/logs/2026-12-05-echo.md](../../docs/logs/2026-12-05-echo.md)).

| File | What it does |
|---|---|
| `farend.py` | Deterministic speech-like far end: 2 s silence, 8 x (3 s talk + 2 s pause), 2 s tail; active RMS set in dBFS |
| `EchoProbe.java` | Runs on the device with `app_process` as root: plays the far end with `USAGE_VOICE_COMMUNICATION` and records `VOICE_COMMUNICATION` (or another source) in 10 ms blocks; writes the recording and the time of every write and read |
| `aec3run.cpp` | Feeds far end and recording to WebRTC's audio processing in that order, 10 ms frames, delay hint 150 ms as libwebrtc's Android audio layer reports; `aec` = echo canceller + high-pass, `call` = plus noise suppression (high); prints the canceller's statistics once per second |
| `aec3-compare.py` | Echo level in the far end's talk segments and noise in its pauses, before and after the canceller |

## Steps

1. Far end, 48 kHz: `python3 farend.py farend48.raw -34 48`. -24 dBFS active RMS (peak -12) is a
   loud far end; -34 is enough for a comparison.
2. Build `EchoProbe` (Android SDK `android.jar`, Java 21 for d8):
   `javac --release 11 -cp android.jar -d classes EchoProbe.java` then
   `d8 --min-api 30 --lib android.jar --output . classes/*.class`; push `classes.dex` as
   `/data/local/tmp/echoprobe.dex` and the far end to `/data/local/tmp/`.
3. Run as root, nothing else playing:
   `app_process -cp /data/local/tmp/echoprobe.dex /system/bin EchoProbe /data/local/tmp/ep-run1 7 /data/local/tmp/farend48.raw keep`
   (source 7 = VOICE_COMMUNICATION; last argument `keep|off|on` for the platform noise
   suppressor). Pull `ep-run1.rec.wav` and `ep-run1.times.txt` into `data/`. The recording holds
   the room's sound: delete it after the analysis.
4. Build `aec3run` against webrtc-audio-processing v2.1 (freedesktop.org, meson): copy
   `aec3run.cpp` to its `examples/`, add
   `executable('aec3run', 'aec3run.cpp', include_directories: top_incdir, dependencies: [audio_processing_dep, absl_dep])`
   to `examples/meson.build`, build.
5. `aec3run aec farend48.raw data/ep-run1.rec.wav data/ep-run1.times.txt out/run1.aec.raw` (and
   `call` into `out/run1.call.raw`).
6. `python3 aec3-compare.py farend48.raw run1`: per run, the echo in the raw recording, the
   residual echo after the canceller, the noise, and how far the residual stays above the noise.

Also check the recording itself: runs of exact zeros (64 samples or more) mean audio was lost on
the way, and samples at full scale mean the microphone clipped, which no echo canceller can undo.
