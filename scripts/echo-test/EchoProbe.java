// SPDX-License-Identifier: Apache-2.0
// Echo path probe for the HELLO, run with app_process as root:
//   app_process -cp /data/local/tmp/echoprobe.dex /system/bin EchoProbe <out prefix> [source]
//       [amplitude, default 0.25; negative: record only; or /path/to/far-end.raw] [ns: keep|off|on]
// Plays six identical sweeps (300 Hz to 5 kHz, 0.4 s, quarter of full scale, 2 s apart) through
// the call-audio path (USAGE_VOICE_COMMUNICATION) and records the same time from an AudioRecord
// (default source VOICE_COMMUNICATION = 7; 1 = MIC), both in 10 ms blocks like a call app.
// Writes <prefix>.rec.wav (48 kHz mono 16 bit) and <prefix>.times.txt: for every block the
// System.nanoTime() of the write() call (play) or of read() returning (rec), and AudioTimestamps.
// aec3run.cpp uses the play/rec times to hand both streams to an echo canceller in the order a
// call app would. The wall-clock difference between a write and the read that returns its echo is
// NOT the delay an echo canceller sees: it includes AudioFlinger's burst timing (tens of ms of
// jitter); a canceller pairs the streams by sample count.
import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioRecord;
import android.media.AudioTimestamp;
import android.media.AudioTrack;
import android.media.audiofx.NoiseSuppressor;
import java.io.BufferedOutputStream;
import java.io.DataOutputStream;
import java.io.FileOutputStream;
import java.io.PrintWriter;

public class EchoProbe {
    static final int SR = 48000;
    static final int BLOCK = SR / 100;

    public static void main(String[] args) throws Exception {
        String prefix = args[0];
        int source = args.length > 1 ? Integer.parseInt(args[1]) : 7;
        // third argument: sweep amplitude, negative = record only, or a file to play instead of
        // the sweeps (48 kHz mono 16-bit raw, e.g. a speech-like far end)
        boolean fromFile = args.length > 2 && args[2].startsWith("/");
        double amp = args.length > 2 && !fromFile ? Double.parseDouble(args[2]) : 0.25;
        boolean nsOff = args.length > 3 && args[3].equals("off");
        boolean nsOn = args.length > 3 && args[3].equals("on");
        short[] play = fromFile ? readRaw(args[2]) : signal(Math.abs(amp));
        int recFrames = play.length + SR; // one second longer than the playback
        short[] rec = new short[recFrames];
        long[] playT = new long[play.length / BLOCK + 1];
        long[] recT = new long[recFrames / BLOCK + 1];
        // AudioTimestamp after each block: frame position and the monotonic time it was captured
        // (record) or presented at the HAL output (play)
        long[][] recTs = new long[recFrames / BLOCK + 1][];
        long[][] playTs = new long[play.length / BLOCK + 1][];

        AudioFormat inFmt = new AudioFormat.Builder().setSampleRate(SR)
                .setChannelMask(AudioFormat.CHANNEL_IN_MONO)
                .setEncoding(AudioFormat.ENCODING_PCM_16BIT).build();
        int inMin = AudioRecord.getMinBufferSize(SR, AudioFormat.CHANNEL_IN_MONO,
                AudioFormat.ENCODING_PCM_16BIT);
        AudioRecord ar = new AudioRecord(source, SR, AudioFormat.CHANNEL_IN_MONO,
                AudioFormat.ENCODING_PCM_16BIT, Math.max(inMin, BLOCK * 2 * 8));
        if (ar.getState() != AudioRecord.STATE_INITIALIZED) {
            System.out.println("AudioRecord not initialised");
            return;
        }
        // The platform attaches its noise suppressor to VOICE_COMMUNICATION captures
        // (audio_effects_config.xml preprocess). A client handle takes control from audioserver's.
        NoiseSuppressor ns = NoiseSuppressor.isAvailable()
                ? NoiseSuppressor.create(ar.getAudioSessionId()) : null;
        if (ns != null) {
            boolean was = ns.getEnabled();
            if (nsOff) {
                ns.setEnabled(false);
            } else if (nsOn) {
                ns.setEnabled(true);
            }
            System.out.println("noise suppressor: was " + was + ", now " + ns.getEnabled()
                    + ", control " + ns.hasControl());
        } else {
            System.out.println("noise suppressor: none");
        }
        int outMin = AudioTrack.getMinBufferSize(SR, AudioFormat.CHANNEL_OUT_MONO,
                AudioFormat.ENCODING_PCM_16BIT);
        AudioTrack at = new AudioTrack.Builder()
                .setAudioAttributes(new AudioAttributes.Builder()
                        .setUsage(AudioAttributes.USAGE_VOICE_COMMUNICATION)
                        .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH).build())
                .setAudioFormat(new AudioFormat.Builder().setSampleRate(SR)
                        .setChannelMask(AudioFormat.CHANNEL_OUT_MONO)
                        .setEncoding(AudioFormat.ENCODING_PCM_16BIT).build())
                .setBufferSizeInBytes(Math.max(outMin, BLOCK * 2 * 4))
                .setTransferMode(AudioTrack.MODE_STREAM).build();
        System.out.println("record session " + ar.getAudioSessionId() + " source " + source
                + ", in buffer " + Math.max(inMin, BLOCK * 16) + " B, out buffer "
                + Math.max(outMin, BLOCK * 8) + " B");

