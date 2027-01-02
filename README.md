<!--
Copyright (c) 2026 Asaad Khan
SPDX-License-Identifier: BSD-3-Clause
-->

# Veyrune

A Debian 13 (arm64) distribution for mobile devices, running natively on the
Redmi Note 10S (`rosemary`). No Android userspace.

## Layout

| Path | Contents |
|---|---|
| `Kernel/Mt6785/` | pinned kernel source and patches |
| `Devices/Xiaomi/Rosemary/` | device manifest, firmware list, kernel config fragment, device support files, test boot system |
| `Base/Packages/` | packages of the Debian base system |
| `System/Foundation/` | shared mechanisms: GLib main loop, signal connections, GIO wrappers, text helpers |
| `System/Core/` | the system's lifecycle (locking, power, idle, setup, passwords) and the `veyrune` program |
| `System/Services/` | one object per system capability, by functional domain: `Authentication`, `Network`, `Audio`, `Display`, `Power`, `Applications`, `Configuration`, `Notifications`, `Storage` (file operations, folders, places, Trash and volumes) |
| `System/Graphics/` | the wlroots compositor: outputs, input, the window registry, system gestures, window transitions, recents and the session lock |
| `System/Interface/Toolkit/` | the mechanisms for graphical interfaces: views, layout, animation, input, typography, theme, icons, and the Wayland client side |
| `System/Interface/Components/` | generic controls, and the system components (status bar, navigation bar, QuickSettings, notifications) |
| `System/Interface/Screens/` | the complete experiences: Home, Recents, LockScreen, SetupAssistant |
| `System/Interface/Presentation.*` | the `veyrune-interface` program: its surfaces, overlays and keyboard |
| `Applications/` | first-party applications, Files, Settings and Terminal, and what they share |
| `Resources/` | pin of the Vetrio release |
| `Toolchain/` | pinned kernel host tools, Debian sysroot and C++ compiler |
| `Build/` | build scripts run by GitHub Actions |
| `Packaging/` | Debian packaging: `System` (veyrune), `Devices/Rosemary` (device support), `Resources/Vetrio` (icons) |
| `Installer/` | scripts that run on the host: snapshot, update, migrate, provision, flash |
| `Tests/` | tests and device check scripts |
| `Documentation/Hardware.md` | hardware capabilities, access and recovery |
| `Documentation/Sources.md` | external sources, their revisions and licences |

## The system

`greetd` starts `veyrune --greeter` as `_greetd`, which shows the lock screen, or
the setup assistant when there is no account. After sign-in it starts `veyrune`
as the user. Each runs as two processes:

- `veyrune` is the compositor and the core. It owns the windows, the system
  gestures, the window transitions and the lock, decides when the system locks,
  blanks, unlocks and shuts down, and checks passwords.
- `veyrune-interface` is the graphical interface, a client that `veyrune` starts
  over a connection of its own. Only it may draw over the system, lock the
  screen or type for the user. If it ends, it is started again; applications
  and the lock stay as they are.

The interface, as on Android:

- The status bar shows the time, notifications, connectivity, sound and the
  battery. Swiping down from its right side opens quick settings, from its left
  side the notifications, also on the lock screen, with only what needs no
  unlock.
- Applications draw over the whole display, behind the status bar and the
  navigation indicator. Veyrune's own applications keep their content clear of
  them; other applications are placed between them, with their edge colours
  continued above and below.
- A swipe up from the navigation area goes home, a swipe up and hold opens
  recents, a sideways swipe there switches windows, and a swipe in from an edge
  goes back. Windows are closed by swiping their card away in recents; there
  are no title bars or close buttons.
- The keyboard appears when a text field is tapped, with a row of numbers
  above the letters, one page of symbols and a scrolling row of the keys of a
  computer keyboard, whose modifiers apply to the next key or, tapped twice,
  stay. The chevron below it puts it away. Terminal has no keys of its own:
  Ctrl+Shift+C copies a selection and Ctrl+Shift+V pastes.
- Light or dark is one setting of the device, for the login screen, the lock
  screen, every session and Veyrune's applications. The user at the display
  changes it, from quick settings or Settings; the other choices, such as the
  wallpaper, are each account's own. `veyrune-theme`, run by systemd for each
  change, is the only writer of `/var/lib/veyrune/theme`.
- A swipe up on the lock screen moves it away with the finger, over the
  account, its password field and the keyboard; the Enter key signs in.
