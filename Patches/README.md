# UIX Lite XBE patches

This directory contains the source, command-line patcher, and VisualXIP package
for applying the UIX Lite changes to a retail 5960 `xboxdash.xbe`.

## Patching

You need the retail 5960 `xboxdash.xbe` (from `C:\` on the Xbox) and one of
these patchers:

- Python 3 for the command-line `patch.py` patcher; or
- the latest VisualXIP for the graphical `.vxp` patch package.

### Python command line

```
python3 patch.py xboxdash.xbe xboxdash_uixlite.xbe
```

### VisualXIP

Open `bin/xboxdash-5960-uixlite.vxp` in the latest VisualXIP, select the retail
`xboxdash.xbe` as the input, choose the features you want, and save the patched
XBE to a new file. The `.vxp` contains the payload, symbols, feature
definitions, hooks, and in-place edits; it does not contain a patched Microsoft
XBE.

VisualXIP includes the official TeamUIX dashboard patches and XAP dictionary
by default. To add custom
definitions, choose **Tools > XAP Dictionary > Load from .vxp...**. VisualXIP
remembers your selection. Use **Reload package** after replacing the file or
**Use built-in dictionary** to restore the TeamUIX defaults.

When adding a node or extending one, include a section for that node in
`package-manifest.ini`. List the properties and functions available on a new
node, including inherited members. For a retail node, list only the additions.
VisualXIP merges these entries with its retail dictionary.

```ini
[xap.node.Diagnostics]
visible=bool visible
children=Node[] children
GetFreeRamMB=int GetFreeRamMB()
```

The package builder also copies Config functions from `[xap.node.Config]`
into `[xap.config]` for older editors.

Both methods verify that the input is the retail 5960 XBE (MD5
`08d3a6f99184679aa13008d6397bacce`), refuse anything else, and never modify
the input file. Copy the newly patched output back to
`C:\xboxdash.xbe` along with the UIX Lite XIPs.

In VisualXIP, select features in the feature list. On the command line, use
`--only` or `--skip` with comma-separated feature names:

| Feature | What it does |
|---|---|
| `drives` | Maps the CD-ROM internally as `B:` (displayed as `D:` only with media present), HDD0 cache partitions 3/4/5 as `S:`/`V:`/`W:` (displayed as `X:`/`Y:`/`Z:`), partitions 6/7 as `N:`/`O:`, and a second hard drive's partitions 6/7/1 as `P:`/`Q:`/`R:`; a boot worker warms the extended-partition subsystem |
| `video720` | 1280x720 progressive on an HDTV pack when 720p and widescreen are enabled (NTSC), with presentation synchronized to the display mode |
| `xipsig` | Loads modified XIPs by skipping the signature and digest checks. UIX Lite's XIPs need this |
| `dvdregion` | Plays DVDs from any region |
| `ram128` | Clears the XBE `Limit64Megabytes` initialization flag, allowing a RAM-upgraded Xbox or emulator to expose memory above 64 MB |
| `skins` | Theseus-style skins from `T:\UIXLite\Skins\<Name>\`, switchable live from Settings > Skins |
| `discimages` | Title folders with ISO or CCI images, including supported split images, show in the Launcher and boot (Cerbios) |
| `config` | File operations, title information, cache management, networking, Discord relay, time synchronization, and signed update checks exposed to XAP |
| `ftp` | FTP file server on port 21 for pushing files to the console over the LAN |
| `diagnostics` | Registers the Diagnostics XAP node and its performance counters |
| `xipregistry` | Expands the XIP archive registry from 20 to 64 entries and checks capacity before registering a new archive |

Each skin's settings may be stored as either
`T:\UIXLite\Skins\<Name>\<Name>.ini` or the legacy Theseus
`T:\UIXLite\Skins\<Name>\<Name>.xbx`. If both exist, `.ini` takes precedence.

Every XBX texture requested by the 5960 dashboard is eligible for a same-name
override in the selected skin folder. The built-in asset groups additionally
provide compatible alias names. Mesh eligibility remains separately limited.

```
python3 patch.py --skip video720 xboxdash.xbe xboxdash_uixlite.xbe
```

### Diagnostics HUD

The default patch includes the Diagnostics node. The overlay is off by default.
To show it, add the following to `E:\TDATA\fffe0000\UIXLite\config.ini`
and reload the dashboard:

```ini
[Diagnostics]
Enabled=true
```

It shows guest CPU utilization, draw rate, average and worst draw intervals,
and Ethernet receive and transmit rates. GPU utilization displays `N/A`.

### FTP

FTP starts by default with the scene-standard `xbox` / `xbox` credentials. Each drive is a folder at the root,
using the same letters the dashboard's file browser shows (`C`, `D`, `E`, `F`, `G`, `X`, `Y`,
`Z` for the HDD, `E2`/`F2`/`G2` for a second HDD), so `E:\` on the box is `/E`. 
It comes up on its own once the network is ready and coexists with
Insignia sign-in.

Configure or disable it in `T:\UIXLite\config.ini` (all keys are optional).
`T:` maps to `\Device\Harddisk0\Partition1\TDATA\fffe0000\`:

```
[FTP]
Enabled=1      ; 0/false/no/off disables the server
User=xbox      ; login name
Pass=xbox      ; password
Port=21        ; listen port
MaxConnections=4 ; simultaneous client sessions (1-16)
```

The dashboard's LAN IP is available to skins as `theConfig.GetIPAddress()`
(returns e.g. `192.168.1.50`), the same way `GetXdashVersion()` works, so a
skin can show people where to point their FTP client.

### Network time

`theConfig.SyncNetworkTimeAsync()` synchronizes the system's UTC clock with an
SNTP server without changing the dashboard's timezone or daylight-saving
settings. Configure it in `T:\UIXLite\config.ini` (all keys are optional):
The patcher appends the required `NtSetSystemTime` ordinal to reserved space at
the end of the retail kernel-import thunk table, so the Xbox loader resolves it
for the running kernel rather than relying on a kernel-build-specific address.

```ini
[NTP]
Enabled=1
Server=time.nist.gov ; hostname or numeric IPv4
Port=123
Timeout=5000     ; response timeout in milliseconds (1000-30000)
```

Call it after `GetIPAddress()` no longer returns `0.0.0.0`. The UDP request is
completion-confirmed on the XAP caller thread; waiting for and validating the
reply, then setting the clock, happens on a worker thread.
`LIST` reports each entry's actual last-write month, day, hour, and minute,
reports files and directories separately, and removes write permission from
entries carrying the FATX read-only attribute.

The server supports active and passive transfers, resume, upload/download,
directory creation/removal, deletion, and file or directory rename through
the standard `RNFR`/`RNTO` command pair. Active-mode targets are restricted to
RFC 1918 private networks (`10/8`, `172.16/12`, and `192.168/16`) to prevent
public FTP bounce targets. Both active and passive data sockets use a tested
32 KiB receive buffer. Multiple client sessions can transfer different files
concurrently. The default limit is four control sessions (including directory
browsing), configurable with `MaxConnections`. A conflicting upload returns
`450 File busy`; all active reservations are released when the operation ends.
`REST` resume offsets are supported through
`4,294,967,294`, including offsets above 2 GiB; invalid, overflowing, missing-
file, and beyond-end offsets are rejected without modifying the destination.

A normal `STOR` upload is written to a same-directory temporary file and only
replaces the destination after the complete transfer, so a broken connection
does not truncate an existing file. A short disk write, including a full FATX
partition, returns FTP status `452 Insufficient storage space`; other data
connection failures return `426 Transfer failed`. FTP is cleartext and exposes
writable partitions, so use it only on a trusted LAN.

The XBE's signature isn't redone, so like every UIX Lite build it needs a
modded BIOS.

## How it's put together

| Path | What |
|---|---|
| `src/*.c` | The code the patches add, built into one new section (`.uixlite`, at `0x001fe000`) |
| `src/dash5960.h` | The retail addresses the code calls into |
| `bin/uixlite.bin`, `bin/symbols.txt` | That code, prebuilt by `build.sh`, so patching needs only Python |
| `bin/xboxdash-5960-uixlite.vxp` | Self-contained VisualXIP patch package generated from `package-manifest.ini`, the payload, and symbols |
| `patch.py` | Adds the section, points the hook sites at it, and makes the in-place edits (listed in the file with the instructions they write) |

Hooks are 5-byte `call`/`jmp` redirects at these sites:

| Site | Retail | Goes to |
|---|---|---|
| `0002dca1` | main starts the dashboard | `patch_start` (`drives.c`): mount the drives, start the FTP server, then start it |
| `0002ce6f` | D3D setup creates the device | `patch_create_device` (`video.c`): adjust the present parameters first |
| `0002d89d` | startup builds the material table | `patch_material_init` (`skins.c`): then apply the current skin's colors |
| `0006172f` | texture cache miss looks in the XIPs | `patch_texture_from_xip` (`skin_textures.c`): swap in the skin's texture |
| `0005c221` | a dirty Mesh node reloads its URL | `patch_mesh_load` (`skin_meshes.c`): use the selected skin's `.xm` when present |
| `00050e1a` | the render path performs its initial/dirty Mesh load | `patch_mesh_load` (`skin_meshes.c`): track and skin meshes loaded outside the ordinary update pass |
| `0005c297` | Mesh cache lookup receives the resolved virtual path | `patch_mesh_cache_lookup` (`skin_meshes.c`): save the retail XIP path and substitute the skin path |
| `0005c0c4` | a Mesh node is destroyed | `patch_mesh_destroy` (`skin_meshes.c`): remove the node from live-reload tracking |
| `0003a490` | theConfig's script function table | `patch_config_getfunctionmap` (`config_functions.c`): adds the script functions below |

Every loaded `.xm` Mesh node is tracked for live skin changes. A matching file
in the selected skin replaces its retail mesh; `cellwall.xm` and
`Inner_cell-FACES.xm` additionally remain aliases. If a matching skin file is
absent, the saved archive-qualified XIP path restores the retail mesh
synchronously when `ApplySkin()` runs.

`ApplySkin()` reloads a Mesh only when it is currently using a skin override or
the newly selected skin supplies one. Unrelated retail meshes are left in place
so they retain the Inline/XIP context in which they were originally resolved.
Each tracked Mesh also remembers its last successfully submitted URL. If XAP
changes that URL while the node is hidden, `ApplySkin()` reloads just that node;
the saved archive-qualified path supplies the original Inline/XIP directory.

### Script functions added to theConfig

Callable from XAP as `theConfig.<name>(...)`:

| Function | Signature | What it does |
|---|---|---|
| `ApplySkin()` | void | Re-apply the current skin's colors/textures (`skins.c`) |
| `LaunchDiscImage(path)` | int | Boot a `.iso`/`.cci` via Cerbios (`disc_image.c`) |
| `GetDiscImageTitleID(imagePath)` | string | Read the 8-hex TitleID from `default.xbe` inside an XISO or LZ4-compressed CCI; returns empty for invalid images |
| `GetDiscImageTitleName(imagePath)` | string | Read the certificate title from `default.xbe` inside an XISO or LZ4-compressed CCI |
| `ExportDiscImageTitleImage(imagePath, imageDestination)` | bool | Export the raw `$$XTIMAGE` section from `default.xbe` inside an XISO or LZ4-compressed CCI |
| `DiscImagesSupported()` | int | 1 if Cerbios's virtual drive is present |
| `GetIPAddress()` | string | The console's LAN IP, e.g. `192.168.1.50` (`hostinfo.c`) |
| `GetXbeTitleID(path)` | string | 8-hex TitleID from a title's `default.xbe`, e.g. `4D530064` (`fileops.c`) |
| `GetXbeTitleName(path)` | string | Title name from a title's `default.xbe` certificate (`fileops.c`) |
| `ExportXbeTitleImage(sourceXbe, imageDestination)` | bool | Export the source XBE's raw `$$XTIMAGE` section; false if absent or on I/O failure |
| `DeleteFile(path)` | int/bool | Delete a file; 1 on success |
| `CreateDir(path)` | int/bool | Create one directory; parent directories must already exist |
| `DeleteDir(path)` | int/bool | Recursively delete a directory and all of its contents |
| `Move(src, dst)` | bool | Move a file or complete directory tree; cross-partition moves copy first and delete the source only after the copy succeeds |
| `Copy(src, dst)` | bool | Copy a file or complete directory tree between mapped partitions; files replace the destination, while a directory destination must not already exist |
| `CreateTitleMeta(path, titleName)` | bool | Create or replace a text metadata file containing `TitleName=<titleName>` |
| `ClearCache()` | int/bool | Format cache partitions X:, Y:, and Z:, then recursively clear `C:\cache`; the running dashboard's locked `LocalCache00.bin` is intentionally retained and does not count as a failure |
| `SendDiscordRelay(titleID)` | int | Send a title ID to the configured relay and block until complete |
| `SendDiscordRelayAsync(titleID)` | int | Queue UDP, TCP, or WebSocket delivery on a worker thread |
| `GetDiscordRelayStatus()` | int | Relay state: 0 idle, 1 sending, 2 sent, or a negative Winsock error |
| `SyncNetworkTimeAsync()` | int/bool | Start an SNTP query after networking is ready; returns 1 if accepted |
| `CheckForUpdateAsync()` | int/bool | Start a signed TeamUIX update check on a worker thread; returns 1 if accepted |
| `GetUpdateCheckStatus()` | int | Read the worker state or the verified remote build date as a YYMMDD number |
| `GetNetworkTimeStatus()` | int | Time state: 0 idle, 2 querying, 3 synchronized, or a negative diagnostic code |
| `ExtendedPartitionsInitialized()` | int/bool | Returns 1 after the background extended-partition warm-up has completed |

### Split disc images

`LaunchDiscImage`, `GetDiscImageTitleID`, `GetDiscImageTitleName`, and
`ExportDiscImageTitleImage` accept single ISO/CCI images and numbered sets of
up to eight contiguous slices. Repackinator uses `Game.1.iso`, `Game.2.iso`
(or `.cci`), while DVD2Xbox uses `Game.part 00.iso`, `Game.part 01.iso`.
Pass the first slice's path. Slices retain the same base name and extension.
The metadata reader reads across slice boundaries, including compressed CCI
sectors. The Launcher discovers ISO and CCI filenames through XAP, selects the first eligible image alphabetically, and prefers `default.xbe` if present.

### Extended-partition initialization

The first access to an extended F/G partition makes the Xbox storage stack do
deferred initialization under a shared filesystem lock. With the `drives`
feature enabled, UIX Lite starts that work on a native worker after the retail
drive initializer has established the normal dashboard mappings. Rendering and
controller input remain on the dashboard thread.

`default.xap` polls `theConfig.ExtendedPartitionsInitialized()`. Once ready it
sets `bHDDInitialized`; any queued initialization request proceeds directly to
its scan, launch, directory-load, cache-refresh, or UDATA operation without
showing the indexing message. If an extended partition is requested before the
worker completes, the existing indexing message covers the remaining delay.
Filesystem operations issued during warm-up can still wait behind the storage
stack's shared lock. Testing observed approximately 49 seconds for the initial
probe on the affected setup.

Network-time diagnostics are `-21001` disabled, `-21002` network not ready,
`-21003` socket creation, `-21004` socket option, `-21005` event creation,
`-21006` request transmission, `-21007` receive failure, `-21008` timeout,
`-21009` through `-21013` invalid reply/time, `-21014` clock update failure,
`-21015` worker creation failure, and `-21016` hostname resolution failure.

Relay status uses negative Winsock errors for socket failures. Diagnostic
codes `-20001` through `-20004` identify invalid configuration, network not
ready, worker creation failure, or an unsupported relay port; `-20010` and
`-20011` identify socket creation or `SO_INSECURE` failure without a Winsock
error value.
Diagnostic code `-20013` means the UDP request did not complete within ten
seconds. Codes `-20014` and `-20015` mean its completion status or completed
byte count was invalid.
Configure the relay in `T:\UIXLite\config.ini`:

```ini
[DiscordRelay]
PresenceEnabled=false
IP=192.168.1.100
Port=1102
```

`PresenceEnabled` is a boolean (`true` or `false`) read and written by the XAP;
the dashboard's **Enable Discord Presence** setting controls this value.
Port `1101` uses WebSocket, `1102` uses UDP, and `1103` uses TCP. The address
must be a numeric IPv4 address. `SendDiscordRelayAsync` is non-blocking for all
three transports. Its worker waits for network readiness and, for UDP, waits for
the completion-confirmed `WSASendTo` operation before publishing status `2`.

The FTP server is `ftp.c`; it runs on the retail network stack through
`net.c` (listen/accept, which the stack has but doesn't export) and the
socket thunks. `ftp_tune.c` contains the appended 32 KiB active/passive data
socket tuning and STOR-result helper; keeping it after the established payload
preserves the validated hook addresses. No new retail hook site is needed:
`patch_start` starts the server.

The XIP and DVD region patches are small in-place edits; `patch.py` lists
each one with the retail bytes it expects and the assembly it writes.

## Building the code

Only needed if you change `src/`. Needs LLVM (`clang`, `ld.lld`,
`llvm-objcopy`, `llvm-nm`):

```
./build.sh
```

That rebuilds `bin/uixlite.bin`, `bin/symbols.txt`, and
`bin/xboxdash-5960-uixlite.vxp`; commit them with the source change.

## XOnline Dashboard skin patch

`xonline/patch.py` is a separate, hash-locked patcher for the included
`xonlinedash.xbe` (`SHA-256 FFE013D6...714D`). It reads the same
`[default] CurrentSkin` value each time XOnline Dashboard starts.
It applies `Color`, `ColorA`, and `ColorB` values to matching XOnline material
names. XBX textures found beside the selected skin's XBX file override files
with the same name under `B:\Media\Xbx`; missing replacements fall back to the
retail texture. `.xbg` models are never redirected, and live switching inside
XOnline Dashboard is intentionally not implemented. When XOnline Dashboard
returns to the main dashboard, the patch checks for `Y:\xb0xdash.xbe` and 
changes only the filename passed to the original lower-level launcher. If the
alternate file is absent, the retail `xboxdash.xbe` filename and all original
launch arguments are preserved. The patch changes the retail font path to
`\Device\Harddisk0\partition2\Xbox.xtf` and enables XOnline's matching 720p
device and UI dimensions when HDTV, widescreen, 720p, and NTSC are enabled.

Build and apply it on Windows with:

```text
xonline\build.bat
python xonline\patch.py xonlinedash.xbe xonlinedash_uix.xbe
```

On macOS or Linux, rebuild the payload and apply the patch with:

```sh
./xonline/build.sh
python3 xonline/patch.py xonlinedash.xbe xonlinedash_uix.xbe
```

The generated filename remains below the Xbox filesystem's 42-character
limit. Always keep the original `xonlinedash.xbe` so the patch can be rebuilt
from its verified retail input.

All XOnline features are enabled by default and can be selected with
`--only` or `--skip`: `colors`, `textures`, `video720`, `redirect`,
and `fontpath`. See [xonline/README.md](xonline/README.md) for the complete
feature table, skin paths, examples, and build details.

## Installer patch

The [updater patcher](update/README.md) builds the UIX Lite Installer from a retail 5960 `update.xbe`.

### Signed dashboard update check

Packages signed by a different key
require a dashboard checker and updater built to trust that key. To build a
community updater, use `--signed-key <public-key.pem>` and sign releases with
the matching private key. Keep the private key offline.

Call
`theConfig.CheckForUpdateAsync()` once from the XAP. Poll
`theConfig.GetUpdateCheckStatus()` and compare a returned YYMMDD build date
numerically with the installed build date.
The separate updater handles downloads and installation. Startup checks can
be controlled in UIX Settings or with the optional configuration setting below.

```ini
[Updates]
CheckAtStartup=true
```

| Status | Meaning |
| --- | --- |
| 0 | No check requested |
| 1 | Check in progress |
| Greater than 1 | Signed channel build date, as YYMMDD |
| -1 | Worker creation failed |
| -2 | Network did not become ready |
| -3 | Channel descriptor could not be downloaded |
| -4 | Signature missing or rejected |
| -5 | Signed channel metadata is unsupported or malformed |
| -7 | Invalid or duplicate update channel setting |
