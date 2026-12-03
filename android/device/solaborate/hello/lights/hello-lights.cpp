// SPDX-License-Identifier: Apache-2.0
/*
 * Light HAL (android.hardware.light, version 3) for the HELLO's LED ring.
 *
 * The ring is 24 RGB LEDs on an SN3731 LED matrix driver (the register map of the IS31FL3731) on
 * I2C1 at 0x74, powered through GPIO7_B1 (device tree). This service is the only user of the chip.
 * In order of priority the ring shows:
 *
 *  1. the camera light: steady white while the camera streams. hello-camerad sets
 *     vendor.hello.camera.streaming from the ISP's statistics. Apps cannot override it: it is the
 *     sign that the camera is on;
 *  2. what apps request through LightsManager (android.hardware.lights, permission
 *     CONTROL_DEVICE_LIGHTS): the ring is one light of type APPLICATION that takes a colour or a
 *     colour sequence (MultiLightEffect), played here frame by frame. A colour other than black,
 *     or an effect that is playing, takes the ring;
 *  3. a white pulse until sys.boot_completed, which the chip plays by itself;
 *  4. nothing (the chip in software shutdown).
 *
 * Chip registers from the IS31FL3731 datasheet (Lumissil, Rev. G): frame pages 0-7 hold frames
 * 1-8, page 0x0b holds the function registers. Frame 1 is the camera light, frame 2 the app's
 * colour, frames 3 and 4 (white, dark) the boot pulse.
 */

#define LOG_TAG "hello-lights"

#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <aidl/android/hardware/light/BnLights.h>
#include <android-base/properties.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <log/log.h>

using aidl::android::hardware::light::BnLights;
using aidl::android::hardware::light::FlashMode;
using aidl::android::hardware::light::HwLight;
using aidl::android::hardware::light::HwLightEffect;
using aidl::android::hardware::light::HwLightState;
using aidl::android::hardware::light::InterpolationType;
using aidl::android::hardware::light::LightType;
using ndk::ScopedAStatus;

namespace {

constexpr const char* kI2cDev = "/dev/i2c-1";
constexpr int kI2cAddr = 0x74;
constexpr int kLightId = 1;
// Shortest frame for effects (HwLight.minUpdatePeriodMillis). A colour change rewrites the 144
// PWM registers in one I2C transfer, a few milliseconds at the bus speed.
constexpr int kFramePeriodMs = 20;
// How often the camera and boot properties are checked when nothing is animating.
constexpr int kIdlePollMs = 200;

/*
 * PWM register of each LED's red, green and blue channel, in ring order: the table that the stock
 * kernel's driver (led_sn3731, /dev/leds_3731) used to place the stock app's RGB bytes
 * (docs/logs/2026-12-03-led-ring.md). The other 72 channels carry no LED.
 */
constexpr uint8_t kChannels[24][3] = {
        {0x26, 0x36, 0x46}, {0x27, 0x37, 0x47}, {0x28, 0x38, 0x48}, {0x29, 0x39, 0x49},
        {0x2a, 0x3a, 0x4a}, {0x2b, 0x3b, 0x4b}, {0xa4, 0x94, 0x84}, {0xa5, 0x95, 0x85},
        {0xa6, 0x96, 0x86}, {0xa7, 0x97, 0x87}, {0xa8, 0x98, 0x88}, {0xa9, 0x99, 0x89},
        {0x2e, 0x3e, 0x4e}, {0x2f, 0x3f, 0x4f}, {0x30, 0x40, 0x50}, {0x31, 0x41, 0x51},
        {0x32, 0x42, 0x52}, {0x33, 0x43, 0x53}, {0xac, 0x9c, 0x8c}, {0xad, 0x9d, 0x8d},
        {0xae, 0x9e, 0x8e}, {0xaf, 0x9f, 0x8f}, {0xb0, 0xa0, 0x90}, {0xb1, 0xa1, 0x91},
};
// Neutral white as seen by eye on this unit (with equal levels the ring looks green). The LED
// current is fixed on the board; 255 is the brightest PWM level.
constexpr uint8_t kWhite[3] = {230, 200, 255};

enum class Mode { kUnknown, kDark, kCamera, kApp, kBoot };

int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::steady_clock::now().time_since_epoch())
            .count();
}

