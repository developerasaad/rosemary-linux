// SPDX-License-Identifier: GPL-2.0
// Copyright (c) 2026 Asaad Khan
/* reboot-mode MODE: restart with a reboot argument, e.g. "bootloader" for fastboot. */
int main(int argc, char **argv)
{
	if (argc != 2)
		return 1;
	syscall(__NR_sync);
	syscall(__NR_reboot, LINUX_REBOOT_MAGIC1, LINUX_REBOOT_MAGIC2,
		LINUX_REBOOT_CMD_RESTART2, argv[1]);
	return 1;
}
