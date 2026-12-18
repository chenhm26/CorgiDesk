CorgiDesk privacy notice · 18 December 2026

You can connect without saving anything. CorgiDesk never saves your login password or uploads your history, screen, keystrokes or clipboard contents to the developer.

Local history

Both options start off for a new Mac. With Remember address enabled, CorgiDesk saves the hostname or IP, port and last successful connection time for reuse once the desktop appears. Remember username also saves the short name for that Mac.

Windows DPAPI encrypts up to 10 entries for the current Windows user. The default file is %LOCALAPPDATA%\CorgiDesk\history.txt. If the default folder is absent, CorgiDesk can use an existing compatible data folder without copying or merging entries. After 90 days without a successful connection, an entry is removed the next time you start CorgiDesk, open Recent or update history. Viewing the list does not extend retention.

Theme and motion follow Windows by default. When you change the theme, motion or connection chimes, CorgiDesk saves your choices in preferences.ini in the same folder. This file contains no connection details. Clearing history keeps these preferences. To restore defaults, close CorgiDesk and delete preferences.ini.

Device profiles

When you confirm Save as device, Windows DPAPI encrypts devices.dat in the same folder for the current Windows user. It holds addresses and ports, names, groups, favorites, quality, display mode, Left Ctrl mapping, view-only preferences, last successful connection times and any usernames you choose to save. Profiles remain until deleted. They contain no passwords or sharing grants. Recent history never becomes a device automatically.

Clearing history keeps devices and favorites. Use Edit to remove a device username or More → Forget this Mac to remove the profile and its history. Open sessions can continue without restoring deleted data when they end. Deleting the portable program leaves device profiles on this PC.

Find nearby Macs starts local network discovery of Screen Sharing services. Leaving the list discards results. Check this page attempts TCP connections to the listed addresses without sending credentials. An in-memory counter of local address and default route changes helps determine whether a session can be reused. Discovery results, reachability checks and this counter are never saved to the device file.

Each tab and detached window has separate permissions. Switching cancels pending pastes and tasks that depend on the clipboard. Confirmed file transfers independent of the clipboard can continue in the original session. Before closing a tab you can keep it connected or stop its transfer.

Review and deletion

Uncheck an option on the connection form to remove the value from history immediately. Saved device profiles stay unchanged. Removing an address also removes its username. You can still use the text in the form for this login. In Recent, use Remove for one entry or Clear all for the entire list. Clear history before deleting the portable app. Deleting the app alone leaves history on this PC.

If CorgiDesk finds unencrypted connection history on this PC, you can encrypt and keep the entries, delete them or decide later. The 90-day period starts when you import them. Deciding later leaves the plaintext file in place and pauses saving. Open Recent to choose again.

Connections and sharing

CorgiDesk uses the system resolver for hostnames and your credentials to sign in to the selected Mac. It exchanges screen and input data with the Mac.

In Standard mode, if traffic stops, CorgiDesk requests a small picture over the same encrypted connection to check for a response. The optional Windows IME sends committed characters as keystrokes without clipboard sharing. This option resets on disconnect.

Shortcut assignments apply to the current session only. Send text requires sharing. The preview stays on this PC. Confirming replaces the Mac clipboard and pastes only after verification while the viewer is still focused. Cancelling the paste does not restore the previous Mac clipboard.

Connection details can show versions, steps, mode, error category and performance numbers. Copy summary replaces the Windows clipboard with the previewed text. CorgiDesk never sends this summary automatically. Display settings for reconnection stay in memory in the current window.

Clipboard sharing starts off and resets to off on disconnect. The two devices check for clipboard and file transfer support at connection time without exchanging clipboard contents. You can opt in at sign-in or switch sharing on or off under Clipboard in the viewer toolbar. Copy and paste can transfer content between devices only while sharing is on. Sharing stays off if the Mac does not offer its native clipboard.

Images, files and folders require an encrypted session. When you select, drop or paste items, CorgiDesk scans names, paths, sizes and subfolders locally, including hidden items. After you confirm, it sends the destination path, folder structure, names and content to the Mac. Cancellation or disconnection can leave partial items on the Mac.

Uploads and direct saves have an in-memory task list. It includes device name, address, port, account, paths, status, staging paths where cleanup failed and file metadata for retries, even when you do not save your address or username. SHA-256 hashes of upload blocks stay in local memory for content checks. All windows in this instance can display the list. Disconnecting or deleting a profile leaves the list intact. Use Clear batch in View tasks to remove one batch or exit to clear the list. Saved copies and any remaining staging files stay in place.

Getting Finder selections in File manager and retrying downloads replace the Mac clipboard with paths. Retries require you to check the paths again. CorgiDesk never retries automatically.

When you press Left Ctrl+C in Finder, CorgiDesk requests file addresses and content. If only names and icons are available, it sends Option + Command + C and checks the paths against your selection before downloading. Copy files and folders from Finder, Send copied items to selected Finder folder, and Use selection also send this shortcut and ask you to review the paths. These path requests replace the Mac clipboard contents.

For clipboard downloads, CorgiDesk creates a separate Clip- folder in the local data folder described above. It puts the top-level paths on the Windows clipboard once the full batch is ready. Replacing the clipboard or exiting normally clears the cache. Save items copied in Finder stages each file or folder in your chosen directory and renames it on completion. CorgiDesk attempts to clean up incomplete items on cancellation or failure. A crash or files in use can leave cached data behind. Completed saves and pasted copies remain.

High Performance uses encrypted UDP for video and system sound and may blank the physical Mac display. Mute stops local playback. Standard mode receives no audio.

On receiving High Performance audio, the app starts a hidden local WebView2 instance. Only audio is passed to its embedded decoding page, which does not visit external websites. The app temporarily extracts the loader to the local data folder described above and removes it when the audio session closes normally. WebView2 retains runtime data in the WebView2 subfolder. Runtime updates and diagnostics are governed by Microsoft and system settings.

Anyone using the same Windows account may see saved entries. CorgiDesk cannot verify the identity of the Mac. Check its address and use a trusted LAN or authenticated VPN. The protocol negotiates desktop encryption after account sign-in. If encryption is unavailable or negotiation fails, the viewer disconnects before exchanging screen, input or clipboard content.

Use GitHub Issues for ordinary questions. Follow SECURITY.md to report security concerns privately. Omit real addresses, logins, passwords, history files, device files and sensitive screenshots.
