# CorgiDesk user guide

[简体中文](USER_GUIDE.md) · [Home](README.md)

Extract the ZIP and double-click `CorgiDesk.exe`. On the Mac, turn on Screen Sharing.

**First time?** Follow the [illustrated Mac setup guide](MAC_SETUP.en.md) or click **Setup guide** on the connection screen for offline instructions.

**Control your Mac from Windows using the Screen Sharing service built into macOS.** Sign in with your Mac account to share the clipboard, transfer files and switch displays. CorgiDesk requires the native Apple RFB 3.889 extensions.

The whole Mac desktop fits in the window when you connect. Switch to one-to-one pixels to read small text or zoom around the pointer without changing the Mac's resolution.

<img src="docs/connect.en.png" width="760" alt="CorgiDesk connection window">

## Connection and remote actions

- **Review the destination.** After an address, port or network change, check the Mac and account before signing in. Encryption cannot establish the Mac’s identity. If unsure, cancel and ask your administrator. Use Standard with data saving on slow or TCP-only links. High Performance also needs two-way UDP. Switching back to Standard requires a new sign-in.
- **Wake a sleeping Mac.** Enable [Wake for network access](https://support.apple.com/guide/mac-help/share-your-mac-resources-when-its-in-sleep-mh27905/mac). Select **Wake…** for an unreachable device or open **More**. A direct encrypted LAN session can identify the adapter from existing Windows records. A single reliable address fills the dialog automatically. Check conflicting entries yourself. Edit or clear the address in **Edit**. Changing networks or exiting clears it.
- **Confirm the broadcast.** Switching apps keeps the dialog open. **Confirm wake** broadcasts once on this LAN, then checks the port for up to 30 seconds. **Check again** tests only the port. A Mac can go back to sleep after the port responds. Verify the target and connect soon. The packet may fail to reach a powered-off Mac or cross network boundaries.
- **Lock before leaving.** CorgiDesk does not request a lock by default. In control mode, **Session settings → Remote actions → Request screen lock** sends the [lock shortcut](https://support.apple.com/en-us/102650). The arrow next to **Disconnect** offers **Request lock, then disconnect…** and **Ask to lock before disconnecting**. Check the remote screen before you leave. You can’t send a lock request in **View only** or after the connection drops.
- **Check again after disconnecting.** Verify separately that the Mac is still locked, even if you saw the lock screen. On the [Mac we tested](COMPATIBILITY.md#english), the lock indicator cleared both when we disconnected and when macOS ended Screen Sharing.
- **Restart.** Save your work, finish transfers and check your permission first. If you rely on a VPN or relay running on this Mac, have another way to connect. Someone may need to sign in on site. **Session settings → Remote actions → Open Apple menu to restart…** tries to open the menu. Select Restart and confirm on the remote desktop. Click the Apple logo if necessary.

### Updates and rollback

Open **Settings → Updates**, read the network notice and select **Check now** to contact GitHub. Checks are manual by default. You can opt into startup checks and automatic download with installation on exit. Stable builds only offer stable releases. LAN connections still work offline.

During a session or transfer, or with other windows open, choose **Update on exit** to keep working. You can cancel after download. Paste any clipboard files and finish pending retries before closing all windows. Only the EXE is replaced after [verification](SIGNING.md). Devices and preferences are kept. Download the matching portable ZIP to refresh the accompanying files.

To roll back, close all instances, move the current EXE aside and **copy** `CorgiDesk.exe.previous-vVERSION.exe` in the same folder to `CorgiDesk.exe`. Start the restored app. It may ignore new settings. Use a verified portable ZIP if the folder is read-only, lacks hard link support or already has a backup with that name.

## Connect to a Mac

On your Mac, open System Settings → General → Sharing, enable [Screen Sharing](https://support.apple.com/guide/mac-help/mh11848/mac) and allow the Mac account you plan to use.

1. Extract the Windows package and run `CorgiDesk.exe` on a recent x64 Windows 10 or 11 installation.
2. On a trusted LAN, choose **Find nearby Macs**. Select the Mac and check the address and port. Discovered Macs start in **View only**. Clear it if you need control. You can also enter `mac-mini.local`, `192.168.1.20:5900` or `[::1]:5901`. The default TCP port is 5900.
3. Enter your Mac short name and login password on the left. Choose a display profile and session options on the right. Use **Low bandwidth** on a slow network or **View only** to prevent remote input. Click **Connect to Mac**. While waiting, click **Cancel connection** or press Esc.
4. Press **F8** to fit the window, **F9** for original pixels, **F10** to toggle view only and **F11** to toggle full screen. Esc leaves full screen. Ctrl + wheel zooms between 5% and 400%. Hold the middle button and drag to pan an oversized desktop. Left Ctrl sends Command by default.

**Use a trusted LAN or VPN and connect only to Macs you are authorized to use.** Check the address before signing in. CorgiDesk cannot verify the Mac’s identity. The protocol negotiates desktop encryption after account sign-in. If encryption is unavailable or negotiation fails, the viewer disconnects before starting the desktop.

<img src="docs/toolbar.en.png" width="100%" alt="Viewer toolbar with the session settings panel open">

*This screenshot shows the Windows client connected to three local test peers. The desktop image comes from the design preview.*

The title area shows the current Mac and control status. Hover over a tab to see the complete target. Click the encryption status for connection details. Drag the title to move the window or double-click it to maximize and restore. The top-right buttons minimize, maximize or restore, and close the entire window. The × on the current tab closes only that tab. **Disconnect** returns to the form.

Open **Session settings** for view only, sharing, local zoom, display quality, resolution, monitors, Mac audio and input. The panel follows the current tab. Available options depend on the Mac. In narrow windows the panel covers part of the desktop and blocks input there.

Press **Alt + Space** and choose **Focus Toolbar** from the Windows system menu. In full screen this combination goes straight to the toolbar. Use arrows or Tab to navigate, Enter to select and Esc to step back. Click the remote desktop to return input to the Mac.

## Connection progress and recovery

- **Test connection** reads the service greeting at the selected address without credentials or a history entry. Cancel at any time. Check the Mac yourself. Only a real connection can test account access or High Performance UDP. Test again after an address or network change.
- Click **Check target** to review the full address, port, account and permissions. Long entries open this review before sign-in. Follow five steps from lookup to the first usable desktop. Input is enabled once the picture is ready.
- Click **Encrypted** or **Connection details** after a failure to see timings and error categories. **Copy summary** replaces your Windows clipboard with the preview text. It excludes addresses, accounts and desktop contents.
- After 5 seconds without data, Standard mode requests one pixel over the existing connection. Input pauses after 3 seconds without a reply. It resumes only after a full refresh. The viewer disconnects if recovery takes 15 seconds from the request. High Performance has separate timeouts.
- Input during a pause is discarded. Check earlier actions and incomplete files before retrying. To reconnect, enter your password again and choose sharing permissions. The window keeps view-only restrictions and tries to restore the display settings for the same destination.
- On a Mac that supports remote scaling, use **Session settings → Remote quality → Low bandwidth** to reduce traffic temporarily. Small text may look softer. Choose **Restore native clarity and remove upload cap** to lift the limit during an upload.

### Before leaving

Enter a Mac address, then open **Help → Before leaving**. **Test Screen Sharing** checks the service response without sending credentials. During a session, open **Session settings → Help** for the same checklist and a link to connection details.

While you can still reach the Mac in person, try connecting from another network, reconnecting after locking the screen and waking the Mac from sleep. Check startup networking, disk unlock and backup access. Tick only the items you have verified. The checks stay in this tab until you change the address or network or close the tab. CorgiDesk leaves the Mac’s power, lock and network settings alone.

### Blank screen or no control

Open **Help → Blank screen or no control**. For a blank or frozen screen, click **Refresh screen** to check whether a new picture arrives and Windows redraws it. You can also check the audio status in High Performance. A new picture may still be blank. Avoid clicking until you can see the desktop. For control issues, check view-only mode and focus. In control mode you can also release stuck keys and mouse buttons.

### Input method

The Mac input method is the default. In Standard or High Performance mode, choose **Session settings → Input method → Windows IME** to send committed characters as keystrokes with clipboard sharing off. The candidate list follows the last click in the desktop. The exact Mac text caret is unavailable. Press F10 while composing to cancel and enter view-only mode. Choose Mac input method in the same menu to switch back. It resets on disconnect.

Moving the pointer to the toolbar or tabs cancels unfinished Pinyin. Select a candidate first to keep your text, or press Esc to cancel before clicking.

**Typing emoji or rare characters**　Some Mac apps may drop characters such as 🙂 and 𠮷 sent as Windows IME keystrokes. Check the document before retrying to avoid duplicates.

- **For frequent use**, turn off view only, enable sharing for the session, then choose **Session settings → Input method → Windows IME · Paste special characters**. Ordinary Chinese text still uses keystrokes. When a selection includes one of these characters, CorgiDesk puts **the entire text confirmed in that selection** on the Mac clipboard. It sends Command+V once after verifying the text. The Mac app must allow pasting.
- **For a single correction**, turn on sharing, select the text to replace on the Mac and choose **Session settings → Send text**. Check the preview and choose **Send and paste**.
- **With sharing off**, use [**Edit → Emoji & Symbols**](https://support.apple.com/guide/mac-help/mchlp1560/mac) in the Mac app to insert the missing character.

Both paste options replace the Mac clipboard. **Avoid passwords and other sensitive text.** Keep the same window and insertion point while waiting. Canceling or switching windows does not restore the previous clipboard, so check your document before retrying. **Paste special characters** starts off. Select it again after turning sharing off, switching to view only or disconnecting.

Only when the Mac reports Unicode Hex Input as the active layout does the viewer try Option with hexadecimal digits for supplementary characters. Results vary by app and input source. The viewer leaves the Mac keyboard settings unchanged.

## Appearance and feedback

The connection screen has **Devices**, **Setup guide**, **Settings**, **Help** and a language selector in the top bar. Open the session panel to access **App settings** and **Help** while connected.

- **Language**. Click the globe at the top right of the connection screen or Devices to choose **System language**, **简体中文** or **English**. The choice applies to all windows until you exit.
- **Settings → Theme**. Follow Windows or choose Light or Dark. Animations follow Windows automatically. High contrast overrides the theme and disables animations. The Mac desktop keeps its original colors. [Dark connection screen](docs/connect.dark.en.png) · [Dark toolbar](docs/toolbar.dark.en.png)
- **Settings → Connection chimes**. Chimes play only when connecting successfully or disconnecting. They start off for new profiles. Previously saved choices remain in effect.
- **Help** opens the privacy notice and [About](docs/about.en.png). View the changelog, verification guide and licenses offline even when running the EXE by itself.

## Devices and multiple sessions

[See the device library](docs/devices.en.png) · [Privacy notice](PRIVACY.en.md)

- Choose **Save as device** on the connection form. Check the host and port and choose a name, group, favorite, quality, display mode, keyboard mapping and view-only preference. Saving a username is optional. The encrypted profile stays on this PC until deleted. The two Remember options on the form apply to recent history only.
- Devices opens at startup if you have saved devices or recent entries. Search by name, group or address. Select a device or **Connect…** to fill the form for review. Click the star to add or remove a favorite. **More → Forget this Mac** removes both the profile and its history.
- Opening Favorites, My devices or Recent, or turning the page, checks the visible TCP ports once for up to four entries. Existing sessions show their own status. No login, wake request or periodic polling takes place. Use **Check this page** to repeat the check. Reachability cannot verify identity or prove that a Mac is powered off.
- **Find nearby Macs** explicitly starts local Screen Sharing discovery. Check names, addresses and ports on the Mac. Leaving clears the results. Across networks, enter the address manually.
- Click **＋** or press **F12** for a new tab. **Ctrl+Tab** and **Ctrl+Shift+Tab** switch tabs. **Ctrl+F4** or the **×** inside the active tab closes just that tab. **Detach** moves a tab to a window. **Merge** brings a single-tab window back into another window. Move the pointer to the top edge in full screen for the toolbar.
- If sessions share a host and port, open the tab menu or hover over a tab to check the account. Sessions using the same account also show the display mode and sharing status.
- **Return** reuses a healthy session in this running app when its endpoint, account, mode, permissions and network match. Differences or multiple candidates require review. Returning leaves the other tab's permissions unchanged.
- Switching releases held keys and mouse buttons, cancels composition, pending pastes and clipboard-dependent work, and mutes background audio. Confirmed file transfers independent of the clipboard can continue on the original tab. Closing during a transfer defaults to staying connected. Review the affected tabs and transfers before closing a window.

**Public v0.13 test scope**　This Windows x64 preview has a GPG-signed SHA-256 manifest. The EXE has no Windows code signature. Tests on one Mac covered Pinyin selection and cancellation, key and middle-click bindings, multiline paste, multiple selections in Finder, two-way folder transfers, and cancelling and retrying selected items. After a TCP disconnect, we reconnected and retried only the incomplete folder. All three files matched their original SHA-256 hashes on return. The Force Quit chooser opened through the Apple menu on that Mac. The direct key combination did not open it. Two Macs at once, VPN changes and concurrent audio still need live testing.

## Reconnecting and privacy

You can connect without saving any history. **CorgiDesk never saves passwords or uploads connection history to the developer.** Open **Help → Privacy** to read the [full notice](PRIVACY.en.md) offline. Scroll, select or copy the text and press Esc to close. [Preview the dialog](docs/privacy.en.png).

| Your choice | Once the desktop appears |
| --- | --- |
| Both options off | The connection stays out of history |
| Remember address | Saves the address and port. Any username already in Recent stays unchanged |
| Also remember username | The username is saved with the address. Enter only your password next time |

Click **Recent** or press Down in the address field. The list opens on the right, leaving the form visible and masking any revealed password. Click a row or use Up/Down and Enter to select a Mac. Press Esc or click **Back to settings** to close the list. Changing the address clears the password and fills in the matching username if saved. Selecting a Mac waits for you to connect.

After startup, press Esc in Devices to return to the form with the most recent address from your history. Hostnames, IPs and different ports count separately. Windows DPAPI encrypts the address, optional username and last successful connection time for the current Windows user in `%LOCALAPPDATA%\CorgiDesk\history.txt`. Avoid saving entries on a shared Windows account.

- The list holds up to 10 entries. Entries unused for 90 days are removed on the next startup, opening of Recent or history update. Failed logins and browsing the list do not extend retention.
- Uncheck **Remember username** to delete just the saved name or **Remember address** to delete the whole entry immediately. No reconnection is needed. You can still use the form for this login. Other open tabs and windows will not automatically save the deleted details again.
- Use **Remove** or Delete to remove one entry, or confirm **Clear all** to empty the list. To remove all saved connection details, clear history and forget each saved Mac in Devices.

[Recent connections shown in Chinese](docs/history.png)

## Mouse, touchpad and keyboard

In **Session settings → Mouse and touchpad**, adjust speed and direction separately for a mouse and a touchpad. Speeds range from 0.5× to 3×. **Test scrolling locally** shows the detected device and scrolls sample text on this PC. Unrecognized touchpads use mouse settings. These preferences apply to all tabs and survive restarts.

**Scale pointer with Windows** adjusts the Mac pointer and its hotspot for this PC’s display scaling. It starts on. Turn it off if the Mac pointer already looks large enough.

**Shortcuts** · Open **Session settings → Shortcuts** to change the Windows bindings for 24 actions under **Send to Mac**, **Display and control**, and **Tabs and clipboard**. This guide lists the defaults. The eight Mac actions start as **Menu only**. Click **Send** to run one immediately. View-only mode allows editing but disables sending.

**Open the Force Quit window** · The default sends Command + Option + Esc. If the chooser does not appear, click the Apple menu on the Mac and choose **Force Quit…**. Press Esc to cancel.

To use your existing binding, try **Focus menu bar** first. If the Apple logo highlights, press Esc, then open **Session settings → Shortcuts**, turn on **Use Apple menu for Force Quit** and save. Your key or mouse binding and the row’s **Send** button now send Control + F2 followed by ↓. Choose **Force Quit…** yourself when the menu opens. If the Mac has disabled menu bar focus, ↓ may go to the active app. The switch resets on disconnect.

Click a binding, then press a key or combination, click a middle or side button, or turn the wheel over that field. You can add Ctrl, Alt or Shift. Left and right clicks require a modifier. Press Esc to cancel recording. For example, record Ctrl + Shift + K for Spotlight and save. Binding a single letter takes over that key during normal typing. Mouse shortcuts act over the remote desktop.

A binding can have one action. To reuse F10, first change or clear **Toggle view only**. Click **Preview a shortcut locally** to try a combination and check its mapping without sending it to the Mac.

- **Save for PC** keeps these bindings across restarts for every Mac without its own shortcuts.
- To change one Mac, save it as a device, select **Keep separate shortcuts for this Mac**, edit the bindings and click **Save for Mac**. Sessions at the same address and port share the override. Clear the checkbox and save to remove it.
- Choose **Default** on a row or **Reset all defaults**, then save. Saving shortcuts never grants clipboard or control access.

If a key seems stuck, choose **Session settings → Remote actions → Release keys and mouse buttons**. **Previous Space** and **Next Space** send Control + ← / →. Enable the shortcuts on your Mac and make sure you have another Space to switch to.

## Share text with a Mac

**Text preview** · With control and sharing enabled, choose **Session settings → Send text**, enter text and preview it. **Send and paste** replaces the Mac clipboard. The viewer sends Command+V only after matching the read-back with the viewer still focused. It adds no Return. Existing line breaks are preserved, so check each line before pasting into a terminal.

**Sharing starts off.** Choose **Share clipboard and files** before connecting or click **Sharing off** on the toolbar, check **Share clipboard and files for this session**, then **Apply**. Sharing resets on disconnect and requires native clipboard support on the Mac. Opening settings preserves confirmed transfers. Turning off sharing during a transfer asks first and defaults to keeping the transfer running.

Sharing requires an encrypted session. View only immediately revokes sharing and stops transfers. Grant sharing again after resuming control. Text shortcuts transfer up to 64 KiB of plain text per action, including Unicode and line breaks. Use **Transfer** for images. Files also support drag and drop and Left Ctrl+V. CorgiDesk does not monitor the Windows clipboard in the background.

Leave Command mapping and clipboard shortcuts enabled. Copy on Windows, then press **Left Ctrl+V** in the viewer. Native mode reads back the text and pastes only if it matches. Switching focus or clicking elsewhere during the transfer cancels automatic paste. To copy back, select text on the Mac, press **Left Ctrl+C** and wait for **Text copied to Windows** before pasting locally.

To keep copy and paste on the Mac, keep the Left Ctrl to Command mapping and clear **Use Left Ctrl+C / V across devices** in sharing settings. F6 and F7 still work when sharing is on.

**F6** fetches remote text. **F7** sends Windows text without pasting. The copy shortcut waits about 250 ms before reading the Mac clipboard. If the text matches the last text checked during this share, CorgiDesk waits about 500 ms and reads once more. If it still matches, Windows keeps its clipboard. Press F6 to fetch the same text deliberately.

A first read can still return old text when the app is slow or the selection is empty. Wait for the Mac to finish copying before using F6. Newer Windows clipboard content is preserved if it changes during a fetch.

Native text shortcuts extract plain text from a Mac pasteboard archive. The entire archive, including extra formats, must fit within 4 MiB both before and after compression. For larger selections, copy as plain text or split the content.

[Clipboard settings shown in Chinese](docs/clipboard.png)

## Images and files

Use **Transfer** to open **File manager**, **Transfer tasks**, **Send to Mac**, **Receive on Windows**, **Clipboard image** or **Sharing settings**. Enabling sharing here returns to the menu and waits for your choice. Unavailable items include an explanation. During a transfer you can still view tasks or cancel the batch.

### File manager and tasks

1. In **File manager**, add Windows files and folders on the left and choose **Send to Mac** to review the destination. For downloads, first select items in Finder. Get the selection on the right, choose a local folder and verify the paths. Getting paths replaces the Mac clipboard. Sizes are unknown before downloading.
2. Skip, keep both or cancel for duplicate upload names or existing Windows targets. Skipping leaves the suggested name available to later items. Existing Windows items stay intact. CorgiDesk cannot list the Mac destination in advance. Check for any renames in Finder.
3. In **Transfer → Transfer tasks**, each top-level folder counts once. Ctrl-click to select multiple items. Cancel items or stop the batch. Clipboard copies are temporary and do not count as direct saves.
4. After a disconnect the sign-in page still shows a link to tasks. Check the Mac identity yourself. Reconnect with the original alias, address, port and account. Enable control and sharing again. Select waiting or incomplete items. For missing receipts, check Finder first and confirm the items are incomplete. Select changed sources again in File manager. For download retries, reselect the exact items in Finder. Retry copies the paths again. Confirm to restart each selection from the beginning.
5. If cleanup fails after an interrupted download, task details keep each affected staging path even after a successful retry. Check the contents first. **Clear batch** or exiting removes the records and leaves saved files and any remaining staging paths in place.

**Check folder dates** · The upload preview counts and lists nonempty subfolders marked **Date may change**. Scroll or use the page buttons for long lists. The Mac may update these modification times as it writes children. The warning uses the local folder structure. CorgiDesk does not run a date repair tool on the Mac.

Before uploading, CorgiDesk reads each file locally and computes a SHA-256 hash per block. This can take time for large files and you can cancel the scan. Retries check the original list. CorgiDesk also checks each block before sending it. A content change stops the transfer even if the file size and modification time match. Select the changed files again.

**Known risk when receiving large folders** · In one v0.14 test across networks, a Mac running macOS 27.2.1 restarted unexpectedly during a 109 MB folder download. The cause remains unknown. Keep the originals and avoid repeating this scenario without a way to recover the Mac on site.

### Other transfer options

- **Paste a Windows screenshot directly.** Enable sharing, cross-device shortcuts and Left Ctrl to Command. Take a screenshot, focus the destination app on the Mac and press **Left Ctrl+V** once. Files take priority, followed by text, then bitmaps. For a bitmap, CorgiDesk sends a PNG and requests one paste if the Mac returns matching data within 10 seconds and the viewer stays focused with the local clipboard unchanged. Avoid other keys, clicks and tab changes while waiting. Cancelling paste may still leave the image on the Mac clipboard. The app must support pasting images.
- **Copy without pasting.** Copy a picture on either computer, choose the direction under **Transfer → Clipboard image**, then paste in the destination app. Windows sends PNG and accepts PNG, TIFF or JPEG as opaque bitmaps. Limits are 12 MiB per image, 16 million pixels and a 16 MiB archive.
- **Windows → Mac**. Copy a mix of files and folders in Explorer and press **Left Ctrl+V** in the viewer, or drag them into the viewer. The shortcut requires Command mapping and clipboard shortcuts. You can also select files or folders from **Transfer**. Check the counts, size, hidden items and destination after scanning, then click **Send**.
- **Drop into a specific folder**. Enable clipboard and file sharing, then drop items over an open Finder folder in the Mac picture. On supported Macs, the review shows the folder reported for that point. Check or edit it before clicking **Send**. Choose a folder manually if the Mac times out or returns an invalid path. Macs without drop support still suggest `~/Downloads`. The toolbar, settings panel and borders outside the picture ignore drops.
- **Choose a Mac destination**. Click **Downloads**, **Desktop**, **Documents** or **Pictures**, or edit the path. Left Ctrl+V cannot reliably identify the current Finder folder. It suggests `~/Downloads`.
- **Choose another folder**. Click **Choose in Finder…**, single-click one folder in Finder, then click **Use selection** at the bottom of the viewer. Review the path and click **Send** to start uploading. **Back** or Esc restores your previous path and file list. The Mac may rename duplicates.
- **Already selected a folder in Finder?** After copying items in Windows, you can also use **Transfer → Send to Mac → Send to selected Finder folder**. Both Finder selection actions use Option + Command + C to copy the path, replacing the Mac clipboard. Check that the selected item is a folder. Subsequent pastes do not reuse that selection.
- **Mac → Windows**. Select files and folders together in Finder and press **Left Ctrl+C**. Keep the tab focused and the selection unchanged until you see **Files ready**. Then press **Ctrl+V** in Explorer. The entire selection is cached locally. Keep CorgiDesk open and avoid copying anything else until the paste finishes.
- **If you get text or the icons are too large**, select the items and choose **Transfer → Receive on Windows → Copy from Finder to clipboard**. Check all paths before clicking **Receive**. This action and recovering missing paths from names and icons send Option + Command + C. This replaces the Mac clipboard with paths. Copying plain text never starts a download.
- **Save directly**. Copy items in Finder and choose **Transfer → Receive on Windows → Save items copied in Finder as**. Choose a new name for one file or folder, or confirm a batch and choose one parent directory. If addresses are missing, copy the paths with Option + Command + C first. Each completed top-level item is renamed into place without overwriting existing items.
- **Progress and cancellation**. Each folder travels as one tree, including empty files and directories. Click **Cancel** or **Transfer → Cancel current transfer** to stop the batch. Errors, view-only mode, disabling sharing, disconnects and three minutes without progress also stop the queue. Completed direct saves remain. An interrupted upload can leave partial items on the Mac.
- **Limits**. Use local Windows drives. Select up to 256 top-level items, each file under 4 GiB. Each outgoing batch or incoming tree allows up to 100,000 entries and 128 levels below the root, subject to system path, manifest size and disk limits. Hidden files are included. Links, reparse points, Mac resource forks and incompatible names stop the transfer. CorgiDesk tries to preserve creation and modification times. Precision can vary, and the Mac may update a folder’s modification time when adding files. Permissions and extended attributes are not preserved. Dragging out of the Mac is unsupported.

## Performance

Under **Connection mode**, choose **Standard** to share the Mac screen or **High performance** to use a virtual display. Then choose a **Picture preset**. Press Tab to focus either group and use the left and right arrows to switch options. The preset shows a quality hint, or the virtual display resolution and refresh rate in High performance mode.

The toolbar keeps encryption and sharing status visible in narrow windows. When the panel is docked, Fit centers the Mac in the remaining space.

Apple Standard mode uses the existing TCP connection, including TCP relays such as NPS. The Mac needs no additional software. Available features depend on its Screen Sharing service.

| Profile | Display preference |
| --- | --- |
| Balanced | Apple DCT at the original framebuffer size |
| Low bandwidth | Apple DCT with adaptive server-side scaling on a supported single display |
| Local network | Lossless Apple Zlib at full size |

In Standard mode, **Low bandwidth** caps uploads at about **4 Mb/s** (0.5 MB/s). The viewer requests a small screen refresh to estimate delay and sends less data ahead of input when replies slow down. If no matching reply arrives in about two seconds, the current item continues at a lower cap. The upload review shows the limit. Switching to Native resolution or lossless quality alone keeps it. If the Mac menu has no restore option, choose Balanced or Local network before connecting. This limit does not apply to downloads or High Performance mode.

**Using the Mac during a download** · Large transfers can delay screen updates. In **Save to Windows**, turn on **Stop on input to the Mac** to stop the batch when you click, press a key or scroll in the remote desktop. This switch starts off for each confirmation. The progress panel shows **Stop on input** when enabled. Moving the pointer alone keeps the transfer running. Data already in transit may delay the first action.

Finished items stay saved. Unfinished files and folders restart from the beginning. Reselect the same items in Finder, bring the remote window to the front, then choose **Transfer → Transfer tasks**. Select the matching items, choose **Retry items** and check the paths before confirming. Retrying replaces the Mac clipboard. Retry before exiting CorgiDesk. Temporary copies to the clipboard do not have this option.

For a 1920 × 1080 Mac, Low bandwidth initially requests 1280 × 720. Sustained slow transfers can trigger 960 × 540 and then 800 × 450. Recovery is gradual. The Mac confirms the effective size before the viewer changes pointer mapping. The Mac's own display settings stay unchanged. Choose **Mac ▾ → Native resolution** for small text. The same menu switches quality, limits the longest edge to 1280, 960 or 800 pixels and selects a display or all screens. F8 and F9 change only local zoom.

Select the encryption status to view connection details. Hover over the single-session title for display statistics. An idle screen may show 0 fps. CorgiDesk pauses automatic updates while minimized on supported Macs. Precision scrolling supports horizontal and fractional wheel movement. Alt maps to Option.

CorgiDesk handles the connection through WinSock and renders with Direct2D, using the GPU when available.

### High Performance preview

Keep Standard mode and Low bandwidth on a 5 Mbps TCP relay. High Performance needs two-way UDP in addition to TCP. Test over a trusted LAN or routed VPN. See [Apple’s requirements](https://support.apple.com/guide/remote-desktop/apdf8e09f5a9/mac) for Apple silicon, macOS 14 or later and UDP ports 5900–5902. CorgiDesk is an independent Windows implementation using the negotiated audio and video ports.

Select **High performance (preview)** before connecting. CorgiDesk requests a single 30 Hz virtual display at 1280 × 720, 1600 × 900 or 1920 × 1080 for Low bandwidth, Balanced and Local network respectively. The physical Mac display may go blank during the session. Windows Media Foundation decodes H.264, including streams with B frames. The viewer also offers HEVC if a sample in the Mac's 4:4:4 format decodes locally. Ordinary HEVC playback alone does not ensure compatibility. No codec purchase is required. Hover over the left side of the toolbar to check the negotiated codec.

**Match the window**. Under **Session settings → Virtual display**, choose **Match window · Automatic Retina** or **Match window · Retina 2×**. Automatic uses 2× at 150% Windows scaling or higher. An 800 × 450 point desktop then renders at 1600 × 900 pixels. Settings show the actual sizes returned by the Mac. Rendering is capped at 3840 × 2160.

After you finish resizing, the Mac may rearrange its windows. Keyboard and pointer input pause briefly during the switch. Use **Local zoom** to enlarge only the picture on Windows. If the Mac reports a different size or takes more than about four seconds to respond, matching pauses. Select a matching option again or choose **Fixed preset**. Each new connection starts with the fixed preset.

The local [WebView2 Runtime](https://developer.microsoft.com/microsoft-edge/webview2/) decodes AAC-ELD in the background. You do not need to open a browser or install a Mac helper. After a decoding error, the app tries to restore audio up to three times in a row. The desktop remains usable if the runtime is missing or audio is unavailable. Each new session starts muted. Choose **Session settings → Mac audio → Play Mac audio** to listen. Muting affects only local playback and leaves connection chimes unchanged.

A missing video decoder, a refusal or a 12-second first frame timeout ends the attempt. Uncheck High Performance to reconnect in Standard mode. No automatic password retries.

**If Connection details shows `MEDIA_NO_UDP`**, the Mac accepted High Performance but the client received no media before the first frame timed out. Choose **Use standard mode**, check the destination and reconnect. If it works on the same LAN, ask your network administrator to check two-way UDP and source port translation on the routed link. Port changes can interfere with Screen Sharing even when a UDP echo succeeds. The message cannot identify where packets were lost.

## Limits

One connection per tab. Up to 16384 pixels per side and 40 million pixels total, subject to hardware limits. CorgiDesk uses Mac account authentication (DH type 30) only. The username and password can each be up to 63 UTF-8 bytes. Compressed Apple picture payloads are limited to 31 MiB per rectangle. Dual virtual screens and HDR are unsupported. Windows may intercept system shortcuts.

Automated tests use a synthetic loopback server for encrypted sessions, a paced 1 Mbps stream, input, scaling and 4K desktop patches. The tile decoder has also been checked against a public Mac capture. WAN performance needs further testing.

See [compatibility results](COMPATIBILITY.md) for the Windows 10 and 11 checks on a real Mac and the limits of each test.

## Build from source

For Linux, follow the [Linux preview build instructions](docs/Linux.md#从源码构建). The steps below are for Windows x64.

Use MinGW-w64 x64 UCRT with POSIX threads, C++20, CMake 3.24+, Ninja and Python 3.9+. Clone the source from GitHub. The first build downloads and verifies pinned dependencies.

```powershell
git clone https://github.com/chenhm26/CorgiDesk.git
cd CorgiDesk
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
py tools/package.py build
```

To rebuild a release, run `git checkout vVERSION` before configuring it. The executable is `build/CorgiDesk.exe`. The development package is written to `dist/CorgiDesk-v0.14.0-beta.6`. See CONTRIBUTING.md in the repository for tests and publishing. BUILD.txt records Windows signing status. Follow the [download verification steps](SIGNING.md) to check the signature and checksums.

CorgiDesk is an independent project licensed under [GPL version 2 or later](LICENSE). See [third-party notices](THIRD_PARTY.md).
