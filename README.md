# UIX-Lite
## What's with all the names?

UIX, originally released in 2003, was a modification of source code developed by JbOnE/TeamUIX. In 2020, during the Covid-19 pandemic, various parts of the original Xbox source code tree, along with snippets of code from pre-UIX modifications like XboxDashNext (tHc Final), were discovered, sparking the revival of UIX as UIX Lite. Initially, UIX Ultra Lite was introduced during the launch of Insignia as a streamlined game launcher within the 5960 dashboard. It was designed to maintain Xbox Live (Insignia) support while preserving the original dashboard's aesthetic. However, as is common with many projects, "Ultra Lite" evolved over time. By August 2024, it became our mainline project and was rebranded simply as UIX Lite. Alongside it, we reverse engineered the 5960 dashboard from scratch, which grew into Theseus and UIX Desktop. That understanding of how the dashboard actually works is what now lets us write these patches as readable source (see [Patches](Patches)) rather than opaque byte edits, and to add features the original patches never could.

In the early 2000s, limited access to source code led to the creation of several pioneering projects like tHc, tHc Lite, TrueBlue, BlackStormX (BSX), User.Interface.X, and Dash2GAM. These projects laid the groundwork for what UIX would eventually become. The foundation of UIX was built by a dedicated sub-community within the Xbox scene, focused on modifying retail dashboard files. Contributions from notable figures such as JbOnE, Gcue, fuckdb, Vulgasprofanum,Xbox-Scene forums, and the xboxdash[.]net community were instrumental in shaping both UIX and TeamUIX. Today, we continue to explore these archives, integrating patches and mods from this rich legacy into a modern, live-enabled dashboard.

Our ultimate goal is to provide a legal, open-source, and distributable patch set, along with comprehensive tutorials to ensure ease of use.

Please note that a modified console is required to run this project. However, we will leverage two decades of modification techniques to simplify the process for end users as much as possible.

