# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

PROFILE ?= desktop
.PHONY: download fetch kernel testboot packages rootfs image verify
download:
	build/download.sh $(PROFILE)
fetch:
	build/fetch.sh
kernel: fetch
	build/kernel.sh
testboot:
	build/testboot.sh
packages: fetch
	build/packages.sh
rootfs:
	build/rootfs.sh $(PROFILE)
image:
	build/image.sh $(PROFILE)
verify:
	build/verify.sh $(PROFILE)
