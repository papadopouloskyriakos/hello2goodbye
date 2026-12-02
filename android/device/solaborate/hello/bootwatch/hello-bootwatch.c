// SPDX-License-Identifier: Apache-2.0
/*
 * hello-bootwatch: reset the HELLO if Android does not finish booting.
 *
 * Started early by init. It opens the hardware watchdog and feeds it while Android boots. When
 * sys.boot_completed becomes 1 it stops the watchdog and exits. If that has not happened within the
 * limit (default 15 minutes, enough for a first boot from a microSD card), it stops feeding, so the
 * watchdog resets the board. The HELLO then starts its stock system and can be reached again
 * without anyone at the device.
 *
 * Usage: hello-bootwatch [limit-seconds]
 */

#include <errno.h>
#include <fcntl.h>
#include <linux/watchdog.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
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
	int timeout = 20, fd;
	struct timespec start, now;

	fd = open("/dev/watchdog", O_WRONLY | O_CLOEXEC);
	if (fd < 0) {
		LOGI("no watchdog: %s", strerror(errno));
		return 0;
	}
	ioctl(fd, WDIOC_SETTIMEOUT, &timeout);
	ioctl(fd, WDIOC_GETTIMEOUT, &timeout);
	LOGI("watching the boot: limit %ld s, watchdog timeout %d s", limit, timeout);

	clock_gettime(CLOCK_MONOTONIC, &start);
	for (;;) {
		if (boot_completed()) {
			/* magic close: stop the watchdog */
			if (write(fd, "V", 1) != 1)
				LOGI("magic close failed: %s", strerror(errno));
			close(fd);
			LOGI("boot completed; watchdog stopped");
			return 0;
		}
		clock_gettime(CLOCK_MONOTONIC, &now);
		if (now.tv_sec - start.tv_sec > limit) {
			LOGI("boot not completed after %ld s: letting the watchdog reset the board", limit);
			for (;;)
				pause();
		}
		ioctl(fd, WDIOC_KEEPALIVE, 0);
		sleep(timeout > 4 ? timeout / 4 : 1);
	}
}
