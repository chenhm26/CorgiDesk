CorgiDesk privacy notice · 29 December 2026

You can connect without saving anything. Remember password is off by default. If you turn it on and confirm, CorgiDesk saves your password in Windows Credential Manager on this PC only after the encrypted desktop appears. CorgiDesk never uploads passwords, history, screen content, keystrokes or clipboard contents to the developer.

Linux

Linux uses the system Secret Service keyring. Saved devices and recent connections are separate. A password requires consent, confirmation, an encrypted first frame and network path information. Reuse checks the endpoint, account, network interface, local and remote IP addresses and, when available, the local neighbor’s hardware address. These checks cannot authenticate the Mac. Clearing recent connections keeps saved devices and passwords. In My Macs, use Forget password, Remove or Clear all.

Text sharing is off by default. Images and files require additional permission. Clipboard files use a private temporary directory. Files saved directly are staged in the destination. A crash can leave temporary files. Appearance, language and general shortcuts stay in your local user configuration. Per-device shortcuts are kept in the keyring and removed with the device. Nearby discovery uses Avahi on request. Tabs share a list of transfer batches in memory until you clear the records or quit. Saved files remain on disk. Updates contact GitHub. Automatic checks are off by default. If you confirm an AppImage update on exit, the app stages the download and keeps a backup of the previous file. See the bundled Linux.md for details. The following sections describe Windows.

Local history

Both history options are off by default for a new Mac. With Remember address enabled, CorgiDesk saves the hostname or IP, port and last successful connection time for reuse once the desktop appears. Remember username also saves the short name for that Mac.

Windows DPAPI encrypts up to 10 entries for the current Windows user. The default file is %LOCALAPPDATA%\CorgiDesk\history.txt. If the default folder is absent, CorgiDesk can use an existing compatible data folder without copying or merging entries. After 90 days without a successful connection, an entry is removed the next time you start CorgiDesk, open Recent or update history. Viewing the list does not extend retention.

The theme follows Windows by default and connection chimes start off. CorgiDesk saves theme, chimes, mouse and touchpad speed and direction, and pointer scaling in preferences.ini in the same folder. The file contains no connection details. Clearing history keeps these preferences. To restore defaults, close CorgiDesk and delete preferences.ini. Motion follows Windows and stays off in high contrast. The interface language choice lasts until you exit the app.

Software updates

Checks are manual by default. Opening the panel alone does not start a check. When you check or opt into startup checks, CorgiDesk reads its public GitHub release list over HTTPS. A download or automatic installation also requests the selected manifest, signature and EXE from GitHub and its file service. They can see your public IP and the requested files. Requests omit Mac addresses, accounts, passwords, device lists, history and usage records.

In preferences.ini, Updates under [Interface] stores 0 for manual, 1 for startup checks or 2 for automatic download and installation on exit. Turn off automatic checks in the update panel. Downloads wait in memory. Installation stages the file in the program folder and keeps a backup of the previous EXE. Device profiles and privacy settings are preserved.

Device profiles

When you confirm Save as device, Windows DPAPI encrypts devices.dat in the same folder for the current Windows user. It holds addresses and ports, names, groups, favorites, quality, display mode, Left Ctrl mapping, view-only preferences, last successful connection times and any usernames you choose to save. Profiles remain until deleted. They contain no passwords or sharing grants. Recent history never becomes a device automatically.

Clearing history keeps devices, passwords and favorites. Use More → Forget this Mac to remove the profile, password and history. Open sessions can continue without restoring deleted data when they end. Deleting the portable program leaves device profiles and credentials on this PC.

Saved passwords

Use this option only on a personal PC and trusted network. Confirming Remember password saves the device and username immediately. Only after the encrypted desktop appears does Windows Credential Manager store the password for your account on this PC. Others sharing the Windows account and programs running as that user may access it.

Each device has one saved account. Windows DPAPI protects devices.dat.logins, which contains the address, username, random identifier, revision and a network fingerprint. It contains no password. The fingerprint covers both ends of the live connection, the network and interface, and can include the peer hardware address on a direct LAN. Only starting a login for a selected saved device can retrieve the password. Discovery, refresh and port tests never retrieve it. These checks detect some changes but cannot authenticate the Mac. Login precedes negotiation of desktop encryption.

Change lets you use another password once. To replace the saved password, select Update and successfully open the desktop. Remove password keeps the device and username. Editing the saved host, port or account also removes the old credential. If removal fails, retry or check generic credentials starting with CorgiDesk/Desktop/ in Windows Credential Manager. Remove saved passwords before manually deleting device files.

When you open My Macs, Favorites, My devices or Recent, including at startup, or change pages, CorgiDesk makes one TCP port check for each of up to four visible entries. Existing sessions show their own status. Checks send no credentials and never log in, wake a Mac or repeat on a timer. Choose Check this page to run another check. The destination network can see connection attempts from this PC.

