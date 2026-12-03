// SPDX-License-Identifier: Apache-2.0
//
// Host checks without the hardware:
//   hello_codec2_host_test sps <w> <h> <cabac 0|1> <out.h264>   writes SPS+PPS (Annex B)
//   hello_codec2_host_test rc                                    rate control on a model encoder
// The rate control test feeds frames whose size follows the same QP model with noise, a scene
// change and IDR frames, and prints the bitrate per second against the target.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <random>

#include "H264Headers.h"
#include "RateControl.h"

using hello::RateControl;

static int Sps(int argc, char** argv) {
    if (argc < 6) return 2;
    hello::H264HeaderParams p;
    p.width = atoi(argv[2]);
    p.height = atoi(argv[3]);
    p.cabac = atoi(argv[4]) != 0;
    p.levelIdc = hello::H264LevelIdc(p.width, p.height, 30, 4000000);
    if (argc > 6) {  // signal type: full range, BT.709
        p.signalType = true;
        p.fullRange = atoi(argv[6]) != 0;
        p.primaries = 1;
        p.transfer = 1;
        p.matrix = 1;
    }
    std::vector<uint8_t> b = hello::MakeSpsPps(p);
    FILE* f = fopen(argv[5], "wb");
    if (!f) return 1;
    fwrite(b.data(), 1, b.size(), f);
    fclose(f);
    printf("level_idc %d, %zu bytes:", p.levelIdc, b.size());
    for (uint8_t c : b) printf(" %02x", c);
    printf("\n");
    return 0;
}

// Returns the worst deviation of the bitrate over the last 8 seconds from the target, in percent.
static double RunRc(RateControl::Mode mode, uint32_t bitrate, double seconds, bool verbose) {
    std::mt19937 rng(1);
    std::normal_distribution<double> noise(0, 0.15);
    RateControl rc;
    RateControl::Config c;
    c.mode = mode;
    c.bitrate = bitrate;
    c.fps = 30;
    c.width = 1280;
    c.height = 720;
    c.minQpI = c.minQpP = 10;
    c.maxQpI = c.maxQpP = 51;
    c.maxFrameBytes = 1 << 20;
    rc.configure(c);
    const double fps = 27;  // camera slower than configured: budget follows the timestamps
    const int frames = int(seconds * fps);
    double secBits = 0, worst = 0, total = 0, lateBits = 0;
    int qpMin = 99, qpMax = 0;
    for (int f = 0; f < frames; f++) {
        const bool idr = f % 27 == 0;
        // true complexity: P frames of an ordinary room at QP 28 are ~60 kbit, 3x after a scene
        // change at 4 s, IDR frames 7x a P frame
        double x = 60000 * exp2(28 / 6.0) * (f >= 4 * fps ? 3 : 1) * (idr ? 7 : 1);
        int qp = rc.frameQp(idr, 1 / fps);
        double bits = x * exp2(-qp / 6.0) * exp(noise(rng));
        rc.frameDone(idr, qp, size_t(bits / 8));
        secBits += bits;
        total += bits;
        if (f >= 6 * fps) lateBits += bits;
        if (f > fps) {
            qpMin = std::min(qpMin, qp);
            qpMax = std::max(qpMax, qp);
        }
        if (verbose && (f < 3 || f % 27 == 1)) {
            printf("  frame %4d %c qp %2d %7.0f bits buffer %8.0f\n", f, idr ? 'I' : 'P', qp, bits,
                   rc.bufferBits());
        }
        if ((f + 1) % int(fps) == 0) {
            double dev = (secBits - bitrate) * 100.0 / bitrate;
            if (verbose) printf("  second %d: %.0f kbit/s (%+.1f %%)\n", (f + 1) / int(fps),
                                secBits / 1000, dev);
            if (f > 6 * fps) worst = std::max(worst, fabs(dev));
            secBits = 0;
        }
    }
    const double late = (lateBits / (seconds - 6) - bitrate) * 100.0 / bitrate;
    printf("mode %d, %u bit/s: average %.0f kbit/s, QP %d-%d after the first second; after 6 s: "
           "average %+.1f %%, worst second %+.1f %%\n", int(mode), bitrate, total / seconds / 1000,
           qpMin, qpMax, late, worst);
    // variable bitrate may pay a debt back unevenly; constant bitrate must hold every second
    return mode == RateControl::Mode::kConstant ? worst : fabs(late) * 3;
}

int main(int argc, char** argv) {
    if (argc >= 2 && !strcmp(argv[1], "sps")) return Sps(argc, argv);
    if (argc >= 2 && !strcmp(argv[1], "rc")) {
        bool verbose = argc > 2;
        double w1 = RunRc(RateControl::Mode::kVariable, 4000000, 14, verbose);
        double w2 = RunRc(RateControl::Mode::kConstant, 2000000, 14, verbose);
        double w3 = RunRc(RateControl::Mode::kConstant, 500000, 14, verbose);
        bool ok = w1 < 15 && w2 < 15 && w3 < 15;
        printf("%s\n", ok ? "PASS" : "FAIL");
        return ok ? 0 : 1;
    }
    fprintf(stderr, "usage: %s sps <w> <h> <cabac> <out> [full-range] | rc [-v]\n", argv[0]);
    return 2;
}
