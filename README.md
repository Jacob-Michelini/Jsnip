# Jsnip

Jsnip is designed to be an **ultra-lightweight alternative to Windows Snipping Tool**. Press **F1** to capture a region, mark it up in a tab, then copy or save it as JPEG or PNG.

**[Download Jsnip.exe](https://github.com/Jacob-Michelini/Jsnip/releases/latest/download/Jsnip.exe)** · [Release notes and checksum](https://github.com/Jacob-Michelini/Jsnip/releases/latest) · [Windows build and tests](https://github.com/Jacob-Michelini/Jsnip/actions/workflows/windows.yml)

Run **Jsnip.exe** on 64-bit Windows 10 or 11. It starts in the notification area. The entire app fits in one **453.5 KiB** executable with no installer or extra files.

![Jsnip 1.7.1 showing three tabs, the JPEG and PNG switch, and a sample chart marked with the red pen](assets/preview.png)

## Size and resource use

The Jsnip 1.7.1 executable was **82% smaller** than the Windows Snipping Tool executable on the same PC (453.5 KiB vs. 2.49 MiB for Snipping Tool 11.2610.26.0). This comparison covers only the two x64 executable files.

| Jsnip 1.7.1 idle in the tray | Measured on Windows 11 |
| --- | ---: |
| Average RAM used exclusively by Jsnip (private working set) | **28.8 MiB** |
| Average RAM including shared pages (total working set) | 48.9 MiB |
| CPU time recorded over about a minute | 0 ms |

These readings came from one session with the editor hidden, sampled once per second for 60 samples. Windows recorded no increase in process CPU time during that interval. Memory use varies with the size and number of open snips. For example, a 1920 × 1080 snip uses about 7.9 MiB for its pixels alone.

## Take a snip

Press **F1**, drag a rectangle, and release to open a new tab. Jsnip starts one snapshot and accepts the drag while Windows finishes copying the desktop. Moving content may remain visible briefly before the frozen frame appears. A quick release still uses the same snapshot. If Windows cannot exclude the selector from the capture, Jsnip takes the snapshot first. Press **Esc** or right-click to cancel. If the editor is visible, Jsnip hides it before taking the snapshot.

## Mark up and export

- Draw directly on the image. Pick a swatch or use **+** for a custom color. Drag the width slider or scroll anywhere between its two vertical dividers. Each wheel step adjusts the pen by one image pixel, from 1 to 40. The white dot scales with the selected width.
- Choose **JPEG** (90% quality, the default) or lossless **PNG** above Copy and Save. Click either label or the switch. Jsnip remembers the format across tabs and restarts and shows it beside the resolution.
- **Save** (Ctrl+S) and **Copy** (Ctrl+C) both use the selected format at the original resolution. For apps that paste only bitmaps, Jsnip also supplies the matching pixels. The receiving app may re-encode the image.
- The title bar shows the active snip's original pixel dimensions at any zoom. Each tab retains its own pen history and zoom. Switching tabs or pressing F1 preserves previous snips.
- Click the tray icon to reopen the editor. Right-click for **New snip**, **Start with Windows**, and **Exit Jsnip**. Startup is opt-in.
- Closing the editor hides it. Exiting the app or closing an individual tab discards that tab's in-memory image and pen history. Save the image to keep a permanent copy. A copied image can be replaced by the next clipboard operation.

| Shortcut | Action |
| --- | --- |
| F1 | Capture from any app |
| Esc | Cancel a selection or pen stroke, or hide the idle editor |
| Ctrl+C / Ctrl+S | Copy / save |
| Ctrl+Z / Ctrl+Y | Undo / redo |
| Ctrl+Tab / Ctrl+Shift+Tab | Next / previous tab |
| Ctrl+W | Close the current tab |
| Wheel over the image | Zoom in or out |
| Wheel over the width slider or value | Adjust the pen width |
| Wheel over the tab strip | Switch tabs |
| Ctrl+mouse wheel or Ctrl+plus / minus | Zoom with a keyboard modifier |
| Ctrl+0 / Ctrl+1 | Fit / actual pixels |
| Double-click the middle mouse button over the image | Recenter at 100% zoom |
| Space+drag or middle-button drag | Pan a zoomed image |

F1 takes over the usual Help shortcut while Jsnip has it registered. If another program already owns it, use **New snip** from the tray or release the shortcut in that program and choose **Retry F1**.

## Build from source

The application uses C++20, Win32, and GDI+. Exit Jsnip from the tray before replacing its executable.

From PowerShell in this folder, run the following command on an x64 Windows machine without a C++ toolchain.

```powershell
.\build.ps1 -FetchTools
```

The optional switch downloads pinned LLVM-MinGW, CMake, and Ninja releases to `.tools` and verifies their SHA-256 digests. It makes no system-wide installation or permanent PATH change. Subsequent builds use `.\build.ps1`. An installed CMake and Visual Studio C++ toolchain can also build the project without the download switch.

The build runs the automated tests before copying the release executable to the project root. Use `-NoPublish` to build and test while Jsnip is running. The tests check selection borders, PNG, clipboard format, wheel input, and editor rendering without leaving preview files.

To also run the desktop integration test, use `.\build.ps1 -SmokeTest` on an unlocked desktop with F1 free. It briefly opens a test card, the selection overlay, and the real editor. It checks F1 registration, delivers the Windows hotkey message to the test instance, and verifies pen input, cancellation, tab switching, and reopening. It discards captures without updating the clipboard.