- The Wi-Fi and Bluetooth dialogs of quick settings have the radio's switch in
  their title. Text fields are outlined only when a keyboard moves the focus to
  them, with Tab.
- Icons are Vetrio's vector images. An application whose icon name Vetrio maps
  is shown with Vetrio's icon, another with its own; files and folders always
  use Vetrio's.
- Holding an item and letting go, or a right click, opens a menu of what can be
  done with it, or with the place under empty space. A tap outside a menu or a
  dismissible dialog closes it and does nothing else.
- Holding and moving drags the item, through Wayland's drag and drop: files onto
  folders, Trash, the home screen and other applications, and selected text into
  text fields. Resting on a folder opens it, and resting on the navigation area
  switches to another application. The mouse drags without the hold.
- Files and folders are named in place, on the item.
- A swipe in from a side edge goes back: it closes the keyboard, then what
  floats over the screen, then goes back within the application. At the
  application's first screen it minimizes the application, which keeps running.
  Applications other than Veyrune's receive the Back key and decide themselves.
  A quick short flick counts, and drawing the finger back gives it up.
- Files on the home screen are those of the XDG desktop folder. A tap opens
  one. Trash on the home screen is Files, shown at Trash; its menu empties it.
- Files, Settings and Terminal are first-party applications in `Applications/`, each a
  Wayland client in a process of its own. They link the Toolkit, the Components
  and the services, not the interface or the compositor. Only the interface
  holds the password and pairing agents and serves notifications; Settings
  lists them through `org.veyrune.Notifications1`.

File management belongs to the system, and works without Files:
- `veyrune-file-operations`, a systemd user service started over D-Bus, copies,
  moves, deletes, trashes and restores. It runs several operations at once,
  asks about names that are taken, pauses and resumes, and keeps a record from
  which an interrupted operation continues. Copies are written beside their
  destination and named only when complete; a move removes originals only once
  their copies are on the storage.
- Transfers show in one notification with their controls. Closing Files or
  dismissing a banner does not stop them.
- A name that is taken is asked about. A choice for all is offered only when
  more conflicts are foreseen.
- Files and the home screen share one clipboard with other applications.
- Hidden files are shown after Settings, Advanced, Show hidden files. Copying
  and deleting a folder include them either way.

While locked, applications are neither shown nor given input. If `veyrune` ends,
so does the session, and `greetd` asks for the password again. A short press of
the power key locks and turns the screen off; a long press opens the power menu.

First-run setup makes its changes in a root service (`veyrune-setup`), reached
over a socket that only the login screen's user can open, and only until setup
is complete. A system that already has an account is not set up again.

### Limitations

- What the panel shows between the login screen and the session has not been
  observed on the phone (`Documentation/Hardware.md`). While `greetd` runs, the
  kernel console is not shown on the display.
- File operations, removable storage and the file clipboard have not been
  exercised on the phone.
- Only JPEG, PNG and BMP files have previews, which Files shows when asked to
  in its menu.
- The camera opening comes from the phone's Android device trees and has not been
  checked on the panel.
- X11 applications report no text fields, so the on-screen keyboard does not
  appear for them.
- The on-screen keyboard types ASCII only, and Veyrune's own screens are in
  English.
- Bluetooth pairing, brightness control and audio routing are unverified on the
  device (`Documentation/Hardware.md`). There is no control for vibration or
  screen rotation.
- That the flashlight lights has not been seen on the phone
  (`Documentation/Hardware.md`).

## Build

Everything is built in GitHub Actions by `.github/workflows/veyrune.yml`,
natively on arm64, from the scripts in `Build/`:

| Job | Does |
|---|---|
| `checks` | formatting (`.clang-format` for C++), shell lint, device boundary, private files, action pins |
| `kernel` | kernel package, DTB and config; cached on its inputs |
| `packages` | device support, icon and `veyrune` packages from a Debian snapshot, cached on their inputs; their installation into a clean root without recommended packages; the tests and the C++ build; the screens of the system on a headless compositor (`interface-reference` artifact) |
| `image` | root file system with Veyrune, without recommended packages; `boot.img`, `userdata.img` and `testboot.img`; checks of the images and the Installer |
| `publish` | a GitHub release, only for a manual run with `release` set |

A successful run has two artifacts, each with `SHA256SUMS`, `SOURCES` and
`device.env` (the device profile the Installer reads):

| Artifact | Contents |
|---|---|
| `veyrune-packages` | kernel, device, `veyrune-vetrio` and `veyrune` packages, kernel config, DTB, package manifest |
| `veyrune-image` | `boot.img`, `userdata.img` (Android sparse ext4), `testboot.img`, `Firmware.list` |