// ---------------------------------------------------------------------------------------------
// The chip

class Ring {
  public:
    bool Open() {
        fd_ = open(kI2cDev, O_RDWR | O_CLOEXEC);
        if (fd_ < 0 || ioctl(fd_, I2C_SLAVE, kI2cAddr) < 0) {
            ALOGE("no LED ring at %s 0x%02x: %s", kI2cDev, kI2cAddr, strerror(errno));
            if (fd_ >= 0) close(fd_);
            fd_ = -1;
            return false;
        }
        // sRGB to the LEDs' linear PWM, scaled to this unit's white
        for (int v = 0; v < 256; v++) {
            double s = v / 255.0;
            double lin = s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
            for (int c = 0; c < 3; c++) pwm_[c][v] = static_cast<uint8_t>(lround(lin * kWhite[c]));
        }
        return true;
    }

    // Shows a mode; `color` (0xRRGGBB, sRGB) is the app's colour in Mode::kApp.
    void Show(Mode mode, uint32_t color) {
        if (fd_ < 0) return;
        if (mode == mode_ && (mode != Mode::kApp || color == color_)) return;
        bool ok = ready_ || (ready_ = Init());
        if (!ok) {
            // the frames could not be written; nothing else is attempted
        } else if (mode == Mode::kApp) {
            // the new colour first, then (if needed) the switch to its frame
            ok = Frame(1, color) && (mode_ == Mode::kApp ||
                                     (Reg(0xfd, 0x0b) && Reg(0x0a, 0) && Reg(0x09, 0x00) &&
                                      Reg(0x05, 0x00) && Reg(0x00, 0x00) && Reg(0x01, 0x01) &&
                                      Reg(0x0a, 1)));
            color_ = color;
        } else {
            ok = Reg(0xfd, 0x0b) && Reg(0x0a, 0);
            if (ok && mode == Mode::kCamera)
                // picture mode showing frame 1, no breathing
                ok = Reg(0x09, 0x00) && Reg(0x05, 0x00) && Reg(0x00, 0x00) && Reg(0x01, 0x00) &&
                     Reg(0x0a, 1);
            else if (ok && mode == Mode::kBoot)
                // auto frame play from frame 3 over 2 frames, endless, 11 ms x 45 = 495 ms per
                // frame; breathing at each frame change, fade in and out 26 ms x 2^4 = 416 ms
                ok = Reg(0x02, 0x02) && Reg(0x03, 45) && Reg(0x08, 0x44) && Reg(0x09, 0x10) &&
                     Reg(0x05, 0x00) && Reg(0x00, 0x0a) && Reg(0x0a, 1);
        }
        if (ok) {
            if (mode != mode_) ALOGI("ring: %s", Name(mode));
            mode_ = mode;
            failed_ = false;
        } else {
            if (!failed_) ALOGE("LED ring write failed: %s", strerror(errno));
            failed_ = true;
            mode_ = Mode::kUnknown;  // try again on the next call
            page_ = -1;
            ready_ = false;
        }
    }

  private:
    static const char* Name(Mode m) {
        switch (m) {
            case Mode::kDark: return "dark";
            case Mode::kCamera: return "camera light";
            case Mode::kApp: return "app colour";
            case Mode::kBoot: return "boot pulse";
            default: return "?";
        }
    }

    bool Write(const uint8_t* buf, size_t n) {
        return write(fd_, buf, n) == static_cast<ssize_t>(n);
    }

    bool Reg(uint8_t reg, uint8_t val) {
        if (reg == 0xfd && val == page_) return true;
        uint8_t b[2] = {reg, val};
        if (!Write(b, 2)) return false;
        if (reg == 0xfd) page_ = val;
        return true;
    }

    // Frame registers of one page: all LEDs enabled, no blinking, PWM for one colour. The register
    // address increments with each byte of a transfer.
    bool Frame(uint8_t page, uint32_t color) {
        uint8_t rgb[3] = {pwm_[0][(color >> 16) & 0xff], pwm_[1][(color >> 8) & 0xff],
                          pwm_[2][color & 0xff]};
        uint8_t buf[1 + 144];
        if (!Reg(0xfd, page)) return false;
        buf[0] = 0x24;
        memset(buf + 1, 0, 144);
        for (const auto& led : kChannels)
            for (int c = 0; c < 3; c++) buf[1 + led[c] - 0x24] = rgb[c];
        return Write(buf, sizeof(buf));
    }