For more information and community support, join us on [Discord](https://discord.gg/qfVHTYD4xX).

## What is UIX Lite
As stated in the title above UIX Lite is a collection of patches and XIP edits that adds some of the features of UIX to the stock 5960 MS Dash. 
Some of these features include; 
* A customizable Launcher to launch titles from your Xbox hard disk, including ISO and CCI disc images with single-file or supported multipart names on Cerbios.
* An in-dashboard FTP server for pushing files to the console over the network.
* Background initialization of extended F/G partitions, with an indexing
  message only when they are accessed before initialization completes.
* Skins you can switch live from Settings>Skins.
* Built-in Discord Presence updating via xbdStats.
* Built-in NTP time synchronization.
* Integrated update checks and a standalone installer for signed online or offline installation, repair, and restore.
* The ability to customize the Main Menu items.
* An option to select the tHc Main Orb style.
* Define up to four QuickLaunch titles.
* Modify the Xbox Live item to say Insignia.
* All configuration changes can be made in-dashboard via Settings>UIX Settings.

## Installation

UIX Lite is for a modified Xbox. Start with a working original Microsoft
Dashboard build 5960 or a supported UIX Lite installation. Back up the dashboard
files before upgrading, and keep the original files that the release does not
replace.

## How-To (From Source)

1. Make a working copy of your retail 5960 dashboard files and XIP archives.
2. Apply the XBE patches with Python 3 or VisualXIP. See the
   [patch guide](Patches/README.md) for the dashboard and XOnline patchers and the
   [updater guide](Patches/update/README.md) for the updater patch.
3. In VisualXIP, open each working copy of a retail XIP that has updates under
   [Xip Source](Xip%20Source). Add or drag and drop the updated files into the
   matching archive, replace existing entries when prompted, and choose
   **File → Save**.
4. Copy the patched XBEs and updated XIPs to the matching dashboard paths on
   the Xbox.

## How-To (Auto-Magically)

### Online Installer

1. Download and extract `UIX Lite Installer.zip` from Releases. Copy the
   installer folder to the Xbox, for example as `E:\Apps\UIX Lite Installer`.
2. Launch UIX Lite Installer and choose **Install or Update UIX Lite**. The
   installer verifies the signed release and downloads the files that need to
   change.
3. To restore the original dashboard, choose **Restore MS Dash 5960**.

### Offline Installer

1. Extract `UIX Lite Installer.zip` and copy the installer folder to the Xbox.
2. Download the optional versioned `.uixupdate` for the release you want and
   put it beside `default.xbe`. Leave the archive intact.
3. For offline 5960 repair or restore, place the optional
   `UIX-Lite-Offline-Retail-5960.uixrestore` beside the updated installer’s
   `default.xbe`. Leave the archive intact.
4. Launch `default.xbe` and choose **Install or Update UIX Lite**. The installer
   verifies the local UIX Lite archive and offers to repair original 5960 files
   if needed. To restore 5960 offline, choose **Restore MS Dash 5960**. That
   option requires only the `.uixrestore` archive.

Restore recreates a missing `C:\xboxdash.xbe` and uses `C:\xb0xdash.xbe` on a recognized alternate dashboard layout. The installer asks before overwriting an unrecognized primary XBE when it cannot identify a supported alternate layout.

The installer checks the current installation first, then shows progress through
release verification, staging, and apply. When upgrading from v0.5 or an early
v0.6 testing build, it imports legacy settings, title names, and custom skins
before returning to the dashboard. A saved skin selection is carried forward
when the new config has no selection. Stock is the fallback.

## Configuration and Use

* You can customize the Main Menu, Launcher Menu, and other settings in-dash by navigating to Settings>UIX Settings.
* When configuring the Main Menu, advanced users can enable Advanced Mode. When this is enabled, selecting a setting will bring up the Xbox onscreen keyboard for custom input instead of using the built-in toggles.
* When configuring the Launcher, you may define both the “Title” for a content type and the relative “Path(s)” to the content for any number (eight is the default) of launcher menu items. The Launcher will scan the relative paths provided on each partition and compile a list of the subdirectories found. The name of these subdirectories should correspond to the name of the title and contain the title's default.xbe. Use a semicolon as a separator when defining multiple relative paths to like content.
* In UIX Settings, you can enable or disable startup update checks and check for updates manually.
* You can fast scroll most menus by pressing Left/Right on the directional pad to PageUp/PageDown.
* To re-launch a recently launched title, simply press the X button while in the Launcher menu to open the Recent Titles menu.
* You can assign a QuickLaunch path to each of the A, B, X, and Y buttons. To active the QuickLaunch feature, while in the Main Menu hold both triggers and press the assigned button.

 NOTE: The Xbox onscreen keyboard does not allow you to enter an empty text string. Therefore, to delete an entry just enter a single "x" and select "DONE".
 
 NOTE: The Xbox onscreen keyboard is limited to 31 characters. So, if you need more characters, just enter as much as you can and select "DONE". Then edit it again and some of the text will be moved into the title bar and you can add more text.
 
## Language Support

* You can add Japanese, German, French, Spanish, Italian, Korean, Chinese, and Portuguese language translations by placing the optional xlate.ini into the ```E:\TDATA\fffe0000\UIXLite\``` folder.

## Skinning Support

* As of UIX Lite v0.4 you are now able to apply custom skins to UIX Lite. Simply replace the skin.xip and xboxdash.xbe with ones from a prebuilt skin or use the tools created by Rocky5, and provided here, such as the [Xboxdash 5960 Colourizer](https://github.com/OfficialTeamUIX/UIX-Lite/tree/main/Tools/Colour%20Patcher) to patch the colors in the xboxdash.xbe or the [UIX Lite Skins Maker](https://github.com/OfficialTeamUIX/UIX-Lite/tree/main/Tools/Xip%20Skin%20maker) to create your own custom skin.
* As of UIX Lite v0.5 the Skin.xip is optional and can be removed if desired.
* UIX Lite v0.6 uses live skins with material settings, textures, backgrounds, and supported meshes. The earlier `skin.xip` tools apply to v0.4 and v0.5. Add your custom skins to the ```E:\TDATA\fffe0000\UIXLite\Skins``` folder and they will be available for selection from Settings > Skins. Each skin has its own folder and a matching `.ini` or `.xbx` settings file.
  You can obtain compatible pre-made skins from the [UIX Skin Collection](https://github.com/OfficialTeamUIX/UIX-Skin-Collection) or create your own.
  
## Launcher Icon Support

* As of UIX Lite v0.4 you can now see the icon of your title as you browse through the list in the Launcher. For this feature to work you must have the Icons.ini located in ```C:\UIX Configs\``` to indicate to UIX Lite the TitleID for each of your titles. The format is ```<FolderName>=<TitleID>``` where ```<FolderName>``` is the name of the directory that contains the title. 

 NOTE: As of Release v0.5, the icon files are no longer required to be inserted into the the default.xip and will be loaded directly from UDATA. 
 NOTE: As of Release v0.6, the Icons.ini is no longer used and the TitleID information will be automatically added to the cache.ini during the refresh action.
 
## Title Caching Support

* As of UIX Lite v0.4 UIX Lite we have implemented title caching, which on first run will scan your partition for titles and add them to a cache. This is done so you don't have to rescan the partitions after every restart. As a consequence, if you add or remove any titles, the cache must be refreshed. This can be done by pressing Y while in the Launcher or by navigating to Setting>UIX Settings>General Settings>Rescan Partitions.

## Example config.ini
```
[default]
MainOrbStyle=Stock
ShowInsignia=false
LauncherOrbIcon=Xbox
UseMainMenuAttract=false
UsetHcScreenSaver=true
UseListUnderlay=false
AutoLaunchMedia=false
MainMenuOnAutoSignIn=true
BackgroundMusic=false
CurrentSkin=Stock

[MainMenu]
MainMenuItems=5
Button1Text=MEMORY
Button1Action=GoToMemory()
Button2Text=MUSIC
Button2Action=GoToMusic()
Button3Text=XONLINE
Button3Action=GoToXOnline()
Button4Text=LAUNCHER
Button4Action=GoToLauncher()
ButtonYXAction=ToggleNoisyCam()
AdvancedMode=false

[LauncherMenu]
MaxLauncherMenuItems=8
Title0=Applications
Path0=Applications;Apps
Title1=Dashboards
Path1=Dashboards
Title2=Games
Path2=Games
Title3=Emulators
Path3=Emulators;Emus
Title4=Homebrew
Path4=Homebrew
Title5=
Path5=
Title6=
Path6=
Title7=
Path7=

[ShowInSettings]
Memory=false
Music=false
XOnline=false
Launcher=false
Configuration=true
Skins=true
FileManager=true
Reboot=true
Shutdown=true

[QuickLaunch]
QuickLaunchA=E:\Dashboards\UnleashX\default.xbe
QuickLaunchB=
QuickLaunchX=
QuickLaunchY=

[Updates]
CheckAtStartup=true

[NTP]
Enabled=true
Server=time.nist.gov
Port=123
Timeout=5000

[FTP]
Enabled=true
User=xbox
Pass=xbox
Port=21
MaxConnections=4
ShowInfoPanel=true

[DiscordRelay]
PresenceEnabled=false
IP=0.0.0.0
Port=1101
```

## Special Thanks
* The original TeamUIX and members of [xboxdash.net](https://web.archive.org/web/20041204190858/http://xboxdash.net)
* The [Xbox-Scene](https://xbox-scene.info) Community
* [Insignia Live](https://insignia.live); Without you guys making an effort to revive Xbox Live, we wouldn't have cared if this dash was compatible.
* The [xemu project](https://github.com/mborgerson/xemu)

# To-Do

* Investigate memory pressure during dashboard level transitions on 64 MB consoles. Trace the active and target levels, the failed allocation size, free RAM, and the bytes reclaimed. Identify which inactive resources can be released safely and preserve a usable menu if a level fails to load.

# Original POC

We successfully got the HDD Loader from tHc Lite (Which is why the POC Video here is called tHc Ultra-Lite) to launch XBE's from within 5960.

[![tHc Ultra Lite POC](http://img.youtube.com/vi/IlFVf--V0Ac/0.jpg)](https://www.youtube.com/watch?v=IlFVf--V0Ac)

## License

The patch source in [Patches](Patches) and the scripts in this repository are licensed under the GNU General Public License v3.0 or later. See [LICENSE](LICENSE).
