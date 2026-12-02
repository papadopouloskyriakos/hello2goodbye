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
 * Usage: hello-bootwatch [limit-seconds]
 */

#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <android/log.h>
#include <sys/system_properties.h>

#define LOG_TAG "hello-bootwatch"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

static int boot_completed(void)
{
	char v[PROP_VALUE_MAX] = "";

	__system_property_get("sys.boot_completed", v);
	return !strcmp(v, "1");
}

int main(int argc, char **argv)
{
	long limit = argc > 1 ? strtol(argv[1], NULL, 10) : 900;
	struct timespec start, now;

	LOGI("watching the boot: limit %ld s", limit);
	clock_gettime(CLOCK_MONOTONIC, &start);
	for (;;) {
		if (boot_completed()) {
			LOGI("boot completed");
			return 0;
		}
		clock_gettime(CLOCK_MONOTONIC, &now);
		if (now.tv_sec - start.tv_sec > limit &&
		    access("/data/vendor/hello/keep-running", F_OK) != 0) {
			LOGI("boot not completed after %ld s: restarting", limit);
			__system_property_set("sys.powerctl", "reboot,hello-bootwatch");
			for (;;)
				pause();
		}
		sleep(5);
	}
}