    bool FrameSetup(uint8_t page, uint32_t color) {
        uint8_t buf[1 + 18];
        if (!Reg(0xfd, page)) return false;
        buf[0] = 0x00;
        memset(buf + 1, 0xff, 18);
        if (!Write(buf, sizeof(buf))) return false;
        buf[0] = 0x12;
        memset(buf + 1, 0x00, 18);
        return Write(buf, sizeof(buf)) && Frame(page, color);
    }

    bool Init() {
        // software shutdown while the frames are written, no audio modulation
        page_ = -1;
        color_ = 0;
        return Reg(0xfd, 0x0b) && Reg(0x0a, 0) && Reg(0x06, 0) && FrameSetup(0, 0xffffff) &&
               FrameSetup(1, 0) && FrameSetup(2, 0xffffff) && FrameSetup(3, 0);
    }

    int fd_ = -1;
    bool ready_ = false;  // frames written
    int page_ = -1;
    Mode mode_ = Mode::kUnknown;
    uint32_t color_ = 0;
    bool failed_ = false;
    uint8_t pwm_[3][256];
};

// ---------------------------------------------------------------------------------------------
// What apps asked for (guarded by g_mutex)

struct Effect {
    std::vector<int64_t> dt_ms;    // time from the previous control point to this one
    std::vector<uint32_t> colors;  // colour at each control point (0xRRGGBB)
    bool linear = false;
    int iterations = 1;  // 0: endless
    int period_ms = kFramePeriodMs;
    int64_t DurationMs() const {
        int64_t d = 0;
        for (int64_t t : dt_ms) d += t;
        return d;
    }
};

struct Playing {
    Effect effect;
    int64_t start_ms;    // start of the current iteration
    int iteration;       // counted from 0
    uint32_t base;       // colour at the start of the current iteration
    bool last_iteration; // a queued effect waits for the end of this iteration
};

std::mutex g_mutex;
std::condition_variable g_wake;
uint32_t g_steady;                // colour when no effect plays
std::optional<Playing> g_playing;
std::optional<Effect> g_queued;   // a non-preemptive effect waiting for the current one

uint32_t Mix(uint32_t a, uint32_t b, double f) {
    uint32_t out = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        double x = ((a >> shift) & 0xff) * (1 - f) + ((b >> shift) & 0xff) * f;
        out |= static_cast<uint32_t>(lround(x)) << shift;
    }
    return out;
}

void Start(const Effect& e, int64_t now, uint32_t base) {
    g_playing = Playing{e, now, 0, base, false};
}

// The app colour at `now`, moving to the next iteration or effect when one ends.
uint32_t AppColor(int64_t now) {
    while (g_playing) {
        Playing& p = *g_playing;
        const Effect& e = p.effect;
        const int64_t duration = e.DurationMs();
        if (duration > 0 && now - p.start_ms < duration) {
            int64_t t = now - p.start_ms, at = 0;
            uint32_t prev = p.base;
            for (size_t i = 0; i < e.colors.size(); i++) {
                if (e.dt_ms[i] == 0) {
                    // an initial state (first point only), applied in the first iteration only
                    if (p.iteration == 0) prev = e.colors[i];
                    continue;
                }
                if (t < at + e.dt_ms[i])
                    return e.linear ? Mix(prev, e.colors[i],
                                          static_cast<double>(t - at) / e.dt_ms[i])
                                    : prev;
                at += e.dt_ms[i];
                prev = e.colors[i];
            }
            return prev;
        }
        // this iteration is over
        const uint32_t end = e.colors.back();
        const int64_t end_ms = p.start_ms + duration;
        p.iteration++;
        if (duration == 0 || p.last_iteration ||
            (e.iterations != 0 && p.iteration >= e.iterations)) {
            g_steady = end;
            g_playing.reset();
            if (g_queued) {
                Effect next = std::move(*g_queued);
                g_queued.reset();
                Start(next, end_ms, end);
            }
        } else {
            p.start_ms = end_ms;
            p.base = end;
        }
    }
    return g_steady;
}

// ---------------------------------------------------------------------------------------------
// The HAL

