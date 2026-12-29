# Mac shortcuts from a Windows keyboard

[Home](README.md) · [Customize keys and mouse](USER_GUIDE.en.md#mouse-touchpad-and-keyboard) · [简体中文](SHORTCUTS.md)

Click the remote desktop first. By default **Left Ctrl = Command**, **Right Ctrl = Control** and **Alt = Option**. Use Left Ctrl+C to copy in a document and Right Ctrl+C to interrupt a command in Mac Terminal.

| Task | Windows default | What happens |
| --- | --- | --- |
| Copy / paste | Left Ctrl+C / Left Ctrl+V | With sharing off, both stay on the Mac. With cross-device copy and paste enabled, C copies to Windows and V pastes to the Mac. |
| Fetch / send text manually | F6 / F7 | Copy on the Mac before pressing F6. F7 puts Windows text on the Mac clipboard. Paste from the Mac app’s menu. |
| Toggle view only | F10 | Entering view only stops transfers and turns sharing off. Allow sharing again after regaining control. |
| Full screen / exit | F11 / Esc | F11 also exits full screen. |
| Fit / actual size | F8 / F9 | F9 maps one remote pixel to one local pixel. |
| Zoom in / out | Ctrl+wheel up / down | Zoom around the pointer in the viewer. |
| Pan | Drag with the middle button | Available when the desktop exceeds the window. |
| New tab / close current tab | F12 / Ctrl+F4 | Acts in the Windows client. |
| Next / previous tab | Ctrl+Tab / Ctrl+Shift+Tab | Check the selected Mac before pasting. |
| Focus the toolbar | Alt+Space | Choose **Focus Toolbar**. Full screen takes you there directly. |

**Text transfers** require control and sharing for this session. In public beta.9 allow clipboard and file sharing in **Transfer → Sharing settings**. The development preview also offers **Share text**. For files, allow file access and wait until files are ready before pressing Ctrl+V in Windows. [Copying details](USER_GUIDE.en.md#share-text-with-a-mac)

### Send commands to the Mac

Open **Session settings → Shortcuts → Send to Mac** and click **Send** on the desired row. These eight actions default to menu only and require control.

| Mac action | Keys sent to the Mac |
| --- | --- |
| Switch apps / Spotlight | Command+Tab / Command+Space |
| Open Force Quit / focus the menu bar | Command+Option+Esc / Control+F2 |
| Send a function key | F8, F9, F10 or F11 individually. Pressing these directly controls the viewer. |

Check a new binding with **Preview a shortcut locally**. For stuck keys, use **Session settings → Remote actions → Release keys and mouse buttons**.