The image holds Debian, kernel, device support and Veyrune, without firmware, SSH
key or account. It leaves out recommended packages, Chromium, Qt's Wayland plugin,
the desktop portals and the diagnostic tools (evtest, libdrm-tests, kmscube); APT
installs them on request. It has not been booted on a phone.

## Installer

The scripts run on macOS with `gh`, `ssh`, `python3` and `fastboot`. Each takes a
directory with a downloaded artifact, or a run number to download it:

    gh run download RUN_ID -n veyrune-packages -D out/packages
    gh run download RUN_ID -n veyrune-image -D out/image

`VEYRUNE_PHONE` sets the phone's address; the default is the USB link,
`172.16.42.1`.

### Update an installed phone

    Installer/Deploy.sh out/packages                  # differences and APT plan only
    Installer/Deploy.sh out/packages --apply          # snapshot, then install
    Installer/Deploy.sh out/packages --boot --apply   # with the kernel

Without `--boot` the kernel package is left out. A plan that removes a package
not declared with `--remove NAME` stops the deployment (`rosemary-device`, which
the device package replaces, is declared). The first installation of the device
package takes over files that were copied to the phone by hand and replaces their
contents; later upgrades keep locally modified configuration. Nothing is rebooted.

Without `--boot`, a plan that installs anything not in the artifact also stops,
since such a package could rebuild the boot image, and the message lists those
packages. When the new packages need Debian packages that the phone lacks, check
and install them first, then deploy again:

    apt-get -s install --no-remove NAMES      # on the phone: read the plan
    apt-get install --no-remove NAMES

### Move an installed phone to Veyrune

First install the Debian packages that Veyrune needs and the phone lacks, on the
phone (see `Depends` in `Packaging/System/debian/control`). Recommended packages are
left out, as in the image:

    apt-get update
    apt-get -s install --no-install-recommends --no-remove NAMES      # read the plan
    apt-get install --no-install-recommends --no-remove NAMES

Then, from the host:

    old="--remove veyrune-shell --remove veyrune-session"
    Installer/Deploy.sh out/packages $old             # differences and APT plan only
    Installer/Deploy.sh out/packages $old --apply     # installs Veyrune
    Installer/Migrate.sh out/packages                 # plan only
    Installer/Migrate.sh out/packages --apply         # removes the earlier environments

Without `--boot` the phone's kernel and boot partition stay as they are. If
`Deploy.sh` refuses because a package would rebuild the boot image, read its
message before adding `--boot`.

`Migrate.sh` makes `greetd` the display manager and purges Cutefish, Glacier,
`phoc`, Squeekboard and the earlier Veyrune packages. It keeps accounts and home
directories. It takes a snapshot first and reboots nothing. An account that
exists already signs in on the lock screen.

`Installer/Snapshot.sh out/packages` saves a snapshot on its own, under
`private/recovery/snapshots/`, with the restore commands in `RESTORE.txt`.

### New installation

This erases `userdata`. Hold Power + Volume Down for Fastboot, then:

    Installer/Flash.sh out/image boot_a=boot.img userdata=userdata.img
    Installer/Flash.sh out/image boot_a=boot.img userdata=userdata.img --write --erase-userdata
    Installer/Provision.sh out/image

The first command only checks. `Flash.sh` writes `boot_a` and `userdata` and no
other partition. `Provision.sh` sends the SSH public key over the USB cable to a
socket that exists only until the phone has a key, copies the firmware, factory
records and account over SSH, compares them with `Firmware.list` and reboots.
Until then, whoever controls the USB cable can set the key; they could also flash
the unlocked phone.

## Private inputs

`private/` is ignored by git and must be backed up separately: partition backups
and recovery snapshots, the SSH key pair `dev_ed25519`, vendor firmware in
`firmware/vendor/`, factory device records in `firmware/device/` and an optional
`account` file (`name:hash`, hash from `openssl passwd -6`) for a user account.
`Devices/Xiaomi/Rosemary/Firmware.list` names the firmware and records. CI never
reads them; `Provision.sh` copies them to the phone.

## Licences

Original code is under the BSD 3-Clause licence (`LICENSE`). The kernel patches,
the kernel config fragment and `reboot-mode.c` use the GPL-compatible licences
named in their headers. Upstream sources keep their own licences. The icons in
`veyrune-vetrio` are Vetrio's, under its non-commercial Community License.
