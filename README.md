# Jsnip

Jsnip is an ultra-lightweight alternative to Windows Snipping Tool. Keep multiple screenshots open in tabs and mark them up as you go.

**[Download Jsnip.exe](https://github.com/Jacob-Michelini/Jsnip/releases/latest/download/Jsnip.exe)** · Windows 10/11 (x64) · 453.5 KiB · No installation required

![Jsnip with three tabs and a red circle around Friday’s bar on a chart](assets/preview.png)

## Quick start

1. Run **Jsnip.exe**. It stays in the system tray.
2. Press **F1** and drag to capture a region. Each snip opens in a new tab.
3. Choose a pen color and width to mark up the image.
4. Select **JPEG** or **PNG**, then press **Ctrl+C** to copy or **Ctrl+S** to save.

Click the tray icon to reopen the editor. Right-click it to enable **Start with Windows** or quit.

## Shortcuts

| Shortcut | Action |
| --- | --- |
| Esc | Cancel a capture or pen stroke |
| Ctrl+Z / Ctrl+Y | Undo / redo |
| Ctrl+Tab / Ctrl+Shift+Tab | Next / previous tab |
| Ctrl+W | Close tab |
| Mouse wheel over the image | Zoom |
| Space + drag | Pan |
| Ctrl+0 / Ctrl+1 | Fit / actual size |

## Size and resource use

At 453.5 KiB, the Jsnip 1.7.1 executable is **82% smaller** than the 2.49 MiB Windows Snipping Tool executable (v11.2610.26.0).

In a one-minute idle test on Windows 11, Jsnip averaged **28.8 MiB of private RAM** and recorded **0 ms of CPU time**.

## Build from source

Run `.\build.ps1 -FetchTools` in PowerShell to download the tools, build Jsnip, and run the tests. For subsequent builds, run `.\build.ps1`.