Find nearby Macs starts local discovery of Screen Sharing services. Leaving the list clears these results. Changes to local addresses and default routes help determine whether a session can be reused. Discovery results, port status and network change information stay in memory.

Test connection resolves the address you entered, opens the specified TCP port and reads the service greeting. The destination can see the connection attempt. The check sends no credentials or application data, does not sign in and creates no device or history entry. Close the dialog to cancel.

Picture recommendations use service response time and signs of sustained slow picture transfers in the last TCP session. These observations stay in memory in the current form. Editing the address or port clears them. A detected network change invalidates them. Typing never starts a test. A direct connection uses the existing sign-in response without an extra probe. Test results are never written to disk. Saving a device explicitly saves the selected picture preset.

After a direct encrypted LAN connection, CorgiDesk looks for the peer’s hardware address in existing Windows route and neighbor records without an extra network scan. A single reliable candidate fills the wake dialog automatically. Conflicting addresses require a choice. Detected addresses and those entered in Edit stay in memory for the current network until exit. You can clear one in Edit. Forgetting a device, detecting a network change or exiting also clears the relevant addresses.

Only Confirm wake sends a single local broadcast on UDP port 9 containing the target hardware address. Other devices on the LAN may receive it. Edits in the wake dialog apply to that request only. The app then checks the sharing port for up to 30 seconds without signing in. Check again only tests the port.

Each tab and detached window has separate permissions. Switching cancels pending pastes and tasks that depend on the clipboard. Confirmed file transfers independent of the clipboard can continue in the original session. Before closing a tab you can keep it connected or stop its transfer. Lock on leaving lasts for one session. Confirming a lock or opening the Apple menu sends keystrokes to the Mac you control.

Review and deletion

Uncheck Remember address or Remember username to remove the value from history immediately. Saved device profiles stay unchanged. Removing an address also removes its username. You can still use the text in the form for this login. In Recent, use Remove for one entry or Clear all for the entire list. Clear history before deleting the portable app. Deleting the app alone leaves history on this PC.

If CorgiDesk finds unencrypted connection history on this PC, you can encrypt and keep the entries, delete them or decide later. The 90-day period starts when you import them. Deciding later leaves the plaintext file in place and pauses saving. Open Recent to choose again.

Connections and sharing

CorgiDesk uses the system resolver for hostnames. It signs in to the selected Mac with the account you confirmed and either the password you enter or a saved password. Screen and input data flow between the two computers after desktop encryption starts.

The service test in Before leaving contacts the address you selected when you click the test button. It reads the Screen Sharing response without sending credentials. The four checkmarks stay in memory in the current tab. Blank screen or no control uses session status and counts of received pictures and Windows redraws. It saves no screenshots.

In Standard mode, if traffic stops, CorgiDesk requests a small picture over the same encrypted connection to check for a response. Selecting Windows IME sends committed characters as keystrokes without clipboard sharing. If the device and its username are saved, choosing regular Windows IME records that address, port and username in devices.dat.ime in the same folder, encrypted with DPAPI for the current Windows user. This restores the mode on your next connection to that account. Switching back to Mac input, changing the saved address or account, or forgetting the device removes the preference. Recent history alone does not store this choice. No typed content or permission to paste special characters is saved.

**Windows IME · Paste special characters** starts off. It requires an encrypted session, control access, sharing and a separate selection. If an IME selection contains a supplementary character such as 🙂 or 𠮷, an emoji presentation selector or a zero-width joiner, the entire selection replaces the Mac clipboard without further prompts. This feature leaves the Windows clipboard alone. Ordinary text still uses keystrokes. CorgiDesk sends the paste shortcut only if the text read back matches and the local viewer still has focus. Canceling cannot restore the previous clipboard. Avoid sensitive text. Turning sharing off, switching to view only or disconnecting disables this option.

Windows DPAPI encrypts saved shortcuts for the current Windows user in shortcuts.dat in the same folder. PC defaults contain actions and their bindings. A saved Mac’s separate settings also contain its address and port. Accounts at the same address and port share the override. When you forget a device or change its address, CorgiDesk tries to remove its override. Close the app and delete shortcuts.dat to reset all bindings. Local preview sends no test combination to the Mac and records no typing history. Shortcut settings do not grant sharing permissions.

Send text requires sharing. The preview stays on this PC. Confirming replaces the Mac clipboard and pastes only after verification while the viewer is still focused. Cancelling the paste does not restore the previous Mac clipboard.

With images and files allowed, cross-device shortcuts and Left Ctrl to Command enabled, pressing the paste shortcut gives priority to files, then text, then bitmaps. Sending a screenshot replaces the Mac clipboard. CorgiDesk checks the image returned by the Mac before requesting a single paste. Cancelling a paste does not restore the previous contents. Images never sync automatically.

