# UIX Lite v0.6

UIX Lite v0.6 extends the retail Microsoft 5960 dashboard while retaining its
Xbox Live/Insignia compatibility. Back up the
dashboard before installing it and use it only on a modded Xbox whose boot
method does not depend on the Microsoft dashboard files.

UIX Lite v0.6 can be installed with UIX Lite Installer or built and patched
from source with Python 3 or VisualXIP.

## Highlights

- A configurable Launcher for applications, dashboards, games, emulators,
  homebrew, and Cerbios disc images.
- Live dashboard skins with color, texture, background, and mesh overrides.
  Skin settings may use `.ini` or legacy `.xbx` files.
- Stock and REZN8-style main menus, configurable menu items, QuickLaunch, title
  caching, recent titles, and an optional screensaver.
- An in-dashboard FTP server with real file attributes and timestamps, active
  and passive transfers, safe uploads, rename, and large-file resume.
- Discord Presence relay support over UDP, TCP, or WebSocket.
- Asynchronous NTP/SNTP clock synchronization.
- Optional 720p and 128 MB RAM patches.
- A selectable XOnline Dashboard patch for matching skin colors and textures,
  720p, font-path correction, and alternate-dashboard return.

## Installer and updates

- The standalone UIX Lite Installer installs or updates UIX Lite, offers to
  repair missing or unrecognized original 5960 files, and can restore the
  original dashboard. Choosing whether to repair retained files continues
  setup either way. Restore recreates a missing `C:\xboxdash.xbe` and uses
  `C:\xb0xdash.xbe` on a recognized alternate layout. Setup asks before
  overwriting an unrecognized primary dashboard when it cannot identify such
  a layout.
- Online updates verify signed release metadata and download only the files
  that need to change. Offline installation uses a separate signed
  `.uixupdate` archive alongside the installer. The updated standalone
  installer also supports offline original 5960 repair and restore using
  the optional signed `.uixrestore` archive.
- Dashboard settings let you turn startup update checks on or off and check
  for updates manually.
- Setup shows progress during the installation check, verification, staging,
  and apply, and displays localized prompts and results.
- Upgrades import legacy settings, title names, and custom skins. An existing
  skin selection takes precedence over the imported selection.
- After a verified commit and completed migration, setup cleans up staging,
  backups, and transaction logs. Interrupted transactions retain the verified
  backups needed for recovery. The standalone installer offers recovery when
  it detects an interrupted transaction.

## Dashboard patch features

