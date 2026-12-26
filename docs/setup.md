# Desktop setup

[Web builder](https://veritr1x.github.io/bunker/) · [Japanese edition](japanese-desktop.md) · [Offline builder](#offline-builder) · [RecompLauncher](#recomplauncher) · [Server ports](#server-ports)

Use the [original APK and master data for your edition](../README.md#how-to-play). The resource dump for both desktop systems is the Android archive. Keep each installation in a separate folder.

Many downloads of the game come in two parts. You can use the whole `.apkm`, `.xapk` or `.apks` file.
If you have two separate files (`base.apk` and one with `arm64_v8a` in its name), choose both at once
in a builder. For RecompLauncher, keep them in one folder and choose either.

## Windows

Save the EXE and PAK together in a writable folder, then start the EXE. Select the Android resource dump and choose **Deploy**.
For details on asset storage and first launch, see [Windows setup](windows-web-builder.md).

If you see a plain **Bunker setup** window with **Choose resource archive**
and **Copy extracted folder**, WebView2 couldn't start. You can still install
the game files and select **Deploy**. The in-game Bunker needs WebView2.
See [Restoring Bunker on Windows](#restoring-bunker-on-windows).

For Proton on Linux or Steam Deck, add the Windows download `NierReincarnation.exe` to Steam
as a non-Steam game and select Proton under **Properties → Compatibility**.
Keep the shortcut pointed at that same EXE after selecting **Deploy**.
See the [Proton gameplay checks](proton.md) for the tested setup and how
to verify keyboard movement in a field or storybook scene.

## Linux

On x86-64 Linux, choose **Linux** in [Bunker's web builder](https://veritr1x.github.io/bunker/)
and select a matching APK and master pair from the [edition table](../README.md#how-to-play). The TAR
includes the game files prepared from those inputs. The example below uses
Global. [JP has its own archive and install folder](japanese-desktop.md#linux).

Save `NieR-Reincarnation-Linux-x86_64.tar` and your resource dump
`resource_dump_android.7z` in your Downloads folder. Open a terminal and run
these commands for the first launch.

```sh
cd "$HOME/Downloads"
tar -xf NieR-Reincarnation-Linux-x86_64.tar
cd "NieR Reincarnation"
./Play.sh
```

The first launch downloads and verifies the runtime. On a Linux desktop,
Bunker opens in a window. Click **Choose** to select the resource archive or
an imported folder containing `assets/revisions`, then **Deploy**.
To launch directly from a terminal, use `./Play.sh --dump "/path/to/archive"`
or `./Play.sh --assets "/path/to/library"`.

To play again, run these two commands.

```sh
cd "$HOME/Downloads/NieR Reincarnation"
./Play.sh
```

For offline setup and system requirements, see [Native Linux setup](linux-web-builder.md).

## Offline builder

Download the [release](https://github.com/veritr1x/reincomp/releases/latest)
that matches your files. Choose `reincomp-builder-<version>.zip` for Global
or `reincomp-builder-jp-<version>.zip` for Japanese.

1. Extract the ZIP and open `reincomp-builder.exe` on Windows or `./reincomp-builder` on Linux.
2. Select your APK and master data in the local browser window.
3. Open the `output` folder. Windows builds have an EXE and PAK. The Linux TAR includes its runtime for offline setup.

The builder checks its own files before use. You can also run it without
opening a window when Edge, Chrome or Chromium is installed.

```sh
./reincomp-builder --apk game.apk --master 20240404193219.bin.e --platform windows --out output
```

Use `--platform linux` for Linux. For two separate APK parts, give `--apk` twice. For [Japanese builds](japanese-desktop.md#offline-builder-and-recomplauncher),
use `--master 20240405123139.bin.e` with the Japanese APK.
Android and iOS use the [web builder](https://veritr1x.github.io/bunker/).

## RecompLauncher

RecompLauncher's **Install** button downloads one installation with both editions.
Each is a game of its own in the Library, with its own saves.

| Game in RecompLauncher | Original 3.7.1 ARM64 APK | Original master data |
| --- | --- | --- |
| NieR Re[in]carnation (Global) | Global | `20240404193219.bin.e` |
| NieR Re[in]carnation (Japanese, JP) | Japanese | `20240405123139.bin.e` |

1. Install Re[in]comp from RecompLauncher. Linux requires the libraries listed in
   [Native Linux setup](linux-web-builder.md).
2. Open the game for the edition you own. In **Easy Setup**, select its APK and master data
   and your Android resource dump (7z or ZIP). Once setup finishes, select **Play**.
3. To play the other edition too, open its game and set it up the same way.
   Both can use the same Android resource dump.

If Easy Setup says the files belong to the other edition, open that edition's game and
select them there. An existing Global installation keeps its files, settings
and saves. Setting up the Japanese edition copies the files it shares with Global
into the installation's `jp` folder: about 600 MB on Windows and 900 MB on Linux.

To install by hand, extract `reincomp-<version>-windows-x64.zip` or
`reincomp-<version>-linux-x64.tar.gz` from the
[release](https://github.com/veritr1x/reincomp/releases/latest) into a writable folder.
Enable developer tools under **Settings → Developers**, choose **Add a build** and
select the folder containing `recomplauncher.json`. A
[Japanese-only archive](japanese-desktop.md#offline-builder-and-recomplauncher) is
published too.

Setup runs locally. RecompLauncher can back up and restore the Bunker save.
Its game settings include frame rate and sound on Windows and window mode on Linux.
On Linux, choose **On launch → Open Bunker** to use the graphical setup window.

## Restoring Bunker on Windows

Select **WebView2 help** in the plain setup window to see the error code.
If the runtime is missing, the player offers to run Microsoft's bundled
Evergreen installer. It downloads WebView2 over the internet after you
agree. Select **Retry** once it finishes, or press **Ctrl+B** again in the
game. On older builds, install the [Evergreen Bootstrapper from Microsoft](https://developer.microsoft.com/microsoft-edge/webview2/#download)
and restart the game. Your game files and save stay in place.

For offline use, close the game and extract **reincomp-webview2-x64.zip**
beside the game's EXE on a local drive. Run **Open Bunker.cmd** to use the
included runtime for this launch. Normal launches try the system runtime
first and can fall back to the adjacent **WebView2** folder.

If setup still looks plain, use
**Export logs** in that window, or close the game and run the following
in PowerShell from the EXE's folder, adjusting the EXE name as needed.

```powershell
& ".\NierReincarnation.exe" -export-logs reincomp-logs.zip
```

On older versions without this option, try opening Bunker once, close the
game and collect `.bunker-player\game\runtime.log` and `.bunker-player\data\game.log`.
For a folder install, look in `game` and `data` beside the EXE. Avoid sharing
`bunker-view.json`, which contains a session token.

## Server ports

The launcher moves the local game, asset and account ports together. Select
an asset port from 8080 to 65535. For example, 11945 uses game port 11868 and
account port 6865. Saved changes apply the next time Lunar Tear starts.

- **Windows and Proton** — Open **Bunker → Options → Modify server**, enter the asset
  port and select **Save**. During play, Ctrl+B opens Bunker. In the native
  setup window used without WebView2, enter the asset port and click **Save ports**.
  To return to port 38080, select **Defaults** (**Restore defaults** in the
  native setup window) and save. The launcher
  stores the choice in `data/launcher.json` inside the player installation.
  If a conflict prevents startup, run `"NierReincarnation.exe" -launcher`
  to open the settings before starting the server.
- **Native Linux** — Open **Bunker → Options → Modify server**. From the terminal,
  run `./Play.sh --server-ports` or `./Play.sh --server-ports 11945`.
  The choice is saved in `.reincomp/server-ports.json` beside `Play.sh`.
  `./Play.sh --server-ports default` restores asset port 8080.
- **RecompLauncher** — Open the game's settings and choose **Server ports →
  Asset port**. This uses the same saved value as the platform launcher.
- **Bunker for Android and iOS** — In the web builder, choose the mobile
  platform, then **03 Build → Experimental :: Port offset**. Enter the asset
  port minus 8080 (3865 for asset port 11945). The generated APK or IPA uses
  that value. Changing ports on an installed mobile copy requires rebuilding
  the package. The Apple-silicon Mac build uses the same IPA.
- **Play on another computer's server** — Open **Bunker → Options → Modify server**,
  choose **Another computer**, enter that computer's name or IP address as the
  **Server host** and select **Save**. **Check** says whether a Bunker server
  answers there on the ports shown, before you save. The launcher then starts
  no server and needs no game files. If the server cannot be reached, the
  launcher opens with the reason. After a change during play, close the game
  and start it again. Choose **This computer** to play on this computer again.
  Nothing is encrypted, so use your own network or a VPN.
- **Serve other devices** — Run `"Nier Reincarnation.exe" -server` or
  `./Play.sh --server`. It serves this installation's save and game files on
  every network this computer is on, at asset port 8080, without starting the
  game, shows this computer's name and address, and runs until it is closed.
  `-server=ADDRESS:PORT` (`--server ADDRESS:PORT`) opens it on one of this
  computer's addresses or another port; either part can be left out. Starting the game on the same computer without the `-server`
  flag will connect to the running server. [Bunker's server guide](https://github.com/veritr1x/bunker/blob/main/docs/REMOTE.md) covers
  the phones and tablets. While it runs, this installation's game files and
  version stay as they are: stop the server before an import or an update.
- **Serve from startup** — Add `-autostart` (`--autostart` on Linux) to that
  command, with the same address, port and server-name options, and run it once.
  The server starts now and each time the computer does, runs without a window
  or a terminal and starts again if it fails. While it runs, an update, an
  import and a second server are refused. To change the options, or after
  moving the folder, stop the server and run the command again.
  - **Windows** — `"Nier Reincarnation.exe" -server -autostart`. The server
    starts each time you sign in to Windows, from your own startup programs,
    without administrator rights. `"Nier Reincarnation.exe" -autostart=off`
    stops the server and ends that. Its logs are in `.bunker-player\data\host`
    (`.bunker-player-jp\data\host`). If the server cannot start when you sign
    in, it tries again a few times and then shows why.
  - **Linux** — `./Play.sh --server --autostart`. The first time, add
    `--dump "/path/to/archive"` to import the game files. This makes a systemd
    service for your user. If it cannot enable linger, run the `sudo` command
    it shows, then the `./Play.sh` command again.
    `./Play.sh --autostart off` stops the server and removes the service.
    `systemctl --user stop reincomp-global-server` stops it until the next start
    of the computer or `systemctl --user start reincomp-global-server`
    (`reincomp-jp-server` for the Japanese edition). Its logs are in
    `.reincomp/host` (`.reincomp-jp/host`).