Turning sharing on does not read either clipboard. When you use the cross-device copy shortcut, the app requests the Mac clipboard before and after copying. Windows may receive the previous Mac contents, including other formats returned alongside text. The first response is used only for comparison. It never replaces the Windows clipboard or starts a file download. The app keeps the type and hashes of text or Finder items in memory only until the check finishes or is cancelled. If a second check still shows no change, Windows keeps its clipboard. The app cannot tell which Mac app made a concurrent change.

Connection details can show versions, steps, mode, error category and performance numbers. Copy summary replaces the Windows clipboard with the previewed text. CorgiDesk never sends this summary automatically. Display settings for reconnection stay in memory in the current window.

Cross-device sharing starts off and applies only to the current connection in its tab. Share text allows text transfers only. Transferring content can replace the destination clipboard. The Mac can return images or rich text alongside plain text in a single response. Text mode uses only the plain text, skips Finder file selections and does not start a file download. Images and files require separate permission. The devices check which transfers they support without exchanging clipboard contents. You can opt in on the connection form or open settings with the arrow beside the sharing status on the viewer toolbar. Enabling sharing alone does not read or send clipboard contents. Sharing stays off when native Mac clipboard support is unavailable. View only immediately stops sharing and related transfers. Returning to control requires a new grant to share again. Opening sharing settings leaves confirmed transfers running.

Images, files and folders require an encrypted session. When you select, drop or paste items, CorgiDesk scans names, paths, sizes and subfolders locally, including hidden items. After you confirm, it sends the destination path, folder structure, names and content to the Mac. Cancellation or disconnection can leave partial items on the Mac.

When you drop files onto a supported Mac, CorgiDesk first sends the release position, drag events and a fixed placeholder file URL. The Mac can then return the destination folder. This moves the Mac pointer and may change the active window even if you later cancel the transfer. The placeholder contains no actual filenames, paths or file contents.

Uploads and direct saves have an in-memory task list. It includes device name, address, port, account, paths, status, staging paths where cleanup failed and file metadata for retries, even when you do not save your address or username. SHA-256 hashes of upload blocks stay in local memory for content checks. All windows in this instance can display the list. Disconnecting or deleting a profile leaves the list intact. Use Clear batch in View tasks to remove one batch or exit to clear the list. Saved copies and any remaining staging files stay in place.

Getting Finder selections in File manager and retrying downloads replace the Mac clipboard with paths. Retries require you to check the paths again. CorgiDesk never retries automatically.

When you press Left Ctrl+C in Finder, CorgiDesk requests file addresses and content. If only names and icons are available, it sends Option + Command + C and checks the paths against your selection before downloading. Copy files and folders from Finder, Send copied items to selected Finder folder, and Use selection also send this shortcut and ask you to review the paths. These path requests replace the Mac clipboard contents.

For clipboard downloads, CorgiDesk creates a separate Clip- folder in the local data folder described above. Once started, downloads continue when you switch apps or tabs or minimize the window. CorgiDesk puts the top-level paths on the Windows clipboard only when the full batch is ready and the clipboard has not changed. Replacing the clipboard or exiting normally clears the cache. Save items copied in Finder stages each file or folder in your chosen directory and renames it on completion. CorgiDesk attempts to clean up incomplete items on cancellation or failure. A crash or files in use can leave cached data behind. Completed saves and pasted copies remain.

High performance uses encrypted UDP for video and system sound and may blank the physical Mac display. Each new session starts muted. Muting stops local playback but audio may still arrive. Standard mode receives no audio.

When you choose to match the virtual display to the window, CorgiDesk uses the window size and Windows display scaling to calculate logical and rendered dimensions. It sends both sizes to the Mac, which may rearrange windows.

On receiving High Performance audio, the app starts a hidden local WebView2 instance. Only audio is passed to the embedded decoding page, which does not visit external websites. Each connection has its own decoder page that closes on disconnect. To speed up reconnection, the app also keeps one hidden blank page after audio first decodes successfully. This page receives no session content and closes about 15 seconds after the last audio session ends or when the app exits. Each instance temporarily extracts its loader to the local data folder described above and removes it on normal close. WebView2 retains runtime data in the WebView2 subfolder. Runtime updates and diagnostics are governed by Microsoft and system settings.

Anyone using the same Windows account may see saved entries. CorgiDesk cannot verify the identity of the Mac. Check its address and use a trusted LAN or authenticated VPN. The protocol negotiates desktop encryption after account sign-in. If encryption is unavailable or negotiation fails, the viewer disconnects before exchanging screen, input or clipboard content.

Use GitHub Issues for ordinary questions. Follow SECURITY.md to report security concerns privately. Omit real addresses, logins, passwords, history files, device files and sensitive screenshots.
