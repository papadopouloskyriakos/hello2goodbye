# 2026-12-03: no platform echo canceller

Device: Android 17 from eMMC, SELinux enforcing, AOSP's default AIDL audio HAL.

## Background

The HELLO has no speaker of its own: call audio comes out of the TV, a metre or two from the
microphone. Something has to remove the far end's voice from what the microphone picks up (echo
cancellation), or the other side of a call hears itself. On phones the vendor's audio DSP does
this for the `VOICE_COMMUNICATION` capture source; meeting apps also carry their own echo
cancellers.

## What Android reported

The vendor image used AOSP's example effects file
(`hardware/interfaces/audio/aidl/default/audio_effects_config.xml`). It lists AOSP's software
echo canceller and noise suppressor and applies both to every `VOICE_COMMUNICATION` capture. A
small query run with `app_process` (`AcousticEchoCanceler.isAvailable()`,
`NoiseSuppressor.isAvailable()`, `AudioEffect.queryEffects()`):

```
AcousticEchoCanceler.isAvailable true
NoiseSuppressor.isAvailable true
AutomaticGainControl.isAvailable false
...
effect Acoustic Echo Canceler | The Android Open Source Project | type 7b491460-8d4d-11e0-bd61-0002a5d5c51b
```

## Why that echo canceller cannot work here

An echo canceller needs the signal that is being played (the reference) next to the microphone
signal. In this build nothing gives it one:

- AudioFlinger runs pre-processing effects in the capture path only.
- The default AIDL HAL refuses effects on its streams (`StreamCommonImpl::addEffect` returns
  `EX_UNSUPPORTED_OPERATION`), so the HAL cannot feed one either.
- The AIDL effect itself (`frameworks/av/media/libeffects/preprocessing/aidl/PreProcessingContext.cpp`,
  `process()`) passes its own microphone input to `ProcessReverseStream()` as the reference and
  then returns that reverse output. Each effect has its own processing module, so this did not
  disturb the noise suppressor after it; it just did nothing useful.

WebRTC already knows this: `WebRtcAudioEffects` treats an echo canceller with this AOSP UUID
(`bb392ec0-8d4d-11e0-a896-0002a5d5c51b`) as not available, so WebRTC-based apps keep their own.
Other apps that ask `AcousticEchoCanceler.isAvailable()` were told there is one.

## Change

The device now ships its own copy of the effects file
(`android/device/solaborate/hello/audio/audio_effects_config.xml`): AOSP's file without the echo
canceller entry and without applying it to `VOICE_COMMUNICATION`. Noise suppression stays.

## Result

After installing the vendor image with this file: boot as before (52 s), and the same query
prints

```
AcousticEchoCanceler.isAvailable false
NoiseSuppressor.isAvailable true
AutomaticGainControl.isAvailable false
```

with Noise Suppression still listed. Camera recordings with sound still work (two rounds; the
AAC track checked with `ffprobe` on the PC). Whether a meeting app's own echo canceller copes with
the TV's delay and volume can only be heard in a real call, which has not been made yet.
