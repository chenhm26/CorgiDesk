<img src="assets/icon.svg" width="80" align="right" alt="CorgiDesk icon">

# CorgiDesk

[简体中文](README.md) · [Privacy](PRIVACY.en.md) · [Security](SECURITY.md) · [Verify downloads](SIGNING.md) · [Changelog](CHANGELOG.md) · [Branding](BRANDING.md) · Windows x64 · v0.11.0-beta.2 · GPL-2.0-or-later

<details><summary>Planned download links, available only after publication</summary>

**[Download the portable Windows x64 app](https://github.com/chenhm26/CorgiDesk/releases/download/v0.11.0-beta.2/CorgiDesk-v0.11.0-beta.2-windows-x64.zip)** · [Offline source](https://github.com/chenhm26/CorgiDesk/releases/download/v0.11.0-beta.2/CorgiDesk-v0.11.0-beta.2-source.zip) · [Release notes and files](https://github.com/chenhm26/CorgiDesk/releases/tag/v0.11.0-beta.2) · [Report an issue](https://github.com/chenhm26/CorgiDesk/issues)

</details>

**First time?** Follow the [illustrated Mac setup guide](MAC_SETUP.en.md) or click **Setup guide** on the connection screen for offline instructions.

**Local development preview.** This build is unpublished. Extract the portable ZIP and run `CorgiDesk.exe`. The checksum file is unsigned and the EXE has no Windows Authenticode signature.

**Control your Mac from Windows using the Screen Sharing service built into macOS.** Sign in with your Mac account to share the clipboard, transfer files and switch displays. CorgiDesk requires the native Apple RFB 3.889 extensions.

The whole Mac desktop fits in the window when you connect. Switch to one-to-one pixels to read small text or zoom around the pointer without changing the Mac's resolution.

<img src="docs/connect.en.png" width="760" alt="CorgiDesk connection window">

## Connect to a Mac

On your Mac, open System Settings → General → Sharing, enable [Screen Sharing](https://support.apple.com/guide/mac-help/mh11848/mac) and allow the Mac account you plan to use.

1. Extract the Windows package and run `CorgiDesk.exe` on a recent x64 Windows 10 or 11 installation.
2. Enter a hostname, IP address or endpoint such as `mac-mini.local`, `192.168.1.20:5900` or `[::1]:5901`. The default TCP port is 5900.
3. Enter your Mac short name and login password on the left. Choose a display profile and session options on the right. Use **Low bandwidth** on a slow network or **View only** to prevent remote input. Click **Connect to Mac**. While waiting, click **Cancel connection** or press Esc.
4. Press **F8** to fit the window, **F9** for original pixels, **F10** to toggle view only and **F11** to toggle full screen. Esc leaves full screen. Ctrl + wheel zooms between 5% and 400%. Hold the middle button and drag to pan an oversized desktop. Left Ctrl sends Command by default.

**Use a trusted LAN or VPN and connect only to Macs you are authorized to use.** Check the address before signing in. CorgiDesk cannot verify the Mac’s identity. The protocol negotiates desktop encryption after account sign-in. If encryption is unavailable or negotiation fails, the viewer disconnects before starting the desktop.

<img src="docs/toolbar.en.png" width="100%" alt="Viewer toolbar with encryption status, zoom, Mac, Transfer, Clipboard, View only, Full screen and Disconnect">

Drag the host address to move the window or double-click it to maximize and restore. Hover over it for the full address, resolution, frame rate, bandwidth and encoding. **Disconnect** returns to the login form. The window close button exits CorgiDesk.

Use **Mac** for picture quality, displays or audio. Use **Transfer** for images and files. In narrow windows, hover over each icon to see its name and shortcut.

## Connection progress and recovery

- Click **Check target** to review the full address, port, account and permissions. Long entries open this review before sign-in. Follow five steps from lookup to the first usable desktop. Input is enabled once the picture is ready.
- Click **Encrypted** or **Connection details** after a failure to see timings and error categories. **Copy summary** replaces your Windows clipboard with the preview text. It excludes addresses, accounts and desktop contents.
- After 5 seconds without data, Standard mode requests one pixel over the existing connection. Input pauses after 3 seconds without a reply. It resumes only after a full refresh. The viewer disconnects if recovery takes 15 seconds from the request. High Performance has separate timeouts.
- Input during a pause is discarded. Check earlier actions and incomplete files before retrying. To reconnect, enter your password again and choose sharing permissions. The window keeps view-only restrictions and tries to restore the display settings for the same destination.
- On a Mac that supports remote scaling, use **Mac → Low bandwidth** to reduce traffic temporarily. Small text may look softer. Choose **Restore native clarity** to remove the limit.

The Mac input method is the default. In Standard mode, choose **Mac → Windows IME (preview)** to send committed characters as keystrokes with clipboard sharing off. The candidate list follows the last click in the desktop. The exact Mac text caret is unavailable. Press F10 while composing to cancel and enter view-only mode. The option resets on disconnect.

Some Mac apps ignore emoji sent as keystrokes. Check the document first. If the character is missing, choose **Mac → Emoji and Symbols** and select it on the Mac. This sends Control + Command + Space and requires control access. Only when the Mac reports Unicode Hex Input as the active layout does the viewer try Option with hexadecimal digits for supplementary characters. Results vary by app and input source. The viewer leaves the Mac keyboard settings unchanged.

## Appearance and feedback

Hover over the connection screen icons for their names and current states. From left to right, they are About, motion, chimes, privacy, language and theme. [About](docs/about.en.png) shows the version and source package details. Select **Licenses** for the full license texts. They are available offline even when you run the EXE by itself.

- **Theme and motion** follow Windows by default. Click the sun or moon on either toolbar to switch between light and dark. The Mac desktop keeps its original colors. [Dark connection screen](docs/connect.dark.en.png) · [Dark toolbar](docs/toolbar.dark.en.png)
- **The language button shows the language you can switch to.** Click **中** for Simplified Chinese or **EN** for English. Hover for the full name.
- Click the **play or pause icon** to toggle interface motion. With motion on, icons lift on hover, shrink when pressed and spring back on release. Blue backgrounds indicate that motion or chimes are on. [Preview the animation](docs/icons.gif)
- **Chimes** are on by default. Two rising notes signal the first frame. Two falling notes signal a return to the connection screen. Click the speaker on the connection screen or use **Mac → Connection chimes** during a session. **Mute Mac audio** controls remote playback independently.
- Click the **shield** for privacy. Theme, motion and chime preferences persist on this PC. Right-click the theme or motion icon to restore the Windows setting. On the connection screen, Tab to the icon and press Shift + F10 for the same menu.

## Reconnecting and privacy

You can connect without saving any history. **CorgiDesk never saves passwords or uploads connection history to the developer.** Click the shield on the connection screen to read the [full notice](PRIVACY.en.md) offline. Scroll, select or copy the text and press Esc to close. [Preview the dialog](docs/privacy.en.png).

| Your choice | Once the desktop appears |
| --- | --- |
| Both options off | The connection stays out of history |
| Remember address | The address and port are saved. Enter your username and password next time |
| Also remember username | The username is saved with the address. Enter only your password next time |

Click **Recent** or press Down in the address field. The list opens on the right, leaving the form visible and masking any revealed password. Click a row or use Up/Down and Enter to select a Mac. Press Esc or click **Back to settings** to close the list. Changing the address clears the password and fills in the matching username if saved. Selecting a Mac waits for you to connect.

On startup, CorgiDesk fills in the most recent saved Mac. Hostnames, IPs and different ports count separately. Windows DPAPI encrypts the address, optional username and last successful connection time for the current Windows user in `%LOCALAPPDATA%\CorgiDesk\history.txt`. Avoid saving entries on a shared Windows account.

- The list holds up to 10 entries. Entries unused for 90 days are removed on the next startup, opening of Recent or history update. Failed logins and browsing the list do not extend retention.
- Uncheck **Remember username** to delete just the saved name or **Remember address** to delete the whole entry immediately. No reconnection is needed. The current form stays usable for this login.
- Use **Remove** or Delete to remove one entry, or confirm **Clear all** to empty the list. Clear history before removing the portable app.

[Recent connections shown in Chinese](docs/history.png)

## Share text with a Mac

**Clipboard sharing is off by default.** In the viewer toolbar, choose **Clipboard → Share the Mac clipboard → Apply**. Uncheck the box and apply to turn it off again. You can also enable sharing at sign-in. Sharing resets to off on disconnect. If the Mac does not offer its native clipboard, the option is disabled.

Sharing requires an encrypted session and pauses in View only mode. Text shortcuts transfer up to 64 KiB of plain text per action, including Unicode and line breaks. Use **Transfer** for images. Files also support drag and drop and Left Ctrl+V. CorgiDesk does not monitor the Windows clipboard in the background.

Leave Command mapping and clipboard shortcuts enabled. Copy on Windows, then press **Left Ctrl+V** in the viewer. Native mode reads back the text and pastes only if it matches. Switching focus or clicking elsewhere during the transfer cancels automatic paste. To copy back, select text on the Mac, press **Left Ctrl+C** and wait for **Text copied to Windows** before pasting locally.

**F6** fetches remote text. **F7** sends Windows text without pasting. The copy shortcut waits 250 ms before requesting the Mac clipboard. A slow application or an empty selection may leave old text there. Retry with F6 once the Mac finishes copying. Newer Windows clipboard content is preserved if it changes during a fetch.

Native text shortcuts extract plain text from a Mac pasteboard archive. The entire archive, including extra formats, must fit within 4 MiB both before and after compression. For larger selections, copy as plain text or split the content.

[Clipboard settings shown in Chinese](docs/clipboard.png)

## Images and files

Use **Transfer ▾** on an encrypted session with Mac native clipboard enabled and View only off. Exit full screen with Esc to see the toolbar. Availability depends on the capabilities announced by the Mac.

- Copy a picture on either computer, choose the direction in the menu, then paste in the destination app. Windows sends PNG and accepts PNG, TIFF or JPEG as opaque bitmaps. Limits are 12 MiB per image, 16 million pixels and a 16 MiB archive.
- **Windows → Mac**. Copy a mix of files and folders in Explorer and press **Left Ctrl+V** in the viewer, or drag them into the viewer. The shortcut requires Command mapping and clipboard shortcuts. You can also select files or folders from **Transfer**. Check the counts, size, hidden items and destination after scanning, then click **Send**.
- **Choose a Mac destination**. Click **Downloads**, **Desktop**, **Documents** or **Pictures**, or edit the path. Left Ctrl+V cannot reliably identify the current Finder folder. It suggests `~/Downloads`.
- **Choose another folder**. Click **Choose in Finder…**, single-click one folder in Finder, then click **Use selection** at the bottom of the viewer. Review the path and click **Send** to start uploading. **Back** or Esc restores your previous path and file list. The Mac may rename duplicates.
- **Already selected a folder in Finder?** After copying items in Windows, you can also use **Transfer → Send copied items to selected Finder folder**. Both Finder selection actions use Option + Command + C to copy the path, replacing the Mac clipboard. Check that the selected item is a folder. Subsequent pastes do not reuse that selection.
- **Mac → Windows**. Select files and folders together in Finder and press **Left Ctrl+C**. Keep the viewer focused and the selection unchanged until the transfer starts. Wait for **Files ready**, then press **Ctrl+V** in Explorer. The entire selection is cached locally. Keep CorgiDesk open and avoid copying anything else until the paste finishes.
- **If you get text or the icons are too large**, select the items and choose **Transfer → Copy files and folders from Finder**. Check all paths before clicking **Receive**. This action and recovering missing paths from names and icons send Option + Command + C. This replaces the Mac clipboard with paths. Copying plain text never starts a download.
- **Save directly**. Copy items in Finder and choose **Transfer → Save items copied in Finder**. Choose a new name for one file or folder, or confirm a batch and choose one parent directory. If addresses are missing, copy the paths with Option + Command + C first. Each completed top-level item is renamed into place without overwriting existing items.
- **Progress and cancellation**. Each folder travels as one tree, including empty files and directories. Click **Cancel** or **Transfer → Cancel transfer** to stop the batch. Errors, view-only mode, disabling sharing, disconnects and three minutes without progress also stop the queue. Completed direct saves remain. An interrupted upload can leave partial items on the Mac.
- **Limits**. Use local Windows drives. Select up to 256 top-level items, each file under 4 GiB. Each outgoing batch or incoming tree allows up to 100,000 entries and 128 levels below the root, subject to system path, manifest size and disk limits. Hidden files are included. Links, reparse points, Mac resource forks and incompatible names stop the transfer. Permissions and extended attributes are not preserved. Dragging out of the Mac is unsupported.

## Performance

Select a display profile with the mouse or press Tab to focus the group and use the left and right arrows. The selected profile shows a quality hint, or the virtual display resolution in High Performance mode.

The toolbar keeps the encryption status visible in narrow windows. Widen the window to see the full session statistics.

Apple Standard mode uses the existing TCP connection, including TCP relays such as NPS. The Mac needs no additional software. Available features depend on its Screen Sharing service.

| Profile | Display preference |
| --- | --- |
| Balanced | Apple DCT at the original framebuffer size |
| Low bandwidth | Apple DCT with adaptive server-side scaling on a supported single display |
| Local network | Lossless Apple Zlib at full size |

For a 1920 × 1080 Mac, Low bandwidth initially requests 1280 × 720. Sustained slow transfers can trigger 960 × 540 and then 800 × 450. Recovery is gradual. The Mac confirms the effective size before the viewer changes pointer mapping. The Mac's own display settings stay unchanged. Choose **Mac ▾ → Native resolution** for small text. The same menu switches quality, limits the longest edge to 1280, 960 or 800 pixels and selects a display or all screens. F8 and F9 change only local zoom.

The toolbar shows transmitted size, encryption status, presented frames per second, received megabits per second, encoding and rendering backend. An idle screen may show 0 fps. CorgiDesk pauses automatic updates while minimized on supported Macs. Precision scrolling supports horizontal and fractional wheel movement. Alt maps to Option.

CorgiDesk handles the connection through WinSock and renders with Direct2D, using the GPU when available.

### High Performance preview

Keep Standard mode and Low bandwidth on a 5 Mbps TCP relay. High Performance needs two-way UDP in addition to TCP. Test over a trusted LAN or routed VPN. See [Apple’s requirements](https://support.apple.com/guide/remote-desktop/apdf8e09f5a9/mac) for Apple silicon, macOS 14 or later and UDP ports 5900–5902. CorgiDesk is an independent Windows implementation using the negotiated audio and video ports.

Turn on **High Performance** before connecting. CorgiDesk requests a single 30 Hz virtual display at 1280 × 720, 1600 × 900 or 1920 × 1080 for Low bandwidth, Balanced and Local network respectively. The physical Mac display may go blank during the session. Windows Media Foundation decodes H.264, including streams with B frames. The viewer also offers HEVC if a sample in the Mac's 4:4:4 format decodes locally. Ordinary HEVC playback alone does not ensure compatibility. No codec purchase is required. Hover over the address to check the negotiated codec.

The local [WebView2 Runtime](https://developer.microsoft.com/microsoft-edge/webview2/) decodes AAC-ELD in the background. You do not need to open a browser or install a Mac helper. After a decoding error, the app tries to restore audio up to three times in a row. The desktop remains usable if the runtime is missing or audio is unavailable. Mute local playback in **Mac ▾** without affecting connection chimes.

A missing video decoder, a refusal or a 12-second first frame timeout ends the attempt. Uncheck High Performance to reconnect in Standard mode. No automatic password retries.

## Limits

One connection per window. Up to 16384 pixels per side and 40 million pixels total, subject to hardware limits. CorgiDesk uses Mac account authentication (DH type 30) only. The username and password can each be up to 63 UTF-8 bytes. Compressed Apple picture payloads are limited to 31 MiB per rectangle. Dual virtual screens and HDR are unsupported. F8–F11 and system shortcuts can be reserved locally.

Automated tests use a synthetic loopback RFB server, including encrypted Mac sessions, a paced 1 Mbps stream, input, scaling, and continuous 4K desktop patches. The tile decoder has also been checked against a public Mac capture. Real Mac interoperability and WAN performance still need field testing.

Tested with simulated peers on Windows 11 Enterprise LTSC 2024 x64. Windows 10 and broader macOS compatibility remain unverified. See the [changelog](CHANGELOG.md) for the scope of testing.

## Build

Use MinGW-w64 x64 UCRT with POSIX threads, C++20, CMake 3.24+, Ninja and Python 3.9+. A full source package includes pinned dependencies for offline builds. A Git checkout downloads verified archives with Windows curl.

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
py tools/package.py build
```

Keep the portable package, matching `*-source.zip` and checksums from `dist/CorgiDesk-v0.11.0-beta.2` together. BUILD.txt records Windows signing status. Check any GPG signature on the checksum file [separately](SIGNING.md). The offline source archive includes dependency sources. The separate `*-repository.zip` snapshot omits Git history and dependency archives. Existing version directories are protected from overwrites. See CONTRIBUTING.md in the source archive for desktop tests and packaging.

CorgiDesk is an independent project licensed under [GPL version 2 or later](LICENSE). See [third-party notices](THIRD_PARTY.md).
