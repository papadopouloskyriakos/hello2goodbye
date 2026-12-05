// SPDX-License-Identifier: Apache-2.0
// aec3run <mode: aec|call> <far end 48 kHz mono s16 raw> <capture wav (EchoProbe)> <times.txt> <out raw>
// Feeds WebRTC's audio processing (AEC3, as in Chromium and libwebrtc apps) with the far end and the
// microphone in 10 ms frames, in the order and at the moments a call app had them: each far-end
// block when EchoProbe handed it to AudioTrack (play lines), each capture block when AudioRecord
// returned it (rec lines). Stream delay hint 150 ms, as libwebrtc's Android audio layer reports.
// mode aec: echo canceller + high-pass only; call: + noise suppression (high), as in a call.
// Prints the canceller's own statistics once per second to stderr.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <algorithm>
#include <webrtc/modules/audio_processing/include/audio_processing.h>

static std::vector<int16_t> readAll(const char* path, size_t skip) {
  std::ifstream f(path, std::ios::binary);
  std::vector<char> b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  if (b.size() < skip) return {};
  std::vector<int16_t> s((b.size() - skip) / 2);
  memcpy(s.data(), b.data() + skip, s.size() * 2);
  return s;
}

int main(int argc, char** argv) {
  if (argc != 6) {
    fprintf(stderr, "usage: %s aec|call farend.raw capture.wav times.txt out.raw\n", argv[0]);
    return 2;
  }
  const bool call = !strcmp(argv[1], "call");
  std::vector<int16_t> far = readAll(argv[2], 0), cap = readAll(argv[3], 44);
  struct Ev { long long t; int kind; int idx; };  // kind 0 render, 1 capture
  std::vector<Ev> ev;
  std::ifstream tf(argv[4]);
  std::string line;
  while (std::getline(tf, line)) {
    std::istringstream is(line);
    std::string k; long long i, t;
    if (!(is >> k >> i >> t)) continue;
    if (k == "play" && t != 0) ev.push_back({t, 0, (int)i});
    if (k == "rec") ev.push_back({t, 1, (int)i});
  }
  std::stable_sort(ev.begin(), ev.end(), [](const Ev& a, const Ev& b) { return a.t < b.t; });
  rtc::scoped_refptr<webrtc::AudioProcessing> apm = webrtc::AudioProcessingBuilder().Create();
  webrtc::AudioProcessing::Config c;
  c.echo_canceller.enabled = true;
  c.echo_canceller.mobile_mode = false;
  c.high_pass_filter.enabled = true;
  c.noise_suppression.enabled = call;
  c.noise_suppression.level = webrtc::AudioProcessing::Config::NoiseSuppression::kHigh;
  apm->ApplyConfig(c);
  const int N = 480;
  webrtc::StreamConfig sc(48000, 1);
  std::vector<int16_t> out(cap.size(), 0);
  int16_t buf[N];
  long long t0 = ev.empty() ? 0 : ev[0].t, nextPrint = 1000000000LL;
  for (const Ev& e : ev) {
    size_t off = (size_t)e.idx * N;
    if (e.kind == 0) {
      if (off + N > far.size()) continue;
      memcpy(buf, &far[off], sizeof(buf));
      apm->ProcessReverseStream(buf, sc, sc, buf);
    } else {
      if (off + N > cap.size()) continue;
      memcpy(buf, &cap[off], sizeof(buf));
      apm->set_stream_delay_ms(150);
      apm->ProcessStream(buf, sc, sc, buf);
      memcpy(&out[off], buf, sizeof(buf));
      if (e.t - t0 >= nextPrint) {
        nextPrint += 1000000000LL;
        webrtc::AudioProcessingStats s = apm->GetStatistics(true);
        fprintf(stderr, "t %4.1f s  ERL %6.1f  ERLE %6.1f  delay %4d ms  divergent %.2f  residual-echo-likelihood %.2f\n",
                (e.t - t0) / 1e9, s.echo_return_loss.value_or(-99), s.echo_return_loss_enhancement.value_or(-99),
                s.delay_ms.value_or(-1), s.divergent_filter_fraction.value_or(-1),
                s.residual_echo_likelihood.value_or(-1));
      }
    }
  }
  FILE* o = fopen(argv[5], "wb");
  fwrite(out.data(), 2, out.size(), o);
  fclose(o);
  return 0;
}
