[Support and Safe Mode · 0.18.6 beta](ASSISTANCE-WINDOWS.md)

# Daytona Reborn 0.18.6 beta for Windows

Close the game and back up your profile before updating. From the [Windows release](https://github.com/yodo113/Daytona-Reborn-Beta/releases/tag/v0.18.6-beta), choose **Setup** for a first installation or **Update** for versions 0.15 through 0.18.5. Update looks for your existing ROM and asks for the install folder if needed. The new version uses the same player profile and keeps your added music. Your Dreamcast disc is reused too if it is still in the same place. Keep the previous installation until you have checked your saves and controls.

Use the same version on all PCs for online play. Glass reflections are optional in Enhancements on Direct3D 12 and off by default.

## Windows · Experimental panoramic window

For local controller assignments, see the [0.18.6 testing guide](BETA-0.18.6.md). The following panoramic mode is for one driver.

1. In Windows, select **Extend these displays** and arrange the screens from left to right. The window must fit on a continuous desktop area. Screen sizes can differ.
2. Open **Settings → Picture and HUD → Display**, uncheck **Fullscreen** and enable **Borderless window** to remove the frame while staying on the extended desktop.
3. **Window size** also sets the aspect ratio. Choose **4K** (3840 × 2160, 16:9), **2 × 4K** (7680 × 2160, 32:9) or **3 × 4K** (11520 × 2160, 48:9). If a size does not fit, pick a smaller one or resize the standard window with the frame visible.
4. Use Direct3D 12 hardware rendering and native resolution to render at window resolution. These presets leave HDR and the renderer unchanged.

**Ctrl + F11** toggles the frame in windowed mode. Hold **Shift** and drag to move the borderless window. **F11** toggles fullscreen. **Ctrl + Shift + F11** leaves fullscreen, restores a smaller framed window on the primary display and resets the aspect ratio to automatic.

The frame choice and size preset are saved. Launching in windowed mode after a screen has been disconnected restores a standard window if the preset no longer fits. Manual positions and sizes are not saved. This is one flat panorama for one driver. Angled side views and adjustable FOV are separate projects.

## Import cars

Open **Cars** on the home screen. Select **Saturn**, **Saturn CCE** or **Dreamcast**, then **Choose disc** and select your own image. All cars from that edition appear together. See the [beta guide](BETA-0.18.6.md) for tested formats and regions. Track selection is independent. If the import fails, keep the original file and check **garage-import.log**.

## Choose three or eight tracks

Use your own **Daytona USA arcade Revision A, 1994** (daytona.zip or daytona.7z). The Deluxe set daytona93 is incompatible. Renaming the archive will not convert its contents.

Choose **No** for the three original tracks. Choose **Yes** for five more tracks in **single-player daytime races**. Supply your own **Daytona USA Dreamcast USA MK-51037 V1.004** image with high-density Track 3. Import needs Python 3.12 or later. Keep the source available during setup and for future updates.

- **ZIP**. Include one CUE sheet and the corresponding track files together. If in doubt, extract the archive and select the CUE.
- **7z**. Keep `Daytona USA (USA).cue` and `Daytona USA (USA) (Track 3).bin` at the archive root.
- **CUE**. Keep its raw MODE1/2352 Track 3 beside the sheet.
- **CHD**. Select the disc image directly.

## Add tracks after setup

1. In **Settings → Game**, check your arcade ROM. Under **Dreamcast tracks**, click **Choose a Dreamcast disc…** and select your US disc image in one of the formats above.
2. Click **Add all 5 Dreamcast tracks**. Keep the disc available. The first import downloads missing tools and builds the eight-track game in a temporary folder. Allow several minutes, an internet connection and spare disk space. Follow progress in `dreamcast-import.log` next to the game.
3. When prompted, exit Daytona and wait for confirmation before opening it again. The game backs up the original executable as `daytona-arcade-backup.exe`. Your arcade ROM and profile stay in place.
4. On relaunch, look for **5/5** and use **Verify tracks** to check the files. Choose a daytime solo race. If import fails, keep your files and check the log before trying again.

After installation, open **Daytona Reborn 0.18.6** and use the track selector below **Play**. See the [local playlist guide](race-music.md) for music controls.

[New features and local multiplayer](PROCHAINE-MISE-A-JOUR-WINDOWS.md)

## Install the Windows beta

Daytona Arcade Native runs *Daytona USA* (Sega Model 2, Revision A, 1994)
as native code on Windows. It builds on alphanu1's
[daytona-arcade-recomp](https://github.com/alphanu1/daytona-arcade-recomp).

You need 64-bit Windows 10 or 11, an internet connection for first-time setup
and free disk space for the C++ tools and the build. A Direct3D 12 graphics card is recommended for
the visual enhancements. You also need your own Revision A ROM set. The
project does not include ROMs or a prebuilt game.

## Prerequisites for first-time setup on 64-bit Windows

Have your own *Daytona USA* Revision A ROM archive and an internet connection ready, and allow time for the first installation. Daytona Reborn builds the game on your PC. Open the installer and select your ROM. Setup uses **WinGet** to download missing tools. If Windows cannot find WinGet, install or update Microsoft App Installer, then resume setup. [Get WinGet from Microsoft](https://aka.ms/getwinget)

Setup checks for **Git, CMake, Ninja and Python 3**, then for the **Visual Studio 2022 C++ Build Tools**, including **Clang and the Windows SDK**. The Build Tools provide the compiler without requiring the full Visual Studio IDE. On a clean PC, the SDK installs its components one at a time, which can take a while. Keep the setup window open. Setup reuses tools it already detects.

Setup is faster since 0.18: on our test PC (Core i5-14500, tools already installed) it went from 11 min 23 s to 3 min 49 s, or 5 min 37 s with the Dreamcast tracks. The window shows the current step. A clean Windows system also has to install the tools, which can take hours: our test, made with an earlier version, took about four hours. Once setup creates the shortcut, open **Daytona Reborn 0.18.6** from the desktop.

Since 0.16.4, the setup window prints a line every minute while the Build Tools install, so you can see it is still working. Do not close it. If the install was cut short (window closed, PC shut down, internet lost), run Setup again: it resumes the unfinished Build Tools install. If Windows Installer is still busy from the interrupted install, Setup asks you to restart Windows and then resumes by itself after the restart.

## Updating from beta 0.13 or 0.14

Version 0.13 does not check for new releases. To move to the next beta on Windows, open the [official beta releases](https://github.com/yodo113/Daytona-Reborn-Beta/releases). Check the version number at the top of the release and expand **Assets**. Download **Daytona-Reborn-Setup-x64.exe**.

Close the game before running the installer. Keep your current installation, profile and personal *Daytona USA* Revision A ROM archive. If the installer asks for your ROM, select that archive. When setup finishes, launch the game from the shortcut shown by the installer and check your language, settings and saved progress.

## Cherry blossom avenue on Expert

Enable **3D scenery** in graphics settings, exit the game and launch it again. Sun shadows use Direct3D 12 and a ray tracing-capable GPU. A few petals can still appear on the rear window during a skid.

## In-game colour on GeForce RTX

Enable the overlay and game filters in the NVIDIA app. During a race, press **Alt + Z → Game Filters** or **Alt + F3**, choose a profile and select **RTX Dynamic Vibrance** if listed. Adjust the intensity to taste. The switch inside Daytona is greyed out in this beta. The game has a separate setting for native HDR10.

## If version 0.13 stopped after you selected your ROM

If `setup.log` says `Install App Installer from the Microsoft Store to install Git.Git`, Windows could not find WinGet when setup tried to install Git. Install or update **App Installer** from the Microsoft Store. Open a new PowerShell window and run `winget --version` to check that it prints a version number. [Microsoft’s WinGet guide](https://learn.microsoft.com/en-us/windows/package-manager/winget/)

To finish installing **0.13** and get its desktop shortcut, reopen its installer executable and select your ROM again. That executable creates the shortcut after the build succeeds.

## Windows installer

Download **Daytona-Reborn-Setup-x64.exe** from the GitHub release assets. Run it and select your own Revision A archive. The installer downloads missing build tools and builds the game on your PC. Leave the setup window open. When it finishes, use the desktop shortcut named by the installer. The following instructions cover building the same version manually.

## Install and build

1. If Git is missing, run `winget install --id Git.Git --exact --source winget` in PowerShell and open
   a new PowerShell window.
2. Download this beta.

       git clone https://github.com/yodo113/Daytona-Reborn-Beta.git
       cd Daytona-Reborn-Beta

3. Create the `roms` folder and copy your Revision A ROM set into it as
   `daytona.zip` or `daytona.7z`. The archive must contain
   `epr-16722a.12`, `epr-16723a.13`, `epr-16724a.6` and
   `epr-16725a.7`.

       New-Item -ItemType Directory -Path roms -Force
       Copy-Item C:\path\to\daytona.zip roms\daytona.zip

4. Run the setup script from the project folder.

       .\setup.cmd

   (or double-click `setup.cmd`: it gets past the Windows block on PowerShell
   scripts, and writes the full log to `setup.log`.)

   First-time setup can take half an hour or longer. Windows can request
   permission to install missing build tools. When setup prints `== Done`,
   run the command shown there. With the Visual Studio generator, it is
   typically `.\build-daytona\Release\daytona.exe`.

## Choose your settings

- Open **Settings**, then use **Langue / Language** at the top.
- Open **Settings**, then **Display** to select **Picture format**.
  **Arcade 4:3** uses the original proportions. **Automatic** follows the
  window. You can also choose 16:10, 16:9 or 21:9.
- For experimental 120 frames/s smoothing, select the Hardware renderer
  and the Double buffer draw mode, enable smoothing, then restart the game.

- New profiles use the **Cabinet** colour preset (gamma 2.4).
- To try **Sun shadows (experimental ray tracing)**, enable them in
  **Settings**, **Display** and restart. Direct3D 12 with DXR 1.1 is
  required. Sky light is optional. The game checks the GPU and driver for DXR support. You can leave NVIDIA developer mode off.
- Music selection is under **Audio**. See the
  [release notes](NOTES-BETA-EN.md#local-music-files) for the filenames
  used by Saturn / Windows and Dreamcast.

[Release notes](NOTES-BETA-EN.md) · [Guide français](INSTALLATION-FR.md)
