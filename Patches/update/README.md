# UIX Lite updater

The updater patches the original Xbox Dashboard 5960 `update.xbe`. It can run
from UIX Lite or as a standalone installer and recovery tool.

## Requirements

- A modified Xbox or an xemu setup with an original 5960 dashboard or a
  supported UIX Lite installation.
- An Xbox network connection for online installation, updates, repair, and
  restore. Offline setup uses the applicable signed archive beside the
  standalone installer XBE.
- To apply the bundled patch, use Python 3 or a VisualXIP build with updater
  patch support, and a working copy of the original 5960 `update.xbe`.
- To rebuild the patch from source, use Python 3, LLVM for Windows, OpenSSL,
  and the public key for the releases the installer should trust. The full
  build below also needs the signed retail 5960 manifest and its public key.

## Build

### Apply the bundled patch

From `Patches/update`, run this command on your working copy:

```text
python build.py apply ../update.xbe update-patched.xbe
```

In VisualXIP, choose **Tools → Patch update.xbe** and select the original XBE.
`build.py apply` uses `bin/update-uixlite.vxp`. VisualXIP uses its embedded
patch. To use another VXP, select it in VisualXIP or pass `--package` to
`build.py apply`. Both patchers verify the original input and patched output.

### Rebuild from source

Run from `Patches/update` with your release public keys and a signed 5960
`manifest.ini` and `manifest.sig` in the `retail-5960` directory beside
`build.py`:

```text
python build.py build --signed-key teamuix-release-public.pem --retail-key retail-public.pem --output update-patched.xbe
```

The default input is `../update.xbe`. Use `--input` for another copy of the
original XBE or `--with-retail-restore` for a different manifest directory.
`build_retail_5960_release.py` prepares the signed retail release from a verified
5960 archive. The updater build uses only public verification keys.

Release builds include standalone installation and recovery, signed per-file
updates, and original 5960 repair and restore. Audio plays from the installed
dashboard files under `C:\Audio`. The 720p patch is included by default and
respects the console’s video settings. Pass
`--no-video720p` in Python or clear **Enable 720p** in VisualXIP when using the
bundled patch.

The native updater and bundled xUnzip2 sources are in [src](src). The signing
helper and installer translation tables are in [helpers](helpers).

To generate a VXP for the Python and VisualXIP patchers:

```text
python build.py package ../update.xbe update-patched.xbe bin/update-uixlite.vxp
```

## Features

- **Online updates.** Verifies signed metadata and stages only files that
  differ from the selected release.
- **Offline installation.** Reads a signed `.uixupdate` archive beside the
  standalone XBE and verifies the manifest and payload.
- **Original dashboard repair and restore.** Checks retained 5960 files and
  asks before repairing them. The standalone menu can also restore the
  original 5960 dashboard online or using the optional signed `.uixrestore`
  archive offline.
- **Recovery.** Detects interrupted transactions and offers to restore the
  previous dashboard from verified backups. Successful transactions clean up
  their staging and backups.
- **Legacy migration.** Imports settings, title names, and custom skins to
  `E:\TDATA\fffe0000\UIXLite` before returning to the dashboard. Existing
  settings take precedence. The installer imports an early v0.6 skin
  selection when needed and defaults to Stock when no selection exists.
- **Installer interface.** Shows progress during the retained-file check,
  verification, staging, and apply. Supports localized prompts, optional
  720p, and recovery FTP in standalone setup.

## Use

### From UIX Lite

Install the patched XBE at `C:\xodash\update.xbe`. When UIX Lite offers an
update, accept the prompt to open the updater and confirm when asked.

### Standalone online installer

1. Copy the patched XBE to an Xbox application folder, for example
   `E:\Apps\UIX Lite Installer\default.xbe`.
2. Launch it and select **Install or Update UIX Lite**. Follow the prompts for
   installation and any optional 5960 file repair.
3. To restore the original dashboard, choose **Restore MS Dash 5960**.
   Restore recreates a missing `C:\xboxdash.xbe` and uses `C:\xb0xdash.xbe`
   on a recognized alternate layout. If the installer cannot recognize an
   existing primary XBE or identify an alternate layout, it asks before
   overwriting the primary XBE. If setup detects an interrupted transaction,
   follow the recovery prompt.

### Standalone offline installer

1. Extract `UIX Lite Installer.zip` and copy its `UIX Lite Installer`
   folder to the Xbox. Put the optional release archive, for example
   `UIX-Lite-Offline-v0.6.261204-stable.uixupdate`, beside `default.xbe`. Leave the
   `.uixupdate` archive intact.
2. For offline original dashboard repair or restore, also place
   `UIX-Lite-Offline-Retail-5960.uixrestore` beside `default.xbe` before
   launching the installer. The archive must match the signed 5960 manifest
   built into this installer. Leave it intact.
3. Launch `default.xbe` and select **Install or Update UIX Lite**. If several
   archives are present, the installer chooses the newest compatible signed
   release. To restore 5960, choose **Restore MS Dash 5960**. That option
   requires only the `.uixrestore` archive.

### Build an offline 5960 archive

Add `--offline` when building the signed 5960 release from the original
archive. To package an existing signed release without signing it again, run:

```text
python build_retail_5960_release.py --signed-release retail-5960 --public-key retail-public.pem --output offline
```

The input folder must contain `manifest.ini`, `manifest.sig`, and the
`payload` directory. The command verifies the signature and checks every
payload against the signed manifest before writing `offline/UIX-Lite-Offline-Retail-5960.uixrestore`.

The updater uses [CrunchBite/xUnzip2](https://github.com/CrunchBite/xUnzip2). The bundled sources retain their upstream notices and license.

