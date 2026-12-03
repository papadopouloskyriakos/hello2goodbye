// SPDX-License-Identifier: Apache-2.0
import android.media.MediaCodec;
import android.media.MediaCodecInfo;
import android.media.MediaCodecList;
import android.media.MediaExtractor;
import android.media.MediaFormat;
import java.nio.ByteBuffer;

/** list | decode <file> <codec name>: MediaCodec check without a UI, run with app_process. */
public class CodecTest {
    public static void main(String[] args) throws Exception {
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
