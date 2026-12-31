# CorgiDesk user guide

[简体中文](USER_GUIDE.md) · [Home](README.md) · [Linux guide](docs/Linux.md#english)

Extract the ZIP and double-click `CorgiDesk.exe`. On the Mac, turn on Screen Sharing.

**First time?** Follow the [illustrated Mac setup guide](MAC_SETUP.en.md) or click **Setup guide** on the connection screen for offline instructions.

**Control your Mac from Windows using the Screen Sharing service built into macOS.** Sign in with your Mac account to share the clipboard, transfer files and switch displays. CorgiDesk requires the native Apple RFB 3.889 extensions.

The whole Mac desktop fits in the window when you connect. Each display and the combined view keep their own zoom and pan for this session. Changes to the layout or a new session restore fit to window. Switch to one-to-one pixels to read small text or zoom around the pointer without changing the Mac's resolution.

<img src="docs/connect.en.png" width="760" alt="CorgiDesk connection window">

## Connection and remote actions

- **Review the destination.** After an address, port or network change, check the Mac and account before signing in. Encryption cannot establish the Mac’s identity. If unsure, cancel and ask your administrator. Use Share Mac screen with Low bandwidth on slow links. For a virtual display over a TCP-only link, choose Compatible TCP. Switching connections requires a new sign-in.
- **Wake a sleeping Mac.** Enable [Wake for network access](https://support.apple.com/guide/mac-help/share-your-mac-resources-when-its-in-sleep-mh27905/mac). Select **Wake…** for an unreachable device or open **More**. A direct encrypted LAN session can identify the adapter from existing Windows records. A single reliable address fills the dialog automatically. Check conflicting entries yourself. Edit or clear the address in **Edit**. Changing networks or exiting clears it.
- **Confirm the broadcast.** Switching apps keeps the dialog open. **Confirm wake** broadcasts once on this LAN, then checks the port for up to 30 seconds. **Check again** tests only the port. A Mac can go back to sleep after the port responds. Verify the target and connect soon. The packet may fail to reach a powered-off Mac or cross network boundaries.
- **Lock before leaving.** CorgiDesk does not request a lock by default. In control mode, **Session settings → Remote actions → Request screen lock** sends the [lock shortcut](https://support.apple.com/en-us/102650). The arrow next to **Disconnect** offers **Request lock, then disconnect…** and **Ask to lock before disconnecting**. Check the remote screen before you leave. You can’t send a lock request in **View only** or after the connection drops.
- **Check again after disconnecting.** “Shortcut sent” confirms only that the client sent the request. The Mac provides no lock confirmation. On the [Mac we tested](COMPATIBILITY.md#english), the lock indicator cleared even after a view-only sign-in that never showed a picture. Check the password delay in [Lock Screen settings](https://support.apple.com/guide/mac-help/mh11784/mac) and verify at the Mac that unlocking requires authentication after you disconnect.
- **Restart.** Save your work, finish transfers and check your permission first. If you rely on a VPN or relay running on this Mac, have another way to connect. Someone may need to sign in on site. **Session settings → Remote actions → Open Apple menu to restart…** tries to open the menu. Select Restart and confirm on the remote desktop. Click the Apple logo if necessary.

### Updates and rollback

Open **Settings → Updates**, read the network notice and select **Check now** to contact GitHub. Checks are manual by default. You can opt into startup checks and automatic download with installation on exit. Stable builds only offer stable releases. LAN connections still work offline.

During a session or transfer, or with other windows open, choose **Update on exit** to keep working. You can cancel after download. Paste any clipboard files and finish pending retries before closing all windows. Only the EXE is replaced after [verification](SIGNING.md). Devices and preferences are kept. Download the matching portable ZIP to refresh the accompanying files.

To roll back, close all instances, move the current EXE aside and **copy** `CorgiDesk.exe.previous-vVERSION.exe` in the same folder to `CorgiDesk.exe`. Start the restored app. It may ignore new settings. Use a verified portable ZIP if the folder is read-only, lacks hard link support or already has a backup with that name.

## Connect to a Mac

On your Mac, open System Settings → General → Sharing, enable [Screen Sharing](https://support.apple.com/guide/mac-help/mh11848/mac) and allow the Mac account you plan to use.

1. Extract the Windows package and run `CorgiDesk.exe` on a recent x64 Windows 10 or 11 installation.
2. On a trusted LAN, choose **Find nearby Macs**. Select the Mac and check the address and port. Discovered Macs start in **View only**. Clear it if you need control. You can also enter `mac-mini.local`, `192.168.1.20:5900` or `[::1]:5901`. The default TCP port is 5900.
3. Enter your Mac short name and login password on the left. Run `whoami` in Terminal on the Mac to check the short name. Start with **Share Mac screen** and automatic picture quality. Click **Connect to Mac**. While waiting, click **Cancel connection** or press Esc. Once connected, use **Session settings → View only** to change control access.
4. Press **F8** to fit the window, **F9** for original pixels, **F10** to toggle view only and **F11** to toggle full screen. Esc leaves full screen. Ctrl + wheel zooms between 5% and 400%. Hold the middle button and drag to pan an oversized desktop. Left Ctrl sends Command by default.

**Use a trusted LAN or VPN and connect only to Macs you are authorized to use.** Check the address before signing in. CorgiDesk cannot verify the Mac’s identity. The protocol negotiates desktop encryption after account sign-in. If encryption is unavailable or negotiation fails, the viewer disconnects before starting the desktop.

<img src="docs/toolbar.en.png" width="100%" alt="Windows toolbar and session settings">

Click **Share text** and [allow images and files separately](#share-text-with-a-mac).

*This screenshot shows the Windows client connected to three local test peers. The desktop image comes from the design preview.*

The title area shows the current Mac and control status. Hover over a tab to see the complete target. Click the encryption status for connection details. Drag the title to move the window or double-click it to maximize and restore. The top-right buttons minimize, maximize or restore, and close the entire window. The × on the current tab closes only that tab. **Disconnect** returns to the form.

Open **Session settings** for view only, sharing, local zoom, display quality, resolution, monitors, Mac audio and input. The panel follows the current tab. Available options depend on the Mac. In narrow windows the panel covers part of the desktop and blocks input there.

Press **Alt + Space** and choose **Focus Toolbar** from the Windows system menu. In full screen this combination goes straight to the toolbar. Use arrows or Tab to navigate, Enter to select and Esc to step back. Click the remote desktop to return input to the Mac.

## Connection progress and recovery

- Enter the address and select **Test connection**. The result appears on the connection screen. Select **Test details** for the picture quality recommendation or troubleshooting steps. Press Esc to cancel a check. Test again after an address or network change.
- The check reads only the service greeting. It sends no credentials, creates no history entry and never signs you in. Even with a checkmark, verify the Mac yourself. Only a real connection can test account access or High Performance UDP.
- Click **Check target** to review the full address, port, account and permissions. Long entries open this review before sign-in. Follow five steps from lookup to the first usable desktop. Input is enabled once the picture is ready.
- Click **Encrypted** or **Connection details** after a failure to see timings and error categories. **Copy summary** replaces your Windows clipboard with the preview text. It excludes addresses, accounts and desktop contents.
- After 5 seconds without data, Share Mac screen requests one pixel over the existing connection. Input pauses after 3 seconds without a reply. It resumes only after a full refresh. The viewer disconnects if recovery takes 15 seconds from the request. High Performance has separate timeouts.
- Input during a pause is discarded. Check earlier actions and incomplete files before retrying. Reconnect manually, verify the Mac and account, enter your password if prompted and choose sharing permissions again. The window keeps view-only restrictions and tries to restore the display settings for the same destination.
- On a Mac that supports remote scaling, use **Session settings → Remote quality → Low bandwidth** to reduce traffic temporarily. Small text may look softer. Choose **Restore native clarity and remove upload cap** to lift the limit during an upload.

### Before leaving

[Check access after locking, sleep or a restart](AWAY.en.md) · [Tailscale setup and troubleshooting](TAILSCALE.en.md)

Enter a Mac address, then open **Help → Before leaving**. **Test Screen Sharing** checks the service response without sending credentials. During a session, open **Session settings → Help** for the same checklist and a link to connection details.

While you can still reach the Mac in person, try connecting from another network, reconnecting after locking the screen and waking the Mac from sleep. Check startup networking, disk unlock and backup access. Tick only the items you have verified. The checks stay in this tab until you change the address or network or close the tab. CorgiDesk leaves the Mac’s power, lock and network settings alone.

### Blank screen or no control

Open **Help → Blank screen or no control**. For a blank or frozen screen, click **Refresh screen** to check whether a new picture arrives and Windows redraws it. You can also check the audio status in High Performance. A new picture may still be blank. Avoid clicking until you can see the desktop. For control issues, check view-only mode and focus. In control mode you can also release stuck keys and mouse buttons.

### Input method

The Mac input method is the default. In any mode, choose **Session settings → Input method → Windows IME** to send committed characters as keystrokes with clipboard sharing off. The candidate list follows the last click in the desktop. The exact Mac text caret is unavailable. Press F10 while composing to cancel and enter view-only mode. Choose Mac input method in the same menu to switch back. If you saved a device and its username, the next session for that account reuses your choice of regular input method. Recent history alone does not save this preference. Choose **Paste special characters** separately each session.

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
- **Settings → Prefer H.264 hardware decoding (new sessions)**. Enabled by default and saved on this PC. It applies to new High Performance UDP sessions. Decoding on the GPU can reduce CPU work, but reading back frames also takes time. If you notice extra delay, turn it off, disconnect and reconnect to compare the timing in **Connection details**.
- **Settings → Ask to lock before leaving (new control sessions)**. Off by default and saved on this PC. When enabled, new control sessions ask before you disconnect. Confirm to send the shortcut. Current sessions and view-only sessions are unaffected.
- **Settings → Connection chimes**. Chimes play only when connecting successfully or disconnecting. They start off for new profiles. Previously saved choices remain in effect.
- **Help** opens the privacy notice and [About](docs/about.en.png). View the changelog, verification guide and licenses offline even when running the EXE by itself.

## Devices and multiple sessions

[See the device library](docs/devices.en.png) · [Privacy notice](PRIVACY.en.md)

- Choose **Save as device** on the connection form. Check the host and port and choose a name, group, favorite, quality, display mode, keyboard mapping and view-only preference. Saving a username is optional. The encrypted profile stays on this PC until deleted. The two Remember options on the form apply to recent history only.
- On first use, follow the three steps to enable Screen Sharing. Once you save a device or have a recent connection, **My Macs** appears beside sign-in. It selects the most recent successful Mac when available. Selecting a device or completing a successful test focuses the next empty field. Check the destination and click Connect yourself. **Connection options** lets you adjust picture and keyboard settings. In Devices, search by name, group or address. Select a device or **Connect…** to fill the form for review. Click the star to add or remove a favorite. **More → Forget this Mac** removes both the profile and its history.
- Opening Favorites, My devices or Recent, or turning the page, checks the visible TCP ports once for up to four entries. Existing sessions show their own status. No login, wake request or periodic polling takes place. Use **Check this page** to repeat the check. Reachability cannot verify identity or prove that a Mac is powered off.
- **Find nearby Macs** explicitly starts local Screen Sharing discovery. Check names, addresses and ports on the Mac. Leaving clears the results. Across networks, enter the address manually.
- Click **＋** or press **F12** for a new tab. **Ctrl+Tab** and **Ctrl+Shift+Tab** switch tabs. **Ctrl+F4** or the **×** inside the active tab closes just that tab. **Detach** moves a tab to a window. **Merge** brings a single-tab window back into another window. Move the pointer to the top edge in full screen for the toolbar.
- If sessions share a host and port, open the tab menu or hover over a tab to check the account. Sessions using the same account also show the display mode and sharing status.
- **Return** reuses a single healthy session when its endpoint, account, mode, permissions and network all match. If multiple tabs match, choose **Cancel** and select a tab yourself, or choose **Connect with these settings** to sign in separately. Existing permissions stay unchanged.
- Switching tabs releases held keys and mouse buttons, cancels composition, pending pastes and pending Finder selection requests, and mutes background audio. File transfers already in progress continue on the original tab, including copies to the Windows clipboard. Closing during a transfer defaults to staying connected. Review the affected tabs and transfers before closing a window.

**Public v0.13 test scope**　This Windows x64 preview has a GPG-signed SHA-256 manifest. The EXE has no Windows code signature. Tests on one Mac covered Pinyin selection and cancellation, key and middle-click bindings, multiline paste, multiple selections in Finder, two-way folder transfers, and cancelling and retrying selected items. After a TCP disconnect, we reconnected and retried only the incomplete folder. All three files matched their original SHA-256 hashes on return. The Force Quit chooser opened through the Apple menu on that Mac. The direct key combination did not open it. Two Macs at once, VPN changes and concurrent audio still need live testing.

## Reconnecting and privacy

You can connect without saving your history. **Remember password is off by default.** CorgiDesk never uploads passwords or connection history to the developer. Open **Help → Privacy** to read the [full notice](PRIVACY.en.md) offline. Scroll, select or copy the text and press Esc to close. [Preview the dialog](docs/privacy.en.png).

### Remember a password on your PC

This feature is available on Windows. Screen Sharing cannot verify the Mac. Check the destination on a trusted LAN or verified VPN first. Anyone sharing your Windows account can use a saved password.

1. Enter the Mac address, short name and password. Select **Remember password**, or choose **Save as device → Remember after sign-in**.
2. Confirm to save the device and username now. Select **Connect to Mac**. Windows Credential Manager saves the password on this PC only after the encrypted desktop appears. Tests, canceled connections and failed sign-ins never save it.
3. Next time, search or select the device under **My Macs**. Check the account and permissions. When you see **Saved on this PC**, click Connect. Typing an address, choosing a recent entry or finding a nearby Mac does not retrieve a password. Verify the destination again if the network or target changes.

Select **Change** to use another password once. Select **Update** before connecting to replace it after a successful sign-in. **Remove password** keeps the device and username. **Forget this Mac** also removes the profile and history. Clearing Recent leaves saved passwords in place. Clipboard and file sharing still require separate permission.

### Remember only recent connections

| Your choice | Once the desktop appears |
| --- | --- |
| Both history options off | The connection stays out of history |
| Remember address | Saves the address and port. Any username already in Recent stays unchanged |
| Also remember username | The username is saved with the address. Enter only your password next time |

Click **Recent** or press Down in the address field. The list opens on the right, leaving the form visible and masking any revealed password. Click a row or use Up/Down and Enter to select a Mac. Press Esc or click **Back to settings** to close the list. Changing the address clears the password and fills in the matching username if saved. Selecting a Mac waits for you to connect.

**My Macs** combines saved devices and recent entries. The same host with an omitted port or an explicit 5900 uses one row and the saved name. Hostnames, IPs and different ports count separately. Windows DPAPI encrypts the address, optional username and last successful connection time for the current Windows user in `%LOCALAPPDATA%\CorgiDesk\history.txt`. Avoid saving entries on a shared Windows account.

- The list holds up to 10 entries. Entries unused for 90 days are removed on the next startup, opening of Recent or history update. Failed logins and browsing the list do not extend retention.
- Uncheck **Remember username** to delete just the saved name or **Remember address** to delete the whole entry immediately. No reconnection is needed. You can still use the form for this login. Other open tabs and windows will not automatically save the deleted details again.
- Use **Remove** or Delete to remove one entry, or confirm **Clear all** to empty the list. To remove all saved connection details, clear history and forget each saved Mac in Devices.

[Recent connections shown in Chinese](docs/history.png)

## Mouse, touchpad and keyboard

[One-page guide to Windows shortcuts and Mac commands](SHORTCUTS.en.md)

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

**Copy and paste stay on the Mac by default.** With the remote desktop focused, Left Ctrl+C / V sends Command+C / V. Right Ctrl stays Control, so Right Ctrl+C interrupts a command in Terminal.

**To transfer text**, click **Share text** on the toolbar (**Text** in a narrow window). With **Text on**, Left Ctrl+C fetches text and Left Ctrl+V pastes Windows text. This replaces the destination clipboard. Click again to turn it off. Enabling it sends nothing on its own and applies only to this connection.

**For images or files**, use the arrow next to the sharing status or **Transfer → Sharing settings**. From text mode choose **Also allow images and files this session**, then **Apply**. You can also choose **Share clipboard and files** before connecting. Text mode skips file lists, Finder file selections and image-only content. Sharing resets on disconnect and requires native clipboard support on the Mac. Opening settings preserves confirmed transfers. Turning off sharing during a transfer asks first and defaults to keeping the transfer running.

Sharing requires an encrypted session. View only immediately revokes sharing and stops transfers. Grant sharing again after resuming control. Text shortcuts transfer up to 64 KiB of plain text per action, including Unicode and line breaks. Use **Transfer** for images. Files also support drag and drop and Left Ctrl+V. CorgiDesk does not sync text in the background.

Leave Command mapping and clipboard shortcuts enabled. Copy on Windows, then press **Left Ctrl+V** in the viewer. Native mode reads back the text and pastes only if it matches. Switching focus or clicking elsewhere during the transfer cancels automatic paste. To copy back, select text on the Mac, press **Left Ctrl+C** and wait for **Text copied to Windows** before pasting locally.

To keep copy and paste on the Mac, keep the Left Ctrl to Command mapping and clear **Use Left Ctrl+C / V across devices** in sharing settings. F6 and F7 still work when sharing is on.

**F6** fetches remote text. **F7** sends Windows text without pasting. The cross-device copy shortcut reads the Mac clipboard before and after copying to avoid bringing back old text when nothing is selected. Turning on sharing alone sends nothing.

The first check normally runs about 250 ms after the keystroke. If the contents are unchanged or temporarily empty, CorgiDesk checks again about 500 ms later. If nothing changes, Windows keeps its clipboard. Avoid copying other content on the Mac during a transfer. Newer Windows clipboard contents are preserved.

**Getting the same content again.** For identical text, wait for the Mac to finish copying, then press **F6**. For files, keep the same Finder selection and choose **Transfer → Receive on Windows → Copy from Finder to clipboard**. Check the paths and click **Receive**. If you previously enabled only text sharing, allow images and files in **Transfer → Sharing settings** first. When the files are ready, paste them into your destination folder on Windows.

Native text shortcuts extract plain text from a Mac pasteboard archive. The entire archive, including extra formats, must fit within 4 MiB both before and after compression. For larger selections, copy as plain text or split the content.

<img src="docs/clipboard.en.png" width="440" alt="Sharing is off. The cross-device shortcut requires permission.">

## Images and files

Use **Transfer** to open **File manager**, **Transfer tasks**, **Send to Mac**, **Receive on Windows**, **Clipboard image** or **Sharing settings**. Enabling sharing here returns to the menu and waits for your choice. Unavailable items include an explanation. During a transfer you can still view tasks or cancel the batch.

### File manager and tasks

When a download finishes, check the saved name and click **Open folder** to open its local folder. For a batch, the notice shows the last completed item. View the full list in Transfer tasks. Temporary Finder copies still require a paste on Windows.

Keep working during transfers. On a congested upload, typing or moving the pointer temporarily slows the transfer. Your bandwidth cap still applies. During downloads, CorgiDesk can delay the next item briefly. The Mac continues sending the current file or folder. To stop on input, choose that option when confirming a download.

1. In **File manager**, add Windows files and folders on the left and choose **Send to Mac** to review the destination. For downloads, first select items in Finder. Get the selection on the right, choose a local folder and verify the paths. Getting paths replaces the Mac clipboard. Sizes are unknown before downloading.
2. Skip, keep both or cancel for duplicate upload names or existing Windows targets. Skipping leaves the suggested name available to later items. Existing Windows items stay intact. CorgiDesk cannot list the Mac destination in advance. Check for any renames in Finder.
3. In **Transfer → Transfer tasks**, each top-level folder counts once. Ctrl-click to select multiple items. Cancel items or stop the batch. Clipboard copies are temporary and do not count as direct saves.
4. After a disconnect the sign-in page still shows a link to tasks. Check the Mac identity yourself. Reconnect with the original alias, address, port and account. Enable control and sharing again. Select waiting or incomplete items. For missing receipts, check Finder first and confirm the items are incomplete. Select changed sources again in File manager. For download retries, reselect the exact items in Finder. Retry copies the paths again. Confirm to restart each selection from the beginning.
5. If cleanup fails after an interrupted download, task details keep each affected staging path even after a successful retry. Check the contents first. **Clear batch** or exiting removes the records and leaves saved files and any remaining staging paths in place.

**Check folder dates** · The upload preview counts and lists nonempty subfolders marked **Date may change**. Scroll or use the page buttons for long lists. The Mac may update these modification times as it writes children. The warning uses the local folder structure. CorgiDesk does not run a date repair tool on the Mac.

Before uploading, CorgiDesk reads each file locally and computes a SHA-256 hash per block. This can take time for large files and you can cancel the scan. Retries check the original list. CorgiDesk also checks each block before sending it. A content change stops the transfer even if the file size and modification time match. Select the changed files again.

**Known risk when receiving large folders** · In one v0.14 test across networks, a Mac running macOS 27.2.1 restarted unexpectedly during a 109 MB folder download. The cause remains unknown. Keep the originals and avoid repeating this scenario without a way to recover the Mac on site.

### Other transfer options

- **Paste a Windows screenshot directly.** Allow images in **Transfer → Sharing settings** and keep cross-device shortcuts and Left Ctrl to Command enabled. Take a screenshot, focus the destination app on the Mac and press **Left Ctrl+V** once. Files take priority, followed by text, then bitmaps. For a bitmap, CorgiDesk sends a PNG and requests one paste if the Mac returns matching data within 10 seconds and the viewer stays focused with the local clipboard unchanged. Avoid other keys, clicks and tab changes while waiting. Cancelling paste may still leave the image on the Mac clipboard. The app must support pasting images.
- **Copy without pasting.** Copy a picture on either computer, choose the direction under **Transfer → Clipboard image**, then paste in the destination app. Windows sends PNG and accepts PNG, TIFF or JPEG as opaque bitmaps. Limits are 12 MiB per image, 16 million pixels and a 16 MiB archive.
- **Windows → Mac**. Copy a mix of files and folders in Explorer and press **Left Ctrl+V** in the viewer, or drag them into the viewer. The shortcut requires Command mapping and clipboard shortcuts. You can also select files or folders from **Transfer**. Check the counts, size, hidden items and destination after scanning, then click **Send**.
- **Drop into a specific folder**. Enable clipboard and file sharing, then drop items over an open Finder folder in the Mac picture. On supported Macs, the review shows the folder reported for that point. Check or edit it before clicking **Send**. Choose a folder manually if the Mac times out or returns an invalid path. Macs without drop support still suggest `~/Downloads`. The toolbar, settings panel and borders outside the picture ignore drops.
- **Choose a Mac destination**. Click **Downloads**, **Desktop**, **Documents** or **Pictures**, or edit the path. Left Ctrl+V cannot reliably identify the current Finder folder. It suggests `~/Downloads`.
- **Choose another folder**. Click **Choose in Finder…**, single-click one folder in Finder, then click **Use selection** at the bottom of the viewer. Review the path and click **Send** to start uploading. **Back** or Esc restores your previous path and file list. The Mac may rename duplicates.
- **Already selected a folder in Finder?** After copying items in Windows, you can also use **Transfer → Send to Mac → Send to selected Finder folder**. Both Finder selection actions use Option + Command + C to copy the path, replacing the Mac clipboard. Check that the selected item is a folder. Subsequent pastes do not reuse that selection.
- **Mac → Windows**. Select files and folders in Finder and press **Left Ctrl+C**. Keep the tab focused and the selection unchanged **until the progress bar appears**. You can then switch apps or tabs, or minimize the window. CorgiDesk caches the whole selection locally. When the original tab shows **Files ready**, press **Ctrl+V** in the destination folder in Explorer. Keep CorgiDesk open until the paste finishes. Copying something else in Windows during the transfer stops the download and keeps the newer clipboard contents.
- **If you get text or the icons are too large**, select the items and choose **Transfer → Receive on Windows → Copy from Finder to clipboard**. Check all paths before clicking **Receive**. This action and recovering missing paths from names and icons send Option + Command + C. This replaces the Mac clipboard with paths. Copying plain text never starts a download.
- **Save directly**. Copy items in Finder and choose **Transfer → Receive on Windows → Save items copied in Finder as**. Choose a new name for one file or folder, or confirm a batch and choose one parent directory. If addresses are missing, copy the paths with Option + Command + C first. Each completed top-level item is renamed into place without overwriting existing items.
- **Confirm an upload**. When you see **Waiting for Mac**, keep the connection open. CorgiDesk reports the upload as sent only after the Mac acknowledges it.
- **Progress and cancellation**. Each folder travels as one tree, including empty files and directories. Click **Cancel** or **Transfer → Cancel current transfer** to stop the batch. Errors, view-only mode, disabling sharing, disconnects and three minutes without progress also stop the queue. Completed direct saves remain. An interrupted upload can leave partial items on the Mac.
- **Limits**. Use local Windows drives. Select up to 256 top-level items, each file under 4 GiB. Each outgoing batch or incoming tree allows up to 100,000 entries and 128 levels below the root, subject to system path, manifest size and disk limits. Hidden files are included. Links, reparse points, Mac resource forks and incompatible names stop the transfer. CorgiDesk tries to preserve creation and modification times. Precision can vary, and the Mac may update a folder’s modification time when adding files. Permissions and extended attributes are not preserved. Dragging out of the Mac is unsupported.

## Performance

Choose **Share Mac screen** or **Virtual display**. Picture quality is automatic by default. **Customize** reveals the picture presets and, for a virtual display, the transport options. Press Tab to move between groups, Space to expand or collapse, and arrow keys to switch options within a group.

- **Preview a recommendation** with **Test connection** after entering an address. Connecting directly uses the normal sign-in response without an extra probe.
- **How it works** — The viewer times the TCP connection through receipt of the complete Screen Sharing greeting. It suggests Low bandwidth at 60 ms for a Compatible TCP virtual display or 120 ms for Share Mac screen. A virtual display keeps its initial size under load, so the viewer favors a smaller picture sooner. Sustained slow picture transfers in the previous TCP session on the same form and network also suggest Low bandwidth. Otherwise the viewer starts with Balanced. This timing is a heuristic. It cannot measure throughput or check UDP. Editing the address or port or detecting a network change invalidates the advice.
- **During a session**, both TCP modes adapt the update rate to actual transfers. High Performance UDP adapts the wait for out-of-order packets. This requires no additional setting or sign-in and keeps the transport and desktop size unchanged.
- **When sharing the Mac screen**, automatic sessions at 1080p or above start with fewer updates if the first picture arrives slowly. At 4K or above, the viewer also considers the initial connection time. When the Mac supports scaling, Automatic Balanced can limit the long edge to 1280 pixels, then 960 or 800 if congestion persists. This changes the transmitted image without rearranging Mac windows. The viewer waits at least 15 seconds after a reduction. Frequent updates that arrive quickly can restore detail. If only small updates speed up, the viewer tries an image with a long edge of up to 1920 pixels before returning to 4K. It checks the new size and observes delivery for at least two seconds before restoring native detail. A quiet desktop, small changes or bursts of data may keep the image at a smaller size. If the connection slows down again, the viewer steps back and waits longer before trying again. If the Mac keeps sending the old dimensions, the viewer retries the initial scale request once after about 1.2 seconds. No reconnect or manual toggle is needed.
- **Check the current state** in **Session settings**. **Remote quality** shows Auto, the active preset or Lossless. A saved or manual Balanced preset appears as Balanced. **Automatic encoding** turns off lossless encoding and keeps the connection preset. **Resolution → Auto · Reduced** means the Mac confirmed scaling. An automatic reduction from Balanced keeps file upload settings unchanged. Manual Balanced, Local network, Native and fixed resolution choices are respected. With combined displays or no remote scaling, push pacing still works on Macs with push support.
- **Keep control** — Manual choices and saved device presets take priority. **Use auto** restores automatic quality and selects Compatible TCP for a virtual display. The viewer never enables a virtual display or High Performance UDP automatically based on the network.

| Task | Display | Transport | Audio |
| --- | --- | --- | --- |
| View the existing desktop | Share Mac screen (default) | TCP | None |
| Resize the desktop over a TCP-only link | Virtual display | Compatible TCP (experimental) | None |
| Resize the desktop and play Mac audio | Virtual display | High perf. UDP (preview), requires two-way UDP alongside TCP | Available, muted initially |

Both virtual options request a single resizable display and may blank the physical Mac screen. Selecting **Virtual display** starts with **Compatible TCP**. Devices saved with High Performance enabled open with **High perf. UDP** selected. Changing the connection after a failure requires a new sign-in.

The toolbar keeps encryption and sharing status visible in narrow windows. When the panel is docked, Fit centers the Mac in the remaining space.

Share Mac screen uses the existing TCP connection, including TCP relays such as NPS. The Mac needs no additional software. Available features depend on its Screen Sharing service.

| Profile | Display preference |
| --- | --- |
| Balanced | Apple DCT at the original framebuffer size |
| Low bandwidth | Apple DCT with adaptive server-side scaling on a supported single display |
| Local network | Lossless Apple Zlib at full size |

With **Share Mac screen**, **Low bandwidth** caps uploads at about **4 Mb/s** (0.5 MB/s). The viewer requests a small screen refresh to estimate delay and sends less data ahead of input when replies slow down. If no matching reply arrives in about two seconds, the current item continues at a lower cap. The upload review shows the limit. Switching to Native resolution or lossless quality alone keeps it. If the Mac menu has no restore option, choose Balanced or Local network before connecting. This limit does not apply to downloads or High Performance mode.

**Using the Mac during a download** · Large transfers can delay screen updates. In **Save to Windows**, turn on **Stop on input to the Mac** to stop the batch when you click, press a key or scroll in the remote desktop. This switch starts off for each confirmation. The progress panel shows **Stop on input** when enabled. Moving the pointer alone keeps the transfer running. Data already in transit may delay the first action.

Finished items stay saved. Unfinished files and folders restart from the beginning. Reselect the same items in Finder, bring the remote window to the front, then choose **Transfer → Transfer tasks**. Select the matching items, choose **Retry items** and check the paths before confirming. Retrying replaces the Mac clipboard. Retry before exiting CorgiDesk. Temporary copies to the clipboard do not have this option.

For a 1920 × 1080 Mac, Low bandwidth initially requests 1280 × 720. Sustained slow transfers can trigger 960 × 540 and then 800 × 450. Recovery is gradual. The Mac confirms the effective size before the viewer changes pointer mapping. The Mac's own display settings stay unchanged. Choose **Mac ▾ → Native resolution** for small text. The same menu switches quality, limits the longest edge to 1280, 960 or 800 pixels and selects a display or all screens. F8 and F9 change only local zoom.

Select the encryption status to view connection details. Hover over the single-session title for display statistics. An idle screen may show 0 fps. CorgiDesk pauses automatic updates while minimized on supported Macs. Precision scrolling supports horizontal and fractional wheel movement. Alt maps to Option.

CorgiDesk handles the connection through WinSock and renders with Direct2D, using the GPU when available.

### Reading Connection details

Click **Encrypted** in the toolbar for live readings. TCP RTT measures the round trip to the TCP peer, which may be a relay. Typing latency also includes Mac processing, decoding and drawing. A dash means no reading is available.

- Share Mac screen and Compatible TCP show the time spent receiving and processing the last update. In Balanced and Low bandwidth on Macs with push support, repeated busy transfers slow requests and sustained fast transfers gradually lift the limit. With encrypted push, the viewer checks two consecutive periods of traffic. It counts small updates together even when they arrive in batches. Sustained congestion can slow the stream. Regular gaps between batches let it speed up again. Idle time alone cannot increase image detail. On a quiet desktop, keyboard and mouse input temporarily shortens long push intervals. Large transfers restore the previous limit. **Requested push interval** appears while limited. A longer interval requests fewer updates. The actual frame rate also depends on the Mac and changes on screen.
- If the Mac pushes too many Apple DCT updates or a paced Compatible TCP virtual display takes too long to update different regions, the viewer can switch to **On demand**. Look under **Screen updates** in **Connection details**. The viewer requests changes after the previous update arrives and sends input immediately. On either screen, it can briefly speed up updates when recent traffic allows, giving priority to clicks and keystrokes. Continuous push resumes when the screen settles or the connection has sustained spare capacity. At balanced quality, the viewer also checks how fast large updates sent in multiple parts arrive. If a quiet shared screen gets busy again soon after push resumes, the viewer can limit traffic sooner. You can stay connected and leave Low bandwidth as it is.
- On a shared Mac screen in Auto, you can start typing right away. Even if the first picture is slow, the viewer can speed up as you type when small updates arrive quickly. It adjusts again when you stop or the link slows down. You don’t need to toggle Low bandwidth.
- With Low bandwidth, Share Mac screen can also reduce and restore transmitted image size on Macs with scaling support. An automatic Compatible TCP session starts at an 80 ms interval if it selects Low bandwidth or the virtual display takes longer to start. It can gradually lift the limit as transfers improve. Manual Low bandwidth on a virtual display requests an interval of at least 80 ms for continuous push. Keyboard or mouse input on a quiet virtual display can temporarily lift pacing. The previous limit returns when traffic picks up or after about 1.5 seconds without input. Desktop dimensions and file upload settings stay the same.
- If a large update slows abruptly on a busy Compatible TCP virtual display, the viewer can temporarily request a 250 ms interval before that update finishes. A fast substantial update lifts this temporary limit. It also expires after about 0.6 seconds with no traffic. When congestion persists, normal rate adaptation continues. The selected preset and virtual display size stay the same.
- When sharing a 4K or larger screen, Automatic Balanced can request a picture up to 1280 pixels across if a large update arrives slowly and the next one is still slow as it arrives in parts. Input coordinates switch with the new picture after the Mac confirms its size. Manual Balanced keeps its original size.
- High Performance UDP shows received video RTP packets, estimated gaps, recovered packets, the reorder limit, assembled frames and keyframe requests (PLI). In-order packets go straight through. Repeated repairs extend the limit in steps from 12 ms up to 28 ms. Stable frames shorten it in steps. Confirmed loss resets it to 12 ms. The gap estimate counts missing sequence numbers after waiting.
- For H.264 over High Performance UDP, the viewer tries D3D11 by default. **D3D11 hardware decode** appears only after the viewer reads a decoded GPU frame. If the device is unavailable or decoding fails, **Software decode** takes over, requesting a keyframe if needed. No new login is required. HEVC shows **Media Foundation**.
- Decode time includes conversion. **GPU render** describes how Windows draws the image. Several published updates may be combined into one redraw.

### Check Retina dimensions

**Match the window**. Under **Session settings → Virtual display**, choose **Match window · Automatic Retina** or **Match window · Retina 2×**. Automatic requests 2× at 150% Windows scaling or higher. Rendering is capped at 3840 × 2160.

**How can I tell if 2× is active?** Check **Rendered size** and **Logical size** in the same menu. Both pixel dimensions must be twice their values in points. If both rows show 1600 × 900, the Mac is still using 1×. If the status reads **Paused**, use **Fixed preset** to restore the connection size. [Hardware observations](COMPATIBILITY.md#virtual-display-measurements)

After you finish resizing, the Mac may rearrange its windows. Keyboard and pointer input pause briefly during the switch. Use **Local zoom** to enlarge only the picture on Windows. If the Mac reports a different size or takes more than about four seconds to respond, matching pauses. Select a matching option again or choose **Fixed preset**. Each new connection starts with the fixed preset.

**Virtual display refresh rate**　For both Compatible TCP and High Performance UDP, beta.34 requests the refresh rate of the monitor showing the window when you connect, with a minimum of 60 Hz. Resizing or switching to Retina keeps that request. The actual frame rate depends on screen activity, the Mac, the network and local decoding. Beta.33 requests 30 Hz.

### Virtual display with Compatible TCP (experimental)

**On a 5 Mb/s NPS relay**, even a quick service response can hide limited bandwidth. Choose **Virtual display → Customize → Compatible TCP → Low bandwidth**. If already connected, choose **Session settings → Remote quality → Low bandwidth · Fixed 1280 × 720**. This exits window matching or Retina and limits file uploads without signing in again. Disable Low bandwidth from the same menu on a faster link. Finish dragging first, as resizing may rearrange windows on the Mac.

**The physical Mac display may go blank and windows may move.** Avoid using this mode when someone is working at the Mac. It needs a Mac that accepts virtual display requests. It is off by default and is not stored as a High Performance device preference.

1. Select **Virtual display**. Compatible TCP is the default. Select **Customize** to choose a picture preset. Low bandwidth, Balanced and LAN start at 1280 × 720, 1600 × 900 and 1920 × 1080 respectively. The encrypted TCP connection carries the picture. No UDP ports are needed.
2. In **Session settings → Virtual display**, choose the preset, automatic sizing or Retina 2×. Input pauses until the new layout and a complete picture arrive. **Remote quality** remains available.
3. If you see `TCP_VIRTUAL_DISPLAY`, the Mac did not confirm a single display or a complete picture in time. Choose **Share Mac screen**, verify the target and sign in again. The password is never retried automatically.
4. After you disconnect, the Mac may take a few seconds to restore its original display. If **Share Mac screen** still shows the virtual size when you reconnect, wait for the layout to settle and check the picture before interacting.

### Virtual display with High Performance UDP (preview)

Use Low bandwidth with Share Mac screen or Compatible TCP on a 5 Mb/s TCP relay. High Performance needs two-way UDP in addition to TCP. Test over a trusted LAN or routed VPN. See [Apple’s requirements](https://support.apple.com/guide/remote-desktop/apdf8e09f5a9/mac) for Apple silicon, macOS 14 or later and UDP ports 5900–5902. CorgiDesk is an independent Windows implementation using the negotiated audio and video ports.

Select **Virtual display → Customize → High perf. UDP** before connecting. CorgiDesk requests a single virtual display at 1280 × 720, 1600 × 900 or 1920 × 1080 for Low bandwidth, Balanced and Local network respectively. The physical Mac display may go blank during the session. Windows Media Foundation decodes H.264, including streams with B frames. By default, the viewer tries hardware decoding first. Open **Connection details** to see which decoder is active. The viewer also offers HEVC if a sample in the Mac's 4:4:4 format decodes locally. Ordinary HEVC playback alone does not ensure compatibility. No codec purchase is required. Hover over the left side of the toolbar to check the negotiated codec.

The local [WebView2 Runtime](https://developer.microsoft.com/microsoft-edge/webview2/) decodes AAC-ELD in the background. You do not need to open a browser or install a Mac helper. After a decoding error, the app tries to restore audio up to three times in a row. The desktop remains usable if the runtime is missing or audio is unavailable. Each new session starts muted. Choose **Session settings → Mac audio → Play Mac audio** to listen. Muting affects only local playback and leaves connection chimes unchanged.

If you see **Check Windows audio output**, connect headphones or select a speaker in Windows sound settings. Leave Mac audio on. CorgiDesk retries as more audio arrives, so you can stay connected.

A missing video decoder, a refusal or a 12-second first frame timeout ends the attempt. Choose **Share Mac screen** or **Compatible TCP** to reconnect. No automatic password retries.

**High Performance shows no picture.** Choose **Use Compatible TCP** to keep using a virtual display or **Share Mac screen** to view the original display. Both options have no Mac audio. Check the destination and enter your password again. The client never retries it automatically.

- `MEDIA_NO_UDP` means the Mac accepted High Performance but no UDP datagrams arrived before the first frame timed out. Check two-way UDP and source port translation. An echo can succeed despite port changes. The message cannot locate the loss.
- `MEDIA_NO_PICTURE` means UDP arrived but the client never displayed a frame. These may be control packets only. Check video traffic, packet loss and decoding in **Connection details**.

**The Mac ended sharing (`REMOTE_END`).** Sharing may have expired or been stopped on the Mac. Once you have permission to continue, check the destination and sign in again in the same window.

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

To rebuild a release, run `git checkout vVERSION` before configuring it. The executable is `build/CorgiDesk.exe`. The development package is written to `dist/CorgiDesk-v0.14.0-beta.34`. See CONTRIBUTING.md in the repository for tests and publishing. BUILD.txt records Windows signing status. Follow the [download verification steps](SIGNING.md) to check the signature and checksums.

CorgiDesk is an independent project licensed under [GPL version 2 or later](LICENSE). See [third-party notices](THIRD_PARTY.md).
