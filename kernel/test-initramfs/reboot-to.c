// SPDX-License-Identifier: Apache-2.0
// reboot-to <mode>: restart with a reboot command string. On the RK3288 the kernel's
// syscon-reboot-mode driver turns "loader" into a flag that makes the bootloader wait in USB mode.
#include <linux/reboot.h>
#include <sys/syscall.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	sync();
	return syscall(SYS_reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2,
		       LINUX_REBOOT_CMD_RESTART2, argc > 1 ? argv[1] : "loader");
}
