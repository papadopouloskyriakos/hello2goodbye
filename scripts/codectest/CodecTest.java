// SPDX-License-Identifier: Apache-2.0
import android.media.Image;
import android.media.MediaCodec;
import android.media.MediaCodecInfo;
import android.media.MediaCodecList;
import android.media.MediaExtractor;
import android.media.MediaFormat;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.nio.ByteBuffer;

/**
 * list | decode <file> <codec name> | encode <codec name> <w> <h> <frames> <bit/s> <out.h264> [...] |
 * transcode <in.mp4> <encoder> <bit/s> <out.h264> [...]: MediaCodec check without a UI, run with
 * app_process.
 */
public class CodecTest {
    // Moving test picture: a gradient that scrolls 4 pixels per frame, and a grey checkered square
    // that moves on its own. Colour moves with what it belongs to, as in camera pictures (Cb
    // scrolls with the gradient, the square is grey), so motion search finds it.
    static void pattern(byte[] y, byte[] u, byte[] v, int w, int h, int f) {
        int bx = (f * 7) % (w - 128), by = (f * 3) % (h - 128);
        for (int j = 0; j < h; j++)
            for (int i = 0; i < w; i++) {
                int val = ((i + f * 4) & 255) / 2 + ((j * 255) / h) / 2;
                if (i >= bx && i < bx + 128 && j >= by && j < by + 128) val = ((i / 8 + j / 8) & 1) != 0 ? 235 : 16;
                y[j * w + i] = (byte) val;
            }
        for (int j = 0; j < h / 2; j++)
            for (int i = 0; i < w / 2; i++) {
                boolean square = 2 * i >= bx && 2 * i < bx + 128 && 2 * j >= by && 2 * j < by + 128;
                u[j * (w / 2) + i] = (byte) (square ? 128 : 128 + ((i + f * 2) % 64) - 32);
                v[j * (w / 2) + i] = (byte) (square ? 128 : 128 + ((j * 2) % 64) - 32);
            }
    }

    static void copyPlane(Image.Plane p, byte[] src, int w, int h) {
        ByteBuffer b = p.getBuffer();
        int rs = p.getRowStride(), ps = p.getPixelStride();
        for (int j = 0; j < h; j++) {
            if (ps == 1) {
                b.position(j * rs);
                b.put(src, j * w, w);
            } else {
                for (int i = 0; i < w; i++) b.put(j * rs + i * ps, src[j * w + i]);
            }
        }
    }

