<!--
Copyright (c) 2026 Asaad Khan
SPDX-License-Identifier: BSD-3-Clause
-->

# External sources

What the build takes from others, at which revision and under which licence. The
file in the last column holds the pin; change both together.

## Pinned inputs

| Input | Revision | Licence | Pinned in |
|---|---|---|---|
| Linux kernel, [mkukuruza/mt6785-linux](https://github.com/mkukuruza/mt6785-linux) | `ebedcb90c6799a9fd3d952d3be14a0125044514d` (tag `v0.4.0`, Linux 7.4) | GPL-2.0-only WITH Linux-syscall-note | `Kernel/Mt6785/Source.lock` |
| Kernel toolchain, [kernel.org LLVM and Rust](https://mirrors.edge.kernel.org/pub/tools/llvm/rust/files) | `llvm-23.1.7-rust-1.100.1-aarch64`, checked by SHA-256 | LLVM: Apache-2.0 WITH LLVM-exception; Rust: MIT OR Apache-2.0 | `Toolchain/Kernel.lock` |
| [bindgen-cli](https://github.com/rust-lang/rust-bindgen) | 0.72.1 | BSD-3-Clause | `Toolchain/Kernel.lock` |
| Debian 13 arm64 build roots, [snapshot.debian.org](https://snapshot.debian.org) | `20261229T000000Z` | per package, in `/usr/share/doc/PACKAGE/copyright` | `Toolchain/Sysroots/Trixie.lock` |
| [Skia](https://skia.googlesource.com/skia), `chrome/m159` | `9512aca3e71f1f5b9d8148e3936b43e7213d3c91` | BSD-3-Clause | `Build/Dependencies/Skia/Source.lock` |
| [wlr-protocols](https://gitlab.freedesktop.org/wlroots/wlr-protocols), for the layer-shell XML | `1106a4a1c57562ddd438c547da4c0d6dc150d624` | HPND-sell-variant, stated in each file | `Build/Dependencies/WlrProtocols/Source.lock` |
| [Phoc](https://gitlab.gnome.org/World/Phosh/phoc), Debian source of the same snapshot, checked by SHA-256 | `0.46.0-1` | GPL-3.0-or-later, some files GPL-3.0-or-later or MIT | `Build/Dependencies/Phoc/Source.lock` |
| [Vetrio](https://github.com/developerasaad/Vetrio) release `v3.0.9`, checked by SHA-256 | 3.0.9 | Vetrio Community License 1.0 (non-commercial); notices in the `veyrune-vetrio` package | `Resources/Vetrio.lock` |
| [actions/checkout](https://github.com/actions/checkout) | `3d3c42e5aac5ba805825da76410c181273ba90b1` (v7.0.1) | MIT | `.github/workflows/veyrune.yml` |
| [actions/cache](https://github.com/actions/cache) | `55cc8345863c7cc4c66a329aec7e433d2d1c52a9` (v6.1.0) | MIT | `.github/workflows/veyrune.yml` |
| [actions/upload-artifact](https://github.com/actions/upload-artifact) | `cf430e030ddbb5b0abf93d22962f4752f3646cd9` (v7.0.2) | MIT | `.github/workflows/veyrune.yml` |
| [actions/download-artifact](https://github.com/actions/download-artifact) | `9000827ccba6bdab643e8b6fd33ac0654aef8333` (v8.0.2) | MIT | `.github/workflows/veyrune.yml` |

The C++ code is built and tested with these packages of the Debian snapshot:

| Package | Version | Licence |
|---|---|---|
| `clang-19`, `lld-19` | 19.1.7 | Apache-2.0 WITH LLVM-exception |
| `cmake` | 3.31.6 | BSD-3-Clause |
| `ninja-build` | 1.12.1 | Apache-2.0 |
| `libglib2.0-dev` | 2.84.4 | LGPL-2.1-or-later |
| `libgtest-dev` ([GoogleTest](https://github.com/google/googletest)) | 1.16.0 | BSD-3-Clause |
| `librapidcheck-dev` ([RapidCheck](https://github.com/emil-e/rapidcheck)) | 0~1048-a5724ea | BSD-2-Clause |
| `generate-ninja` (GN, for Skia) | 0.0~git20250430.487f835 | BSD-3-Clause |
| `libwayland-dev` | 1.23.1 | MIT |
| `wayland-protocols` | 1.44 | MIT |
| `libxkbcommon-dev` | 1.7.0 | MIT |
| `libegl-dev`, `libgles-dev` (libglvnd) | 1.7.0 | MIT |
| `libfontconfig-dev` | 2.15.0 | HPND-sell-variant |
| `libnm-dev` | 1.52.1 | LGPL-2.1-or-later |
| `libpolkit-agent-1-dev`, `libpolkit-gobject-1-dev` | 126 | LGPL-2.0-or-later |
| `libpulse-dev` | 17.0 | LGPL-2.1-or-later |
| `librsvg2-dev` | 2.60.0 | LGPL-2.1-or-later |
| `libcairo2-dev` | 1.18.4 | LGPL-2.1-only OR MPL-1.1 |
| `libfreetype-dev` | 2.13.3 | FTL OR GPL-2.0-or-later |
| `libharfbuzz-dev` | 10.2.0 | MIT |
| `libicu-dev` | 76.1 | Unicode-3.0 |
| `libjpeg62-turbo-dev` | 2.1.5 | IJG AND BSD-3-Clause AND Zlib |
| `libpng-dev` | 1.6.48 | libpng-2.0 |
| `zlib1g-dev` | 1.3.1 | Zlib |

The graphics and interface tests also install `sway` 1.10.1, `grim`, `wtype` 0.4,
`fonts-inter` and Mesa 25.0.7 from the same snapshot, and take
`input-method-unstable-v2.xml` (MIT, stated in the file) from its `wlroots`
source for their test client. The service tests install `python3-dbusmock` 0.34.3
(LGPL-3.0-or-later), `pulseaudio` 17.0 and, for its authentication helper,
`polkitd` 126. None of the three is part of an image.

The images are assembled from the current Debian 13 archive, which is not pinned.
Each image artifact lists its packages and versions in `rootfs-core.manifest`.

## Reused code

| Source | Used as | Licence |
|---|---|---|
| [cutefish-toolkit](https://github.com/cutefishos/cutefish-toolkit) at `6c8e76b97a6916f22db1ad47e849cb8795d8ec56`: `cmake/Skia.cmake`, `scripts/fetch-skia.sh`, `src/gpu/egl_context.cpp` | adapted in `Build/Dependencies/Skia/` and `System/Graphics/EglRenderer.cpp`, whose headers keep the author's notice | BSD-3-Clause, Copyright 2026 Reion Wong |
| Files of the pinned kernel tree | changed by the patches in `Kernel/Mt6785/Patches/` | stated in each file and patch header |
| `tools/audio-ucm/` of the pinned kernel tree | the ALSA use-case profile in `veyrune-device-rosemary`, changed by patch `0003` | GPL-2.0-only WITH Linux-syscall-note, from the tree's `COPYING`; the files carry no notice |
| Phoc `0.46.0` | the `phoc` package, changed by `session-lock.patch` and `full-output.patch` in `Build/Dependencies/Phoc/` | GPL-3.0-or-later |

`veyrune-shell` and `veyrune-session` link Skia statically and hold code generated
from `wlr-protocols`; their `copyright` files carry the notices.

## Vetrio icons

`veyrune-vetrio` holds unchanged files of the pinned release: the application,
device, folder, settings and system object icons, the generic executable icon,
the shell's status and action symbols, and Vetrio's licence and notices. It is
not under the licence of Veyrune, and its licence does not permit commercial use.

## Patched compositor

`phoc` is Debian's source with `session-lock.patch`, which adds
`ext-session-lock-v1` using wlroots' `wlr_session_lock_v1`, and with
`full-output.patch`, which sizes what fills the screen by the output's logical size
rounded up, so that a fractional scale leaves no pixel undrawn. It is version
`0.46.0-1+veyrune2`, ships an APT preference that keeps a newer Debian version
from replacing it, turns `sm.puri.phoc` `auto-maximize` on and `scale-to-fit`
off, and doesn't recommend Phosh. A security update of Debian's `phoc` is therefore not
installed by itself: rebase the patches and raise the version.

While locked, only the lock client's surfaces are drawn and receive input. A
client that may capture the screen can still capture the lock screen itself, and
privileged clients can still list window titles. Neither shows application
content.
