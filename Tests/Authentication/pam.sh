#!/bin/sh
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause
#
# pam.sh TEST: run a test as the unprivileged user that Build/test.sh creates.
exec runuser -u "${VEYRUNE_TEST_USER:?}" -- "$@"