    // encode <codec> <w> <h> <frames> <bit/s> <out.h264> [cbr|vbr] [main|cb] [i420 file]
    // Frames go in as YUV 4:2:0 through MediaCodec's input images, 30 per second of timestamps.
    static void encode(String[] a) throws Exception {
        String name = a[1];
        int w = Integer.parseInt(a[2]), h = Integer.parseInt(a[3]), frames = Integer.parseInt(a[4]);
        int bitrate = Integer.parseInt(a[5]);
        boolean cbr = a.length > 7 && a[7].equals("cbr");
        boolean main = a.length > 8 && a[8].equals("main");
        FileInputStream raw = a.length > 9 ? new FileInputStream(a[9]) : null;
        MediaFormat fmt = MediaFormat.createVideoFormat("video/avc", w, h);
        fmt.setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatYUV420Flexible);
        fmt.setInteger(MediaFormat.KEY_BIT_RATE, bitrate);
        fmt.setInteger(MediaFormat.KEY_FRAME_RATE, 30);
        fmt.setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, 1);
        fmt.setInteger(MediaFormat.KEY_BITRATE_MODE, cbr ? MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_CBR
                : MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_VBR);
        if (main) {
            fmt.setInteger(MediaFormat.KEY_PROFILE, MediaCodecInfo.CodecProfileLevel.AVCProfileMain);
            fmt.setInteger(MediaFormat.KEY_LEVEL, MediaCodecInfo.CodecProfileLevel.AVCLevel4);
        }
        MediaCodec c = MediaCodec.createByCodecName(name);
        c.configure(fmt, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE);
        c.start();
        FileOutputStream out = new FileOutputStream(a[6]);
        // The test picture repeats every 30 frames; made once, so filling the input stays cheap.
        final int ring = raw != null ? 1 : 30;
        byte[][] ys = new byte[ring][w * h], us = new byte[ring][w * h / 4], vs = new byte[ring][w * h / 4];
        if (raw == null) for (int f = 0; f < ring; f++) pattern(ys[f], us[f], vs[f], w, h, f);
        MediaCodec.BufferInfo bi = new MediaCodec.BufferInfo();
        int in = 0, outFrames = 0, keys = 0;
        long bytes = 0, t0 = System.nanoTime(), fillNs = 0;
        boolean inDone = false;
        while (true) {
            if (!inDone) {
                int ib = c.dequeueInputBuffer(10000);
                if (ib >= 0) {
                    if (in == frames) {
                        c.queueInputBuffer(ib, 0, 0, in * 1000000L / 30, MediaCodec.BUFFER_FLAG_END_OF_STREAM);
                        inDone = true;
                    } else {
                        long f0 = System.nanoTime();
                        byte[] y = ys[in % ring], u = us[in % ring], v = vs[in % ring];
                        if (raw != null) {
                            if (raw.read(y) < y.length || raw.read(u) < u.length || raw.read(v) < v.length) {
                                raw.getChannel().position(0);
                                raw.read(y); raw.read(u); raw.read(v);
                            }
                        }
                        Image img = c.getInputImage(ib);
                        Image.Plane[] p = img.getPlanes();
                        copyPlane(p[0], y, w, h);
                        copyPlane(p[1], u, w / 2, h / 2);
                        copyPlane(p[2], v, w / 2, h / 2);
                        fillNs += System.nanoTime() - f0;
                        c.queueInputBuffer(ib, 0, w * h * 3 / 2, in * 1000000L / 30, 0);
                        in++;
                    }
                }
            }
            int ob = c.dequeueOutputBuffer(bi, 10000);
            if (ob >= 0) {
                if (bi.size > 0) {
                    ByteBuffer b = c.getOutputBuffer(ob);
                    byte[] d = new byte[bi.size];
                    b.position(bi.offset);
                    b.get(d);
                    out.write(d);
                    bytes += bi.size;
                    if ((bi.flags & MediaCodec.BUFFER_FLAG_CODEC_CONFIG) != 0) {
                        System.out.println("codec config " + bi.size + " bytes");
                    } else {
                        if ((bi.flags & MediaCodec.BUFFER_FLAG_KEY_FRAME) != 0) keys++;
                        outFrames++;
                    }
                }
                c.releaseOutputBuffer(ob, false);
                if ((bi.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0) break;
            } else if (ob == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                System.out.println("output format " + c.getOutputFormat());
            }
            if ((System.nanoTime() - t0) > 300_000_000_000L) { System.out.println("timeout"); break; }
        }
        double s = (System.nanoTime() - t0) / 1e9;
        out.close();
        System.out.printf("%s: %dx%d, in %d, out %d frames (%d key) in %.2f s = %.1f fps (filling input %.1f ms/frame);"
                + " %d bytes = %.0f kbit/s at 30 fps, asked %d%n", name, w, h, in, outFrames, keys, s, outFrames / s,
                fillNs / 1e6 / Math.max(in, 1), bytes, bytes * 8.0 * 30 / Math.max(outFrames, 1) / 1000, bitrate / 1000);
        c.stop(); c.release();
    }

    // Copies one 8-bit plane between images of any row and pixel stride (rows of w samples).
    static void copyImagePlane(Image.Plane s, Image.Plane d, int w, int h, byte[] row) {
        ByteBuffer sb = s.getBuffer(), db = d.getBuffer();
        int srs = s.getRowStride(), sps = s.getPixelStride(), drs = d.getRowStride(), dps = d.getPixelStride();
        for (int j = 0; j < h; j++) {
            if (sps == 1 && dps == 1) {
                sb.position(j * srs);
                sb.get(row, 0, w);
                db.position(j * drs);
                db.put(row, 0, w);
            } else {
                for (int i = 0; i < w; i++) db.put(j * drs + i * dps, sb.get(j * srs + i * sps));
            }
        }
    }

    // transcode <in.mp4> <encoder> <bit/s> <out.h264> [cbr|vbr] [main|cb] [frames]
    // Decodes the clip's video track and encodes every frame, as CTS's encoder tests do with their
    // clips (decode loopback): source timestamps, a key frame every second. The output is the
    // Annex B stream; compare it on a PC with the source decoded there.
    static void transcode(String[] a) throws Exception {
        String enc = a[2];
        int bitrate = Integer.parseInt(a[3]);
        boolean cbr = a.length > 5 && a[5].equals("cbr");
        boolean main = a.length > 6 && a[6].equals("main");
        int limit = a.length > 7 ? Integer.parseInt(a[7]) : Integer.MAX_VALUE;
        MediaExtractor ex = new MediaExtractor();
        ex.setDataSource(a[1]);
        int track = -1;
        MediaFormat inFmt = null;
        for (int t = 0; t < ex.getTrackCount(); t++) {
            MediaFormat f = ex.getTrackFormat(t);
            if (f.getString(MediaFormat.KEY_MIME).startsWith("video/")) { track = t; inFmt = f; break; }
        }
        ex.selectTrack(track);
        int w = inFmt.getInteger(MediaFormat.KEY_WIDTH), h = inFmt.getInteger(MediaFormat.KEY_HEIGHT);
        // A decoder that supports this stream's profile and level, as a player would choose it (the
        // hardware decoder stops at level 4.1; the CTS 1080p clips are level 5.0).
        String decName = new MediaCodecList(MediaCodecList.REGULAR_CODECS).findDecoderForFormat(inFmt);
        if (decName == null) throw new IllegalStateException("no decoder for " + inFmt);
        System.out.println("decoder " + decName);
        MediaCodec dec = MediaCodec.createByCodecName(decName);
        inFmt.setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatYUV420Flexible);
        dec.configure(inFmt, null, null, 0);
        dec.start();
        MediaFormat fmt = MediaFormat.createVideoFormat("video/avc", w, h);
        fmt.setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatYUV420Flexible);
        fmt.setInteger(MediaFormat.KEY_BIT_RATE, bitrate);
        fmt.setInteger(MediaFormat.KEY_FRAME_RATE, 30);
        fmt.setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, 1);
        fmt.setInteger(MediaFormat.KEY_BITRATE_MODE, cbr ? MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_CBR
                : MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_VBR);
        if (main) {
            fmt.setInteger(MediaFormat.KEY_PROFILE, MediaCodecInfo.CodecProfileLevel.AVCProfileMain);
            fmt.setInteger(MediaFormat.KEY_LEVEL, MediaCodecInfo.CodecProfileLevel.AVCLevel4);
        }
        MediaCodec c = MediaCodec.createByCodecName(enc);
        c.configure(fmt, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE);
        c.start();
        FileOutputStream out = new FileOutputStream(a[4]);
        MediaCodec.BufferInfo bi = new MediaCodec.BufferInfo(), di = new MediaCodec.BufferInfo();
        java.util.ArrayDeque<Integer> decoded = new java.util.ArrayDeque<>();
        java.util.ArrayDeque<Long> decodedPts = new java.util.ArrayDeque<>();
        byte[] row = new byte[w];
        boolean exDone = false, decDone = false, encInDone = false;
        int fed = 0, outFrames = 0, keys = 0;
        long bytes = 0, t0 = System.nanoTime();
        while (true) {
            if (!exDone) {
                int ib = dec.dequeueInputBuffer(0);
                if (ib >= 0) {
                    int n = ex.readSampleData(dec.getInputBuffer(ib), 0);
                    if (n < 0) { dec.queueInputBuffer(ib, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM); exDone = true; }
                    else { dec.queueInputBuffer(ib, 0, n, ex.getSampleTime(), 0); ex.advance(); }
                }
            }
            if (!decDone && decoded.isEmpty()) {
                int ob = dec.dequeueOutputBuffer(di, 5000);
                if (ob >= 0) {
                    if ((di.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0) decDone = true;
                    if (di.size > 0) { decoded.add(ob); decodedPts.add(di.presentationTimeUs); }
                    else dec.releaseOutputBuffer(ob, false);
                }
            }
            if (!encInDone && (!decoded.isEmpty() || decDone)) {
                int ib = c.dequeueInputBuffer(5000);
                if (ib >= 0) {
                    if (decoded.isEmpty() || fed >= limit) {
                        c.queueInputBuffer(ib, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM);
                        encInDone = true;
                    } else {
                        int ob = decoded.poll();
                        long pts = decodedPts.poll();
                        Image src = dec.getOutputImage(ob), dst = c.getInputImage(ib);
                        Image.Plane[] sp = src.getPlanes(), dp = dst.getPlanes();
                        copyImagePlane(sp[0], dp[0], w, h, row);
                        copyImagePlane(sp[1], dp[1], w / 2, h / 2, row);
                        copyImagePlane(sp[2], dp[2], w / 2, h / 2, row);
                        dec.releaseOutputBuffer(ob, false);
                        c.queueInputBuffer(ib, 0, w * h * 3 / 2, pts, 0);
                        fed++;
                    }
                }
            }
            int ob = c.dequeueOutputBuffer(bi, encInDone ? 10000 : 0);
            if (ob >= 0) {
                if (bi.size > 0) {
                    ByteBuffer b = c.getOutputBuffer(ob);
                    byte[] d = new byte[bi.size];
                    b.position(bi.offset);
                    b.get(d);
                    out.write(d);
                    bytes += bi.size;
                    if ((bi.flags & MediaCodec.BUFFER_FLAG_CODEC_CONFIG) == 0) {
                        if ((bi.flags & MediaCodec.BUFFER_FLAG_KEY_FRAME) != 0) keys++;
                        outFrames++;
                    }
                }
                c.releaseOutputBuffer(ob, false);
                if ((bi.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0) break;
            }
            if ((System.nanoTime() - t0) > 600_000_000_000L) { System.out.println("timeout"); break; }
        }
        double s = (System.nanoTime() - t0) / 1e9;
        out.close();
        System.out.printf("%s: %dx%d from %s, in %d, out %d frames (%d key) in %.1f s; %d bytes = %.0f kbit/s"
                + " at 30 fps, asked %d%n", enc, w, h, a[1], fed, outFrames, keys, s, bytes,
                bytes * 8.0 * 30 / Math.max(outFrames, 1) / 1000, bitrate / 1000);
        c.stop(); c.release(); dec.stop(); dec.release();
    }

    public static void main(String[] args) throws Exception {
        if (args[0].equals("encode")) {
            encode(args);
            return;
        }
        if (args[0].equals("transcode")) {
            transcode(args);
            return;
        }
        if (args[0].equals("list")) {
            for (MediaCodecInfo i : new MediaCodecList(MediaCodecList.ALL_CODECS).getCodecInfos()) {
                if (!i.getName().contains("avc") && !i.getName().contains("h264") && !i.getName().contains("vp8")
                        && !i.getName().contains("vp9") && !i.getName().contains("hevc")) continue;
                System.out.println((i.isEncoder() ? "enc " : "dec ") + i.getName() + " hw=" + i.isHardwareAccelerated()
                        + " types=" + String.join(",", i.getSupportedTypes()));
            }
            return;
        }
        MediaExtractor ex = new MediaExtractor();
        ex.setDataSource(args[1]);
        int track = -1;
        MediaFormat fmt = null;
        for (int t = 0; t < ex.getTrackCount(); t++) {
            MediaFormat f = ex.getTrackFormat(t);
            if (f.getString(MediaFormat.KEY_MIME).startsWith("video/")) { track = t; fmt = f; break; }
        }
        ex.selectTrack(track);
        MediaCodec c = MediaCodec.createByCodecName(args[2]);
        c.configure(fmt, null, null, 0);
        c.start();
        MediaCodec.BufferInfo bi = new MediaCodec.BufferInfo();
        boolean inDone = false;
        int in = 0, out = 0;
        long checksum = 0, t0 = System.nanoTime();
        while (true) {
            if (!inDone) {
                int ib = c.dequeueInputBuffer(10000);
                if (ib >= 0) {
                    int n = ex.readSampleData(c.getInputBuffer(ib), 0);
                    if (n < 0) { c.queueInputBuffer(ib, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM); inDone = true; }
                    else { c.queueInputBuffer(ib, 0, n, ex.getSampleTime(), 0); ex.advance(); in++; }
                }
            }
            int ob = c.dequeueOutputBuffer(bi, 10000);
            if (ob >= 0) {
                if (bi.size > 0) {
                    ByteBuffer b = c.getOutputBuffer(ob);
                    if (b != null && out % 30 == 0) { b.position(bi.offset + bi.size / 2); checksum += b.get() & 0xff; }
                    out++;
                }
                c.releaseOutputBuffer(ob, false);
                if ((bi.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0) break;
            } else if (ob == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                System.out.println("output format " + c.getOutputFormat());
            }
            if ((System.nanoTime() - t0) > 120_000_000_000L) { System.out.println("timeout"); break; }
        }
        double s = (System.nanoTime() - t0) / 1e9;
        System.out.printf("%s: in %d, out %d frames in %.2f s = %.1f fps, sample sum %d%n", args[2], in, out, s, out / s, checksum);
        c.stop(); c.release();
    }
}
