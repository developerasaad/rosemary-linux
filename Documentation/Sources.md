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
| [Vetrio](https://github.com/developerasaad/Vetrio) release `v3.0.10`, checked by SHA-256 | 3.0.10 | Vetrio Community License 1.0 (non-commercial); notices in the `veyrune-vetrio` package | `Resources/Icons/Vetrio.lock` |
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
| `libwlroots-0.18-dev` ([wlroots](https://gitlab.freedesktop.org/wlroots/wlroots)) | 0.18.2 | MIT |
| `libvterm-dev` ([libvterm](https://www.leonerd.org.uk/code/libvterm/)) | 0.3.3 | MIT |
| `libcrypt-dev` (libxcrypt) | 4.4 | LGPL-2.1-or-later |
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

The tests also install `grim`, `foot`, `fonts-inter` and `fonts-dejavu-core`,
`python3-dbusmock` 0.34.3 (LGPL-3.0-or-later), `pulseaudio` 17.0 and, for its
authentication helper, `polkitd` 126.

The images are assembled from the current Debian 13 archive, which is not pinned.
Each image artifact lists its packages and versions in `rootfs-core.manifest`.

## Device facts

| Fact | Source |
|---|---|
| Camera opening of rosemary: `M 0,0 H -37 V 93 H 37 V 0 H 0 Z`, from the top centre, in pixels | `config_mainBuiltInDisplayCutout` in [crdroidandroid/android_device_xiaomi_rosemary](https://github.com/crdroidandroid/android_device_xiaomi_rosemary) at `6f09880a274d` and [RedmiNote10S/android_device_redmi_rosemary](https://github.com/RedmiNote10S/android_device_redmi_rosemary) at `7cf3d8e2e71f`, both Apache-2.0. Not measured on the phone |
| Corner radius of rosemary's panel: 100 pixels | `rounded_corner_radius` in [crdroidandroid/android_device_xiaomi_rosemary](https://github.com/crdroidandroid/android_device_xiaomi_rosemary) at `6f09880a274d`, Apache-2.0. Not measured on the phone |

| The flashlight of rosemary is one LED on MT6360 flash channels with a torch current of 37.5 mA | `arch/arm64/boot/dts/mediatek/mt6360.dtsi` (`fled1_tor_cur`, `fled2_tor_cur`) in [LineageOS/android_kernel_xiaomi_mt6785](https://github.com/LineageOS/android_kernel_xiaomi_mt6785) at `262ad0676cc5`, GPL-2.0, and the same limit in the pinned kernel tree's `mt6785-xiaomi-rosemary-audio.dtsi`. The channel is measured (`Documentation/Hardware.md`) |

## Reused code

| Source | Used as | Licence |
|---|---|---|
| [cutefish-toolkit](https://github.com/cutefishos/cutefish-toolkit) at `6c8e76b97a6916f22db1ad47e849cb8795d8ec56`: `cmake/Skia.cmake`, `scripts/fetch-skia.sh`, `src/gpu/egl_context.cpp` | adapted in `Build/Dependencies/Skia/` and `System/Graphics/Compositor/LayerRenderer.cpp`, whose headers keep the author's notice | BSD-3-Clause, Copyright 2026 Reion Wong |
| Files of the pinned kernel tree | changed by the patches in `Kernel/Mt6785/Patches/` | stated in each file and patch header |
| `tools/audio-ucm/` of the pinned kernel tree | the ALSA use-case profile in `veyrune-device-rosemary`, changed by patch `0003` | GPL-2.0-only WITH Linux-syscall-note, from the tree's `COPYING`; the files carry no notice |

The Wayland protocols that Debian's wlroots package does not install are copied
unchanged from [wlroots](https://gitlab.freedesktop.org/wlroots/wlroots) 0.18.2
(`protocol/`) into `System/Foundation/Protocols/`, each with its own notice in
the file: `wlr-layer-shell-unstable-v1.xml`, `input-method-unstable-v2.xml` and
`virtual-keyboard-unstable-v1.xml` (HPND/MIT-style permission notices).

`veyrune` and `veyrune-interface` link Skia statically; the package's
`copyright` file carries the notice. wlroots and libvterm are Debian's shared
libraries.

## Interaction references

The behaviour follows LineageOS `lineage-22.2`, studied as a reference only; no
code or assets are copied: Trebuchet (`893f247c`), frameworks_base (`e04a65fb`,
WM Shell and SystemUI), Settings (`a21c44dd`) and frameworks_libs_systemui
(`e2b0c39c`, interpolators), all Apache-2.0.

The behaviour of Files and of the files on the home screen (selection, actions,
destination choosing, conflicts and progress) was informed by LineageOS
DocumentsUI `lineage-24.2` at `f46e0593`, Apache-2.0, as a reference only.

The grouped lists, leading icons and screen hierarchy of Settings follow the
layout of Apple's iOS 16 Settings, observed only; no code, assets or typefaces of
Apple are used.

## Interaction reference

Repositories of the Android Open Source Project at tag `android-17.0.0_r2` were
checked out for reference and only partly looked at. The lock screen follows
`SystemUI`: swipe up to a separate password screen, swipe down or Back to return.
Other screens have not been compared. None of their code or resources is
included.

| Repository | Commit | Consulted |
|---|---|---|
| `platform/frameworks/base` | `008444ab4b0b846a884dcbe6de97d8d5cd4e7451` | `SystemUI`: the lock screen's and bouncer's swipe actions, their transition view models and password messages |
| `platform/frameworks/native` | `593e3052380a5890d9c5fcefcda1e7275f6a2c01` | checked out, not studied |
| `platform/packages/apps/Settings` | `b4105a769c098f3a9e80f4f97487cde1118c9ffd` | preference keys of the Wi-Fi details and network screens only |
| `platform/packages/apps/Launcher3` | `91b64952f67240db038e90bfeed2c7e297697d9c` | checked out, not studied |
| `platform/packages/apps/Provision` | `b371531cac22752f5135471688e5924ce225414b` | checked out, not studied |

## Vetrio icons

`veyrune-vetrio` holds unchanged files of the pinned release: the application,
device, folder, document (content type), settings and system object icons, the generic executable icon,
the system's status and action symbols, and Vetrio's licence and notices. It is
not under the licence of Veyrune, and its licence does not permit commercial use.
