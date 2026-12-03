# SPDX-License-Identifier: Apache-2.0
#
# Checks H.264 streams made with `codectest transcode` from the CTS clips against the limits of
# CTS VideoEncoderTargetBitrateTest (largest one-second window of the stream at most 1.15 x the
# bitrate for CBR, 2 x for VBR) and VideoEncoderPsnrTest (every frame Y, U and V >= 30 dB,
# average of (4 Y + U + V) / 6 >= 35 dB, against ffmpeg's decode of the source clip).
#
# Input: a directory of streams named <clip>-<cbr|vbr>-<bit/s>.h264, clip "bd" for
# AVICON-MOBILE-BirthdayHalfway (1080p) or "rv" for AVICON-MOBILE-River (720p), 30 fps, 300 frames.
# Optional <name>.log next to a stream: the encoder's per-frame trace
# (`setprop debug.hello.c2enc.trace true`, `logcat -s HelloAvcEncoder`) for average QPs.
# PSNR is computed for the 25 and 15 Mbit/s streams when the directory of source clips is given.
# Needs ffmpeg, ffprobe and numpy.
#
# Usage: python3 rate-check.py <stream dir> [source clip dir]
import os, re, subprocess, sys
import numpy as np

def sizes(path):
    out = subprocess.run(["ffprobe", "-v", "error", "-show_entries", "packet=size,flags", "-of", "csv=p=0", path],
                         capture_output=True, text=True).stdout.split()
    return [(int(x.split(",")[0]), "K" in x.split(",")[1]) for x in out]

def windows(sz, fps=30):
    b = [s for s, _ in sz]
    c = np.cumsum([0] + b)
    return max(c[i + fps] - c[i] for i in range(len(b) - fps + 1)) * 8

def frames(path, w, h, n):
    p = subprocess.Popen(["ffmpeg", "-v", "error", "-i", path, "-frames:v", str(n), "-f", "rawvideo", "-pix_fmt", "yuv420p", "-"],
                         stdout=subprocess.PIPE)
    fs = w * h * 3 // 2
    while True:
        d = p.stdout.read(fs)
        if len(d) < fs: break
        a = np.frombuffer(d, np.uint8)
        yield a[:w*h].reshape(h, w), a[w*h:w*h*5//4].reshape(h//2, w//2), a[w*h*5//4:].reshape(h//2, w//2)

def psnr(a, b):
    m = np.mean((a.astype(np.int32) - b.astype(np.int32)) ** 2)
    return 99.0 if m == 0 else 10 * np.log10(255 * 255 / m)

d = sys.argv[1]
src = {"bd": "AVICON-MOBILE-BirthdayHalfway-SI17-CRUW03-L-420-8bit-SDR-1080p-30fps.mp4",
       "rv": "AVICON-MOBILE-River-SO03-CRW01-L-420-8bit-SDR-720p-30fps.mp4"}
print("run                      frames  kbit/s  asked  ratio  max 1-s window  limit  pass   QP I/P avg  IDR bytes avg/max")
for f in sorted(os.listdir(d)):
    if not f.endswith(".h264"): continue
    n = f[:-5]; clip, mode, rate = n.split("-"); rate = int(rate)
    sz = sizes(os.path.join(d, f))
    total = sum(s for s, _ in sz) * 8 / (len(sz) / 30)
    win = windows(sz)
    lim = 1.15 if mode == "cbr" else 2.0
    qi, qp = [], []
    log = os.path.join(d, n + ".log")
    for line in (open(log) if os.path.exists(log) else []):
        m = re.match(r"frame \d+ (\w) qp (\d+)", line)
        if m: (qi if m.group(1) == "I" else qp).append(int(m.group(2)))
    idr = [s for s, k in sz if k]
    print("%-24s %6d %7.0f %6.0f %6.2f %15.2f %6.2f  %-5s %5.1f/%-5.1f %8.0f/%-8.0f" % (
        n, len(sz), total / 1000, rate / 1000, total / rate, win / rate, lim, "yes" if win / rate <= lim else "NO",
        np.mean(qi) if qi else -1, np.mean(qp) if qp else -1, np.mean(idr) if idr else 0, max(idr) if idr else 0))
if len(sys.argv) > 2:
    for f in sorted(os.listdir(d)):
        if not f.endswith(".h264") or not re.search(r"-(25000000|15000000)\.h264$", f): continue
        clip = f.split("-")[0]; w, h = (1920, 1080) if clip == "bd" else (1280, 720)
        ys, us, vs, ws = [], [], [], []
        for (a, b) in zip(frames(os.path.join(sys.argv[2], src[clip]), w, h, 300), frames(os.path.join(d, f), w, h, 300)):
            y, u, v = psnr(a[0], b[0]), psnr(a[1], b[1]), psnr(a[2], b[2])
            ys.append(y); us.append(u); vs.append(v); ws.append((4 * y + u + v) / 6)
        ok = min(min(ys), min(us), min(vs)) >= 30 and np.mean(ws) >= 35
        print("%-24s PSNR %d frames: Y min %.1f avg %.1f, U min %.1f, V min %.1f, weighted avg %.2f -> %s" % (
            f[:-5], len(ys), min(ys), np.mean(ys), min(us), min(vs), np.mean(ws), "pass" if ok else "FAIL"))