        ar.startRecording();
        final boolean noPlay = amp < 0;
        Thread player = new Thread(() -> {
            if (noPlay) {
                return;
            }
            try {
                Thread.sleep(300);
            } catch (InterruptedException e) {
                return;
            }
            at.play();
            for (int b = 0; b * BLOCK < play.length; b++) {
                int n = Math.min(BLOCK, play.length - b * BLOCK);
                playT[b] = System.nanoTime();
                at.write(play, b * BLOCK, n);
                AudioTimestamp ts = new AudioTimestamp();
                if (at.getTimestamp(ts)) {
                    playTs[b] = new long[] {ts.framePosition, ts.nanoTime};
                }
            }
            at.stop();
        });
        player.start();
        long t0 = System.nanoTime();
        int got = 0;
        int b = 0;
        while (got < recFrames) {
            int n = ar.read(rec, got, Math.min(BLOCK, recFrames - got));
            if (n <= 0) {
                System.out.println("read returned " + n);
                break;
            }
            got += n;
            if (b < recT.length) {
                recT[b] = System.nanoTime();
                AudioTimestamp ts = new AudioTimestamp();
                if (ar.getTimestamp(ts, AudioTimestamp.TIMEBASE_MONOTONIC) == AudioRecord.SUCCESS) {
                    recTs[b] = new long[] {ts.framePosition, ts.nanoTime};
                }
                b++;
            }
        }
        player.join();
        ar.stop();
        ar.release();
        at.release();
        if (ns != null) {
            ns.release();
        }

        int peak = 0;
        for (short s : rec) {
            peak = Math.max(peak, Math.abs(s));
        }
        System.out.println("recorded " + got + " frames in " + (System.nanoTime() - t0) / 1000000
                + " ms, peak " + peak);
        writeWav(prefix + ".rec.wav", rec, got);
        try (PrintWriter w = new PrintWriter(prefix + ".times.txt")) {
            w.println("# block " + BLOCK + " frames; play: nanoTime at write(); rec: after read()");
            for (int i = 0; i < playT.length; i++) {
                w.println("play " + i + " " + playT[i]);
            }
            for (int i = 0; i < b; i++) {
                w.println("rec " + i + " " + recT[i]);
            }
            for (int i = 0; i < playTs.length; i++) {
                if (playTs[i] != null) {
                    w.println("pts " + playTs[i][0] + " " + playTs[i][1]);
                }
            }
            for (int i = 0; i < b; i++) {
                if (recTs[i] != null) {
                    w.println("rts " + recTs[i][0] + " " + recTs[i][1]);
                }
            }
        }
    }

    /** 1 s silence, then six times: 0.4 s log sweep 300 Hz to 5 kHz, 1.6 s silence; 1 s tail. */
    static short[] signal(double amp) {
        int sweep = SR * 4 / 10;
        int gap = SR * 16 / 10;
        short[] s = new short[SR + 6 * (sweep + gap) + SR];
        double f0 = 300;
        double f1 = 5000;
        double k = Math.log(f1 / f0);
        double dur = sweep / (double) SR;
        int fade = SR / 100;
        for (int r = 0; r < 6; r++) {
            int start = SR + r * (sweep + gap);
            for (int i = 0; i < sweep; i++) {
                double t = i / (double) SR;
                double phase = 2 * Math.PI * f0 * dur / k * (Math.exp(t / dur * k) - 1);
                double env = Math.min(1.0, Math.min(i, sweep - 1 - i) / (double) fade);
                s[start + i] = (short) Math.round(amp * 32767 * env * Math.sin(phase));
            }
        }
        return s;
    }

    static short[] readRaw(String path) throws Exception {
        byte[] b = java.nio.file.Files.readAllBytes(java.nio.file.Paths.get(path));
        short[] s = new short[b.length / 2];
        java.nio.ByteBuffer.wrap(b).order(java.nio.ByteOrder.LITTLE_ENDIAN).asShortBuffer().get(s);
        return s;
    }

    static void writeWav(String path, short[] d, int n) throws Exception {
        try (DataOutputStream o = new DataOutputStream(new BufferedOutputStream(new FileOutputStream(path), 65536))) {
            int bytes = n * 2;
            o.writeBytes("RIFF");
            o.writeInt(Integer.reverseBytes(36 + bytes));
            o.writeBytes("WAVEfmt ");
            o.writeInt(Integer.reverseBytes(16));
            o.writeShort(Short.reverseBytes((short) 1));
            o.writeShort(Short.reverseBytes((short) 1));
            o.writeInt(Integer.reverseBytes(SR));
            o.writeInt(Integer.reverseBytes(SR * 2));
            o.writeShort(Short.reverseBytes((short) 2));
            o.writeShort(Short.reverseBytes((short) 16));
            o.writeBytes("data");
            o.writeInt(Integer.reverseBytes(bytes));
            for (int i = 0; i < n; i++) {
                o.writeShort(Short.reverseBytes(d[i]));
            }
        }
    }
}
