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

## 3　Find the Mac address and short name

1. **Address** — In **System Settings → Network**, select the active Wi-Fi or Ethernet service. Open **Details → TCP/IP** and note the Mac’s IPv4 address. Leave the settings unchanged. [Apple’s TCP/IP guide](https://support.apple.com/guide/mac-help/mh14129/mac)
2. **Username** — Sign in to the Mac as the user you allowed. Press **Command + Space**, open Terminal, type `whoami` and press Return. The next line shows the short name of the current account.

<img src="docs/setup-en-3.png" width="646" alt="The Mac IP address goes in Mac address and the output of whoami goes in Username">

You can also find the [local hostname](https://support.apple.com/guide/mac-help/mchlp1177/mac) at the bottom of General → Sharing. If Windows cannot resolve a name like `mac-mini.local`, use the IP address.

## 4　Connect from Windows

Extract the portable ZIP and open **CorgiDesk.exe**. Check the destination before signing in. The client cannot verify the identity of the Mac. Use a trusted LAN or authenticated VPN.

| Field | What to enter |
| --- | --- |
| Mac address | Use your Mac’s IP address or hostname. Omit `vnc://` and any trailing slash. The default port is 5900. |
| Username | Enter the short name from step 3. |
| Password | Enter the login password for that Mac account on your PC. CorgiDesk never saves it. |

<img src="docs/setup-en-4.png" width="646" alt="Enter the three fields, choose Standard and Balanced and click Connect to Mac">

Choose **Standard** and **Balanced**, then click **Connect to Mac**. Look for the full desktop and the encryption indicator in the toolbar. Anyone at the Mac may be able to see your actions.

## Quick checks

| Problem | What to try |
| --- | --- |
| Connection timed out | Check the Mac is awake, sharing is on and its IP address is current. Guest Wi-Fi may isolate devices. |
| Sign-in failed | Check the allowed account, run `whoami` as that user on the Mac and check Caps Lock. |
| The desktop has missing areas | Standard mode attempts to fill the gaps automatically. If needed, choose **Session settings → Refresh screen**. |
| Copying text | Click **Sharing off**, enable **Share clipboard and files for this session** and click **Apply**. F6 gets Mac text and F7 sends Windows text. View only and disconnecting both turn sharing off. |

Click **Disconnect** when finished. To prevent new connections, turn off Screen Sharing on the Mac. [Shortcuts and file transfers](USER_GUIDE.en.md)