| Feature | What it does |
|---|---|
| `drives` | Maps the CD-ROM, cache partitions, extended partitions, and supported second-HDD partitions, then warms the extended-partition subsystem on a worker thread |
| `video720` | Enables 1280x720 progressive output with an HDTV pack when NTSC, widescreen, and 720p are enabled |
| `xipsig` | Loads modified XIP archives by bypassing their retail signature and digest checks |
| `dvdregion` | Removes the retail DVD region restriction |
| `ram128` | Clears the XBE `Limit64Megabytes` flag so upgraded hardware and emulators can expose memory above 64 MB |
| `skins` | Loads live-switchable colors, textures, backgrounds, and supported `.xm` meshes from `E:\TDATA\fffe0000\UIXLite\Skins\<Name>\` |
| `discimages` | Finds and launches ISO and LZ4-compressed CCI images, including supported split images, through Cerbios |
| `config` | Adds file, title metadata, cache, network, Discord relay, NTP, and disc-image functions to `theConfig` |
| `ftp` | Runs the built-in FTP server after dashboard drive and network initialization |
| `xipregistry` | Expands the XIP archive registry to 64 entries and prevents out-of-bounds registrations that could hang level loading |

The dashboard patch features in the table are enabled by default. Select
features with `--only` or `--skip` in `patch.py`, or in VisualXIP.

## Skinning and interface

- Settings now live in `E:\TDATA\fffe0000\UIXLite\config.ini`.
- `E:\TDATA\fffe0000\UIXLite` and its `Skins` directory are created during
  dashboard startup.
- A skin can be stored as `<Name>.ini` or `<Name>.xbx`; `.ini` takes precedence
  when both are present.
- Dashboard XBX textures can be replaced by same-name files in the selected
  skin. Tracked mesh nodes can switch to skin `.xm` files and restore their
  archive-qualified retail paths when an override is removed.
- Backgrounds and layer meshes can be changed without rebooting when the XAP
  keeps the relevant nodes active for loading.
- The REZN8 main-menu option includes animated or static orbs, Launcher
  integration, an analog-clock screensaver, and coordinated Info Panel state.
- The stock main menu, tHc orb option, customizable actions, four-button
  QuickLaunch, title icons, title caching, and recent-title launch remain
  available.
- UIX settings, FTP status, NTP, Discord Presence, skins, cache management, and
  translations are integrated into the dashboard UI.

## FTP server

FTP starts once the dashboard drives and network are ready. It defaults to
`xbox` / `xbox` on port 21 and can be configured or disabled in
`E:\TDATA\fffe0000\UIXLite\config.ini`.

- Exposes `C`, `D`, `E`, `F`, `G`, `X`, `Y`, and `Z`, plus supported
  `E2`/`F2`/`G2` second-HDD volumes. The optical drive appears only when media
  is present.
- Supports simultaneous FTP sessions and transfers of different files. The
  default limit is four sessions, configurable from 1 to 16; simultaneous
  writes to the same destination return `450 File busy`.
- Supports active and passive mode, upload/download, `REST` resume through
  offset `4,294,967,294`, directory creation/removal, deletion, and
  `RNFR`/`RNTO` rename.
- Reports actual FATX attributes and last-write dates. Unix-style listings use
  the time for recent entries and the year for entries older than six months.
- Uses tested 32 KiB data-socket buffering. Hardware testing reached about
  6.2 MiB/s; emulator networking performance varies.
- Writes normal uploads to a same-directory temporary file and replaces the
  destination only after successful completion, preventing a failed transfer
  from truncating an existing file.
- Reports insufficient disk space separately from data-connection failures.
- Rejects unknown drives and invalid directory listings with a `550` reply.
- Restricts active-mode `PORT` targets to RFC 1918 private networks.

FTP is intentionally plain text and exposes writable partitions. Use it only
on a trusted private network.

## Disc-image support

- Launcher folders containing ISO or CCI images can boot through the Cerbios
  virtual DVD drive. Image discovery accepts single files and first slices of
  supported multipart names, and prefers `default.xbe` when present.
- ISO and CCI metadata readers can retrieve a title ID and title name and can
  export the embedded `$$XTIMAGE` without mounting the image.
- CCI metadata access supports LZ4-compressed data.
- Native mounting and metadata access support up to eight numbered ISO/CCI
  slices using Repackinator or DVD2Xbox filenames.
- A stale Cerbios virtual disc is detached when the dashboard starts after a
  mounted title exits.
- Keep only the intended disc image in a title folder; ambiguous folders with
  both an ISO and CCI may cause an external attacher XBE to select the wrong
  image.

Cerbios build 8008 or newer is required for disc-image launching.

## Network services

### Discord Presence relay

`theConfig.SendDiscordRelayAsync(titleID)` sends presence updates without
blocking the XAP. UDP, TCP, and WebSocket delivery all run on a worker thread;
UDP additionally waits for its overlapped `WSASendTo` operation to complete
before reporting success. Relay state is available through
`GetDiscordRelayStatus()`.

The relay is configured under `[DiscordRelay]` in
`E:\TDATA\fffe0000\UIXLite\config.ini`.
Ports 1101, 1102, and 1103 select WebSocket, UDP, and TCP respectively.
`PresenceEnabled` is controlled by the dashboard's **Enable Discord Presence**
setting.

### Network time

`theConfig.SyncNetworkTimeAsync()` resolves either a hostname or IPv4 address,
queries an SNTP server on a worker thread, validates the reply, and updates the
system UTC clock. It defaults to `time.nist.gov` on standard NTP port 123 and
preserves the dashboard's timezone and daylight-saving settings. Status is
available through `GetNetworkTimeStatus()`.

Boolean configuration values accept `true`/`false`, `yes`/`no`, `on`/`off`,
and `1`/`0`.

## `theConfig` additions

The patch exposes XAP-callable functions for:

- applying the selected skin;
- launching and reading ISO/CCI disc images;
- retrieving XBE and disc-image title IDs and names;
- exporting XBE and disc-image title artwork;
- checking, copying, moving, deleting, and creating files and directories;
- creating `TitleName=<name>` metadata files;
- clearing the dashboard, X, Y, and Z caches;
- reading the console's IPv4 address;
- sending Discord relay updates and reading their status; and
- synchronizing network time and reading its status; and
- checking for dashboard updates and reading the check status.

See [`Patches/README.md`](Patches/README.md) for exact function names,
signatures, return values, and diagnostics.

## XOnline Dashboard patch

The separate hash-locked XOnline patcher has selectable `colors`, `textures`,
`video720`, `redirect`, and `fontpath` features.

- Reads the same `[default] CurrentSkin` setting and skin directory as the 5960
  dashboard when XOnline Dashboard starts.
- Applies matching `Color`, `ColorA`, and `ColorB` material values.
- Replaces matching textures normally loaded from `C:\xodash\Media\Xbx`;
  missing
  overrides retain the retail texture.
- Enables matching 720p device and UI dimensions.
- Corrects the retail Xbox font path to the partition root.
- Returns to `C:\xb0xdash.xbe` when present and otherwise preserves the normal
  `xboxdash.xbe` return path and launch arguments.
- Does not redirect `.xbg` models and does not live-switch skins while inside
  XOnline Dashboard.

The command-line patcher and `xonlinedash-uixlite.vxp` both validate the
supported retail XBE before making changes.

## Stability and compatibility fixes

- Corrected XIP signature-hook control flow that could corrupt execution and
  cause non-English dashboards or modified XIPs to boot-loop.
- Moved FTP startup until after dashboard drive mapping and configuration paths
  are available.
- Fixed FTP enable/disable parsing, upload failure handling, timestamps,
  attributes, large resume offsets, and active/passive data-socket behavior.
- Added cache clearing for X, Y, Z, and `E:\CACHE`; the dashboard's locked
  `LocalCache00.bin` is intentionally retained and does not count as failure.
- `Move` and `Copy` now support files and complete directory trees across
  mapped partitions. Recursive `DeleteDir` replaces the former empty-directory
  `RemoveDir`, while `DeleteFile` remains separate for safety.
- Expanded live texture and mesh tracking and restored retail archive paths
  when skin overrides are removed.
- Improved Info Panel show/hide ownership across the stock menu, REZN8 menu,
  levels, and screensaver.

## Installation

### Online or offline installer

Extract `UIX Lite Installer.zip`, copy its installer folder to the Xbox, and
launch `default.xbe`. Choose **Install or Update UIX Lite** to download and
install the current release.

For offline installation, place the separate
versioned `.uixupdate` release archive beside `default.xbe` and leave
the archive intact. For offline original 5960 repair or restore, place
`UIX-Lite-Offline-Retail-5960.uixrestore` beside the updated installer’s
`default.xbe` as well. A stock restore needs only the `.uixrestore` archive.
See the [main README](README.md#installation) for the installation steps.

### Build xbes from source

- **Dashboard and XOnline Dashboard.** Use the Python patchers or apply
  `xboxdash-5960-uixlite.vxp` and `xonlinedash-uixlite.vxp` in VisualXIP.
  See the [dashboard patch guide](Patches/README.md) and the
  [XOnline patch guide](Patches/xonline/README.md).
- **Updater (`update.xbe`).** In VisualXIP, choose **Patch update.xbe** from the
  **Tools** menu. From `Patches/update`, you can also run
  `python build.py apply ../update.xbe update-patched.xbe`.
  See the [updater patch guide](Patches/update/README.md) for rebuilding
  its VXP from source and choosing 720p support.

Use working copies of the supported retail 5960 XBEs. The patchers verify
the retail inputs and write new output files.

## Current status and known limitations

- Core skinning, FTP, disc-image, relay, NTP, 720p, and Insignia paths received
  targeted testing. Install, migration, and interrupted-transaction recovery
  were also tested, including offline repair and restore, missing dashboard
  XBEs, and confirmation before replacing an unrecognized primary XBE.
- A boot worker initializes the extended F/G partition subsystem without
  blocking dashboard rendering or input. Native completion is exposed to the
  XAP so completed warm-up suppresses the indexing message without discarding
  queued scans, launches, directory loads, cache refreshes, or UDATA work. If
  an extended partition is used early, the existing indexing message covers
  the remaining delay. The tested initialization took about 49 seconds;
  filesystem operations issued before it finishes may still wait behind the
  storage stack's shared initialization lock.
- Skin material names are shared. Changing a material's RGBA values affects
  every object that uses that material, including intentionally translucent
  materials.
- XOnline skins are loaded only when entering XOnline Dashboard; they are not
  switched live within it.

## Requirements

- A modchip or softmod that does not rely on the Microsoft dashboard files to
  boot.
- A complete retail 5960 Microsoft dashboard installation.
- Cerbios build 8008 or newer for disc-image launching.
- Python 3 or the latest VisualXIP when applying the patches yourself.
- LLVM only when rebuilding the C payloads from source.

## License

The patch source under [`Patches/`](Patches) and the repository scripts are
licensed under the GNU General Public License v3.0 or later. See
[`LICENSE`](LICENSE).
