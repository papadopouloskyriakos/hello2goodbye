// SPDX-License-Identifier: Apache-2.0
/*
 * hello-bootwatch: restart the HELLO if Android does not finish booting.
 *
 * Started early by init. If sys.boot_completed is not 1 within the limit (default 15 minutes,
 * enough for a first boot from a microSD card), it asks init for a normal restart. The HELLO then
 * starts its stock system and can be reached again without anyone at the device.
 *
 * It deliberately does not use the hardware watchdog: after a watchdog reset the board stayed dead
 * (2026-12-02). Per the RK3288 TRM the watchdog triggers the second global reset by default,
 * while a normal restart uses the first; which one leaves this board dead is not yet proven.
 *
 * For interactive debugging, create /data/vendor/hello/keep-running to stop the restart.
 *
 * Trial boots (kernel command line androidboot.hello.trial=1, for a configuration that might not
 * come up far enough to be repaired over adb): the boot counts as good only when the computer
 * that started it sets vendor.hello.trial_ok=1 over adb within the trial limit (default 7
 * minutes). Otherwise the HELLO restarts into the boot ROM's USB download mode
 * ("reboot,maskrom", see the device tree), where the computer writes the previous configuration
 * back. keep-running does not apply to trial boots.
 *
 * Usage: hello-bootwatch [limit-seconds [trial-limit-seconds]]
 */

#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <android/log.h>
#include <sys/system_properties.h>

#define LOG_TAG "hello-bootwatch"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

static int prop_is(const char *name, const char *value)
{
	char v[PROP_VALUE_MAX] = "";

	__system_property_get(name, v);
	return !strcmp(v, value);
}

int main(int argc, char **argv)
{
	long limit = argc > 1 ? strtol(argv[1], NULL, 10) : 900;
	long trial_limit = argc > 2 ? strtol(argv[2], NULL, 10) : 420;
	int trial = prop_is("ro.boot.hello.trial", "1");
	struct timespec start, now;

	if (trial)
		limit = trial_limit;
	LOGI("watching the boot: limit %ld s%s", limit, trial ? ", trial boot" : "");
	clock_gettime(CLOCK_MONOTONIC, &start);
	for (;;) {
		if (trial ? prop_is("vendor.hello.trial_ok", "1") : prop_is("sys.boot_completed", "1")) {
			LOGI(trial ? "trial boot confirmed" : "boot completed");
			return 0;
		}
		clock_gettime(CLOCK_MONOTONIC, &now);
		if (now.tv_sec - start.tv_sec > limit &&
		    (trial || access("/data/vendor/hello/keep-running", F_OK) != 0)) {
			if (trial) {
				LOGI("trial boot not confirmed after %ld s: restarting into mask ROM", limit);
				__system_property_set("sys.powerctl", "reboot,maskrom");
			} else {
				LOGI("boot not completed after %ld s: restarting", limit);
				__system_property_set("sys.powerctl", "reboot,hello-bootwatch");
			}
			for (;;)
				pause();
		}
		sleep(5);
	}
}