class Lights : public BnLights {
  public:
    ScopedAStatus setLightState(int32_t id, const HwLightState& state) override {
        if (id != kLightId) return ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
        const uint32_t color = static_cast<uint32_t>(state.color) & 0xffffff;
        std::lock_guard<std::mutex> lock(g_mutex);
        g_playing.reset();
        g_queued.reset();
        g_steady = color;
        if (state.flashMode != FlashMode::NONE && color != 0) {
            // flashing in software: on, off, on again ...
            Effect blink;
            blink.dt_ms = {0, state.flashOnMs > 0 ? state.flashOnMs : 500,
                           state.flashOffMs > 0 ? state.flashOffMs : 500};
            blink.colors = {color, 0, color};
            blink.iterations = 0;
            Start(blink, NowMs(), color);
        }
        g_wake.notify_all();
        return ScopedAStatus::ok();
    }

    ScopedAStatus getLights(std::vector<HwLight>* lights) override {
        HwLight ring;
        ring.id = kLightId;
        ring.ordinal = 0;
        ring.type = LightType::APPLICATION;
        ring.minUpdatePeriodMillis = kFramePeriodMs;
        lights->push_back(ring);
        return ScopedAStatus::ok();
    }

    ScopedAStatus setLightEffects(const std::vector<HwLightEffect>& effects) override {
        for (const auto& h : effects) {
            if (h.lightId != kLightId)
                return ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
            if (h.frames.empty() || h.frames.size() != h.colors.size() ||
                h.framePeriodMillis < kFramePeriodMs || h.iterations < 0)
                return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
            for (size_t i = 0; i < h.frames.size(); i++)
                if (h.frames[i] < 0 || (i > 0 && h.frames[i] == 0))
                    return ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
        }
        std::lock_guard<std::mutex> lock(g_mutex);
        const int64_t now = NowMs();
        for (const auto& h : effects) {
            Effect e;
            for (size_t i = 0; i < h.frames.size(); i++) {
                e.dt_ms.push_back(static_cast<int64_t>(h.frames[i]) * h.framePeriodMillis);
                e.colors.push_back(static_cast<uint32_t>(h.colors[i]) & 0xffffff);
            }
            e.linear = h.interpolationType == InterpolationType::LINEAR;
            e.iterations = h.iterations;
            e.period_ms = h.framePeriodMillis;
            if (h.preemptive || !g_playing) {
                const uint32_t base = AppColor(now);
                g_queued.reset();
                Start(e, now, base);
            } else {
                // after the current effect, or after this iteration of an endless one
                g_queued = std::move(e);
                if (g_playing->effect.iterations == 0) g_playing->last_iteration = true;
            }
        }
        g_wake.notify_all();
        return ScopedAStatus::ok();
    }
};

void RenderLoop(Ring* ring) {
    bool booted = false;
    for (;;) {
        uint32_t color;
        bool app;
        int wait_ms = kIdlePollMs;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            color = AppColor(NowMs());
            // an effect keeps the ring for the app also while it shows black
            app = color != 0 || g_playing;
            if (g_playing) wait_ms = g_playing->effect.period_ms;
        }
        const bool camera =
                android::base::GetProperty("vendor.hello.camera.streaming", "") == "1";
        if (!booted) booted = android::base::GetProperty("sys.boot_completed", "") == "1";
        ring->Show(camera ? Mode::kCamera : app ? Mode::kApp : !booted ? Mode::kBoot : Mode::kDark,
                   color);
        std::unique_lock<std::mutex> lock(g_mutex);
        g_wake.wait_for(lock, std::chrono::milliseconds(wait_ms));
    }
}

}  // namespace

int main() {
    static Ring ring;
    if (ring.Open()) ALOGI("LED ring ready");
    std::thread(RenderLoop, &ring).detach();

    ABinderProcess_setThreadPoolMaxThreadCount(0);
    auto lights = ndk::SharedRefBase::make<Lights>();
    const std::string instance = std::string(Lights::descriptor) + "/default";
    if (AServiceManager_addService(lights->asBinder().get(), instance.c_str()) != STATUS_OK) {
        ALOGE("cannot register %s", instance.c_str());
        return 1;
    }
    ABinderProcess_joinThreadPool();
    return 1;
}
