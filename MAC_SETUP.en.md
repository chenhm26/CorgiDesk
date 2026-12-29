# Connect to your Mac from Windows

[简体中文](MAC_SETUP.md) · [Home](README.md) · [Verify downloads](SIGNING.md)

Use a Mac you have permission to control. Keep it awake and put both computers on the same trusted local network. Screen Sharing is built into macOS. You can follow these illustrations offline by clicking **Setup guide** in CorgiDesk.

The pictures use sample values. The exact layout varies by macOS version.

## 1　Find Screen Sharing

On the Mac, open the Apple menu and choose **System Settings → General → Sharing**. Click the circled **ⓘ** beside Screen Sharing.

<img src="docs/setup-en-1.png" width="646" alt="Sharing under General with the info button beside Screen Sharing highlighted">

Remote Management and Screen Sharing cannot run together. Check whether you can turn off Remote Management before proceeding. On a managed Mac, ask your administrator. [Apple’s Screen Sharing guide](https://support.apple.com/guide/mac-help/mh11848/mac)

## 2　Allow your Mac account

Turn on **Screen Sharing**. Under **Allow access for**, select **Only these users**. If your Mac user is missing, click **+**, pick the user and click **Select**. Click **Done**.

<img src="docs/setup-en-2.png" width="646" alt="Screen Sharing is on, Only these users is selected and the plus button adds an account">

Use the Mac account password. Leave the separate VNC password and open permission requests off. Sharing allows remote control of the desktop. You can turn it off here when finished.

## 3　Find the Mac from Windows

Connecting from another network or a phone hotspot? [Use the Mac’s Tailscale address](TAILSCALE.en.md).

Extract the ZIP and open **CorgiDesk.exe**. On the same trusted LAN, choose **Find nearby Macs** on the form or under **Devices**. Check the name, host and port before selecting a Mac. This fills in the address. You still enter the short name and password. For duplicate names, check on the Mac first.

1. **Empty list or another network** — Press Esc to return to the form. On the Mac, open **System Settings → Network**, select the active Wi-Fi or Ethernet service and open **Details → TCP/IP**. Enter that Mac’s IPv4 address on Windows. [Apple’s TCP/IP guide](https://support.apple.com/guide/mac-help/mh14129/mac)
2. **Username** — Sign in to the Mac as the user you allowed. Press **Command + Space**, open Terminal, type `whoami` and press Return. The next line shows the short name of the current account.

<img src="docs/setup-en-3.png" width="646" alt="Enter the IP in Mac address and the result of whoami in Mac short name">

You can also find the [local hostname](https://support.apple.com/guide/mac-help/mchlp1177/mac) at the bottom of General → Sharing. If Windows cannot resolve a name like `mac-mini.local`, use the IP address.

## 4　Connect from Windows

Use a trusted LAN or authenticated VPN. If **Test connection** appears after you enter an address, you can check the service before typing a password. A reachable port or matching response cannot verify a Mac’s identity or confirm account permissions.

| Field | What to enter |
| --- | --- |
| Mac address | Use your Mac’s IP address or hostname. Omit `vnc://` and any trailing slash. The default port is 5900. |
| Mac short name | Enter the result of `whoami` from step 3. |
| Password | Enter the password you use to sign in to that Mac account. You can connect without saving it. |

If you see **Remember password**, it’s off by default. Leave it off if you share your Windows account. When you select it and confirm, CorgiDesk saves the device and username immediately. It saves the password in Windows Credential Manager on this PC only after the encrypted desktop appears. To keep the device but delete the password, select the device and choose **Remove password**. See the [privacy notice](PRIVACY.en.md).

<img src="docs/setup-en-4.png" width="646" alt="Enter the three fields, keep Share Mac screen and automatic picture quality and click Connect to Mac">

Nearby Macs start in **View only**. Check the target and clear that option if you need keyboard and mouse control. Keep **Share Mac screen** and **Auto**, then click **Connect to Mac**. Look for the full desktop and the encryption indicator in the toolbar. Anyone at the Mac may be able to see your actions.

## Copy and disconnect

- **Copy within the Mac.** Leave sharing off and use Left Ctrl+C and Left Ctrl+V.
- **Move text between computers.** Click **Share text** (**Text** in a narrow window). Select text on the Mac and press Left Ctrl+C to bring it to Windows, or copy on Windows and press Left Ctrl+V on the Mac.
- **Bring back a file.** If only text is enabled, open **Transfer → Sharing settings**, select **Also allow images and files this session** and click **Apply**. Select the file in Finder, press Left Ctrl+C, wait until the file is ready and press Ctrl+V in a Windows folder.
- **Before leaving.** Disconnecting does not automatically lock the Mac. If needed, choose **Session settings → Remote actions → Request screen lock** while you have control. Confirm the lock screen before clicking **Disconnect**. View only cannot request a lock. To stop new connections, turn off Screen Sharing on the Mac.

## Quick checks

| Problem | What to try |
| --- | --- |
| Host not found | Check spelling or enter the IP. Discovery can fail on guest Wi-Fi, across networks or over VPN. |
| Port unreachable or timed out | Wake the Mac. Check Screen Sharing, address, port and firewall. Keep port 5900 off the public internet. |
| Incompatible service or early close | Stop before entering credentials. Check that the host and port lead to built-in Mac Screen Sharing. |
| Sign-in failed | Check the allowed account, run `whoami` as that user on the Mac and check Caps Lock. |
| The desktop has missing areas | Standard mode attempts to fill the gaps automatically. If needed, choose **Session settings → Refresh screen**. |
| Connected but cannot control the Mac | Check **Session settings → View only**. After turning it off, enable sharing again if you need to copy between computers. |

[Shortcuts and file transfers](USER_GUIDE.en.md)
