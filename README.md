![rzgc: your PC, on any other computer](docs/pictures/hero.png)

# rzgc

Your PC's desktop on another computer, over your home network or Tailscale. rzgc is a fork of [Moonlight](https://github.com/moonlight-stream/moonlight-qt) made for using a PC remotely, and it works with [Apollo](https://github.com/ClassicOldSong/Apollo), [Sunshine](https://github.com/LizardByte/Sunshine) and [rzgs](https://github.com/RegplayzOg/rzgs).

**[Windows](https://github.com/RegplayzOg/rzgc/releases/latest/download/rzgc-windows-x64.zip)** · **[Arch Linux](#install)** · **[Other Linux](https://github.com/RegplayzOg/rzgc/releases/latest/download/rzgc-linux-x86_64.AppImage)** · **[Android](https://github.com/RegplayzOg/rzgc-m)**

## What is different from Moonlight

<table>
<tr>
<td width="50%" valign="top"><img src="docs/pictures/stream.png" alt="A PC game on a laptop"><br><b>One click to your desktop</b><br>Clicking a PC opens its desktop. There is no list of apps in between.</td>
<td width="50%" valign="top"><img src="docs/pictures/route.png" alt="The menu with Auto, Home, Tailscale and Internet"><br><b>Home and Tailscale without pairing twice</b><br>rzgc keeps every address of a PC and uses the best one. You can also pick one yourself.</td>
</tr>
<tr>
<td width="50%" valign="top"><img src="docs/pictures/reconnecting.png" alt="The reconnecting screen"><br><b>It reconnects by itself</b><br>When the network drops, rzgc waits for the PC to answer on any address it knows and brings the stream back.</td>
<td width="50%" valign="top"><img src="docs/pictures/settings.png" alt="The settings page"><br><b>Settings in plain words</b><br>The settings say what they do, so you know what to pick.</td>
</tr>
</table>

## Your PC's files

Click **Files** on a PC to see its folders and drives.

![The Files page with folders, drives and recently opened files](docs/pictures/files.png)

<table>
<tr>
<td width="50%" valign="top"><img src="docs/pictures/player.png" alt="The video player"><br><b>Videos and music play right away</b><br>They play inside rzgc without downloading them first, and you can jump to any part. Subtitles next to the video are picked up.</td>
<td width="50%" valign="top"><img src="docs/pictures/files-list.png" alt="A folder of videos with small pictures"><br><b>Download, send and tidy up</b><br>Download files and whole folders, or drag files into the window to send them to the PC. You can also search, rename, copy, move and delete.</td>
</tr>
</table>

Pictures and text open inside rzgc too. Other files, like a PDF, open in the program your computer uses for them. A download that was cut off goes on where it stopped, also after you closed the app. While you stream, downloads slow down so the picture stays smooth.

This needs [rzgs](https://github.com/RegplayzOg/rzgs) on a Windows PC, with files allowed for this device.

## USB sticks and phones

On a Linux laptop, click **USB** on a PC and pick a USB stick, a USB disk or a phone that is plugged into the laptop. Windows on the PC then sees it as if it was plugged in there, until you click **Give back**. While you stream, press **Ctrl+Alt+Shift+U** to do the same without leaving the stream.

![The USB page with a stick on the PC, and a disk and a phone still on the laptop](docs/pictures/usb.png)

Only the devices you pick go to the PC. Keyboards, mice and the disk your laptop runs from are never offered. A phone has to be set to file transfer first, and it charges from the laptop all the time.

This needs [rzgs](https://github.com/RegplayzOg/rzgs) on a Windows PC, with "Plug its USB devices into this PC" turned on for this device. The first time, press **Allow** on that page. It adds a small rule to your laptop that lets the apps you run use USB sticks, USB disks and phones directly.

USB is made for short cables, so it gets slow over a long distance. Use it at home, and use **Files** for big files when you are far away.

## Also in rzgc

**Shared clipboard.** Text you copy on one computer can be pasted on the other. This needs rzgs or Apollo on the PC, with copied text allowed for this device.

**A simple black and gray look.** Each PC has a small mark: filled when it is ready, a light ring when it is not paired yet and a dark ring when it is off.

![The list of computers](docs/pictures/home.png)

<sub>The game in the pictures is [Carbon Agency](https://github.com/RegplayzOg/carbon-agency), a PS1-style horror game I made. The pictures are put together from the app's own screens, with sample names.</sub>

## Install

**Windows:** download `rzgc-windows-x64.zip` from the [latest release](https://github.com/RegplayzOg/rzgc/releases/latest), unpack it and open `rzgc.exe`.

**Arch Linux:**

```
curl -fsSL https://raw.githubusercontent.com/RegplayzOg/rzgc/main/install.sh | bash
```

Run the same command again to update.

**Other Linux:** download `rzgc-linux-x86_64.AppImage` from the [latest release](https://github.com/RegplayzOg/rzgc/releases/latest), allow it to run and open it.

If Moonlight is already set up on the computer, rzgc uses the same settings and paired PCs, so you don't pair again. The Flatpak and Snap versions of Moonlight keep their settings somewhere else, and those are not picked up.

## Building

### Windows Build Requirements
* Qt 6.11 SDK or later (earlier versions may work but are not officially supported)
* [Visual Studio 2026](https://visualstudio.microsoft.com/downloads/) (Community edition is fine)
* Select **MSVC** option during Qt installation. MinGW is not supported.
* Select **Qt Multimedia** and **Qt Image Formats** too. Without Qt Multimedia the app still builds, and videos open in your default program. Use Qt 6.11 for the video player: Qt 6.12 comes with FFmpeg files that have the same names as the ones rzgc uses, so `build-arch.bat` leaves the player out.
* [7-Zip](https://www.7-zip.org/) (only if building installers for non-development PCs)
* Graphics Tools (only if running debug builds)
  * Install "Graphics Tools" in the Optional Features page of the Windows Settings app.
  * Alternatively, run `dism /online /add-capability /capabilityname:Tools.Graphics.DirectX~~~~0.0.1.0` and reboot.

### macOS Build Requirements
* Qt 6.11 SDK or later (earlier versions may work but are not officially supported)
* Xcode 15 or later (earlier versions may work but are not officially supported)
* [create-dmg](https://github.com/sindresorhus/create-dmg) (only if building DMGs for use on non-development Macs)

### Linux/Unix Build Requirements
* Qt 6 is recommended, but Qt 5.12 or later is also supported (replace `qmake6` with `qmake` when using Qt 5).
* GCC or Clang
* FFmpeg 4.0 or later
* Install the required packages:
  * Debian/Ubuntu:
    * Base Requirements: `libegl1-mesa-dev libgl1-mesa-dev libopus-dev libsdl2-dev libsdl2-ttf-dev libssl-dev libavcodec-dev libavformat-dev libswscale-dev libva-dev libvdpau-dev libxkbcommon-dev wayland-protocols libdrm-dev libexpat1-dev`
    * Qt 6 (Recommended): `qt6-base-dev qt6-declarative-dev libqt6svg6-dev qt6-wayland qml6-module-qtquick-controls qml6-module-qtquick-templates qml6-module-qtquick-layouts qml6-module-qtqml-workerscript qml6-module-qtquick-window qml6-module-qtquick`
    * Video and music player (Qt 6 only, optional): `qt6-multimedia-dev qml6-module-qtmultimedia qml6-module-qtquick-dialogs qt6-image-formats-plugins gstreamer1.0-plugins-good gstreamer1.0-libav`
    * Qt 5: `qtbase5-dev qt5-qmake qtdeclarative5-dev qtquickcontrols2-5-dev qml-module-qtquick-controls2 qml-module-qtquick-layouts qml-module-qtquick-window2 qml-module-qtquick2 qtwayland5`
  * RedHat/Fedora (RPM Fusion repo required):
    * Base Requirements: `openssl-devel SDL2-devel SDL2_ttf-devel ffmpeg-devel libva-devel libvdpau-devel opus-devel pulseaudio-libs-devel alsa-lib-devel libdrm-devel expat-devel`
    * Qt 6 (Recommended): `qt6-qtsvg-devel qt6-qtdeclarative-devel`
    * Video and music player (Qt 6 only, optional): `qt6-qtmultimedia-devel qt6-qtimageformats`
    * Qt 5: `qt5-qtsvg-devel qt5-qtquickcontrols2-devel`
* Building the Vulkan renderer requires a `libplacebo-dev`/`libplacebo-devel` version of at least v7.349.0 and FFmpeg 6.1 or later.

* The file browser needs Qt 6.2 or later and is left out with older versions. Add `CONFIG+=disable-files` to the `qmake6` command to build without it, or `CONFIG+=disable-player` to build without the video and music player.

### Build Setup Steps
1. Install the latest Qt SDK (and optionally, the Qt Creator IDE) from https://www.qt.io/download
    * You can install Qt via Homebrew on macOS, but you will need to use `brew install qt --with-debug` to be able to create debug builds of Moonlight.
    * You may also use your Linux distro's package manager for the Qt SDK as long as the packages are Qt 5.12 or later.
    * This step is not required for building on Steam Link, because the Steam Link SDK includes Qt 5.14.
2. Download submodules and dependencies
    * Run `git submodule update --init --recursive` from within `moonlight-qt/`.
    * On Windows and macOS, you must also run `setup-deps.ps1` (Windows) or `setup-deps.py` (macOS).
    * Perform these steps each time you pull new changes from the Git repository.
3. Open the project in Qt Creator or build from qmake on the command line.
    * To build a binary for use on non-development machines, use the scripts in the `scripts` folder.
        * For Windows builds, use `scripts\build-arch.bat` and `scripts\generate-bundle.bat`. Execute these scripts from the root of the repository within a Qt command prompt. Ensure  7-Zip binary directory is on your `%PATH%`.
        * For macOS builds, use `scripts/generate-dmg.sh`. Execute this script from the root of the repository and ensure Qt's `bin` folder is in your `$PATH`.
        * For Steam Link builds, run `scripts/build-steamlink-app.sh` from the root of the repository.
    * To build from the command line for development use on macOS or Linux, run `qmake6 moonlight-qt.pro` then `make debug` or `make release`.
        * The final binary will be placed in `app/moonlight`.
    * To create an embedded build for a single-purpose device, use `qmake6 "CONFIG+=embedded" moonlight-qt.pro` and build normally.
        * This build will lack windowed mode, Discord/Help links, and other features that don't make sense on an embedded device.
        * For platforms with poor GPU performance, add `"CONFIG+=gpuslow"` to prefer direct KMSDRM rendering over GL/Vulkan renderers. Direct KMSDRM rendering can use dedicated YUV/RGB conversion and scaling hardware rather than slower GPU shaders for these operations.

## Credits and license

rzgc is built on [Moonlight PC](https://github.com/moonlight-stream/moonlight-qt) by the Moonlight Game Streaming Project and is not affiliated with it. Like Moonlight, it is free software under the [GNU General Public License v3](LICENSE).
