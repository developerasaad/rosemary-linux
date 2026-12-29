# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# Shared by every package in packages/glacier. build/glacier.sh copies it to debian/.

# Separate development files from the runtime package and drop test programs.
execute_before_dh_install:
	sh debian/split.sh

# Nothing starts or is enabled by installing: the device package decides which
# session and services run.
override_dh_installsystemd:
	dh_installsystemd --no-enable --no-start

override_dh_installsystemduser:
	dh_installsystemduser --no-enable

# Ship upstream's own licence texts next to debian/copyright.
execute_after_dh_installdocs:
	for f in LICENSE* COPYING* */LICENSE* */COPYING*; do \
		[ ! -f "$$f" ] || for p in $$(dh_listpackages); do \
			install -m644 -D "$$f" "debian/$$p/usr/share/doc/$$p/upstream/$$f"; done; \
	done
