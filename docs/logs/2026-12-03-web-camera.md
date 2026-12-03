# 2026-12-03: the camera in a web page (WebRTC in the built-in browser)

Device: Android 17 from eMMC, SELinux enforcing. Browser: the build's "WebView Browser"
(`org.chromium.webview_shell`, WebView 145), the default app for web links. Page: the public
WebRTC sample `https://webrtc.github.io/samples/src/content/getusermedia/gum/`, which only shows
the local camera; nothing is sent anywhere. Why it matters: the fallback for meeting services
without a usable app is their web client.

## Steps and results

1. Opened the page, pressed "Open camera" (found and tapped with `uiautomator`).
2. Android asked "Allow WebView Shell to take pictures and record video?"; answered "While using
   the app".
3. The camera opened: `CameraService::connect ... org.chromium.webview_shell ... API version 2`,
   the external camera HAL streamed 640x480 at 30 fps into Chromium's capture (`ImageReader`,
   YUV_420_888), and the page logged `Got stream with constraints` and `Using video device:
   camera 0, facing front`.
4. The video area stayed empty. Asked through WebView's DevTools socket, the page's `<video>`
   element had 640x480 frames and `readyState` 4, its track was live, but it was paused at time 0:
   WebView only starts media playback after a user gesture, and the sample relies on autoplay.
5. `play()` run as if from a user gesture (DevTools `Runtime.evaluate` with `userGesture`): the
   picture appeared, and over 5 s the element showed 29.6 frames per second with none dropped.

Afterwards the browser was closed and the camera permission revoked again.

## What this means

The path from the camera to a web page works at full frame rate. Meeting web clients start their
video after the user clicks to join, which counts as a gesture, so the autoplay rule should not
get in their way; pages that rely on autoplay alone stay blank in this browser. Whether a given
meeting service accepts this browser (it identifies itself as a WebView) is a separate question,
not tested.
