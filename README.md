<img src="assets/icon.svg" width="72" align="right" alt="">

# CorgiDesk

[简体中文](README.zh-CN.md) · [Setup with screenshots](MAC_SETUP.en.md) · [User guide](USER_GUIDE.en.md) · [QQ group (Chinese)](https://qm.qq.com/q/b7mGGfanEk) `1138890813`

**Use your Windows keyboard and mouse with a Mac mini, even without a monitor attached to the Mac.** Turn on macOS Screen Sharing and unzip CorgiDesk on Windows. Nothing to install on the Mac and no CorgiDesk account required.

**[Download for Windows x64 (portable ZIP)](https://github.com/chenhm26/CorgiDesk/releases/download/v0.14.0-beta.33/CorgiDesk-v0.14.0-beta.33-windows-x64.zip)** · [v0.14.0-beta.33 release notes](https://github.com/chenhm26/CorgiDesk/releases/tag/v0.14.0-beta.33) · [Verify download](SIGNING.md)

**Linux x86_64** · [DEB · Debian 12](https://github.com/chenhm26/CorgiDesk/releases/download/v0.14.0-beta.33/CorgiDesk-v0.14.0-beta.33-linux-x86_64.deb) · [AppImage](https://github.com/chenhm26/CorgiDesk/releases/download/v0.14.0-beta.33/CorgiDesk-v0.14.0-beta.33-linux-x86_64.AppImage) · [Install and verify](docs/Linux.md#english)

Use the AppImage on Ubuntu 24.04. Linux now supports file and folder transfers, multiple windows, virtual displays, remote audio and optional password storage in the system keyring. [Linux guide](docs/Linux.md#english)

CorgiDesk is free and open source. No purchase or activation is required. Get official downloads from [GitHub Releases](https://github.com/chenhm26/CorgiDesk/releases). Paid third-party services are independent of the project.

The EXE has no Windows code signature. You may see a [SmartScreen warning](SIGNING.md#smartscreen-on-windows).

| Your setup | [Compatibility checks](COMPATIBILITY.md#english) on one Mac mini running macOS 27.3 |
| --- | --- |
| Windows 10 / Windows 11 x64 | Both passed sign-in, reconnect and simulated Chinese input on a beta.9 preview. A small file also made a round trip on Windows 11. |
| Intel Macs, other macOS major versions | Untested. Physical displays with mixed scaling also need testing. |

**[beta.31 local preview measurements](COMPATIBILITY.md#virtual-display-measurements)** · A small animation averaged **29.9 fps** on a private-network TCP virtual display at 1600 × 900 (1×). Median feedback for 30 clicks was **103.1 ms**. Separately, Retina 2× worked at 1280 × 720 points (2560 × 1440 pixels) but failed at 800 × 450 points.

[Connect over Tailscale](TAILSCALE.en.md) · [Lock, sleep and restart](AWAY.en.md) · [Keyboard shortcuts](SHORTCUTS.en.md)

**30-second demo** · Edit a cycling plan on the Mac and bring it back to Windows. The demo uses sample data and illustrates the final paste in File Explorer.

<img src="docs/first-session.gif" width="820" alt="Connect to a saved Mac, share text only, paste the plan, change the time to 10:00 and save. Allow files for this session, then copy Ride.txt back to Windows.">

**Trying this for the first time?** We’re looking for 5–10 people to try connecting, viewing the desktop and disconnecting in five minutes. [Tell us what worked or where you stopped](https://github.com/chenhm26/CorgiDesk/issues/new?template=first_connection.md). Include the app version, Windows version, Mac chip and macOS version. Leave out addresses and credentials.

## Connect from Windows

Use a trusted LAN or VPN. Check the Mac’s address before signing in. CorgiDesk requires desktop encryption but cannot verify the Mac’s identity.

1. **On the Mac**, open **System Settings → General → Sharing**, turn on **Screen Sharing** and allow your account. Run `whoami` in Terminal to find your short username.
2. **On Windows**, extract the ZIP and open `CorgiDesk.exe`. On the same LAN, choose **Find nearby Macs**. You can also enter a hostname or IP address and use **Test connection** before entering credentials.
3. **Check the target**, then enter the Mac short name and login password. Nearby Macs start in **View only**. Clear that option for keyboard and mouse control and click **Connect to Mac**.

**Before you leave**, confirm that the Mac is locked. Disconnecting can leave it unlocked, even after a view-only session.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/connect.dark.en.png">
  <img src="docs/connect.en.png" width="680" alt="Windows sign-in screen with the address, Mac short name and password on the left and View only on the right">
</picture>

## Using the Windows toolbar

To follow the Windows demo, start with sharing off.

1. Click **Share text** in the toolbar. Copy the text on Windows and press **Left Ctrl + V** in a Mac document. Edit it and press **Left Ctrl + S** to save.
2. Click the arrow next to **Text on**, select **Also allow images and files this session**, then click **Apply**.
3. Select `Ride.txt` in Finder and press **Left Ctrl + C**. Wait for the file to be ready, then press **Ctrl + V** in a Windows folder.

| Task | How |
| --- | --- |
| [Switch between Macs](USER_GUIDE.en.md#devices-and-multiple-sessions) | Press **F12** for a new tab and **Ctrl+Tab** to switch tabs. |
| [Copy text](USER_GUIDE.en.md#share-text-with-a-mac) | Click **Share text** for this session. Images and files require separate permission. |
| [Transfer files and folders](USER_GUIDE.en.md#images-and-files) | Clear **View only**, allow files in **Sharing settings**, then open **Transfer → File manager**. |
| [Use Mac shortcuts](SHORTCUTS.en.md) | **Left Ctrl** acts as **Command** by default. Change bindings under **Session settings → Shortcuts**. |

<details>
<summary>Which connection fits my setup?</summary>

| Your setup | Option |
| --- | --- |
| Windows to Mac on a trusted LAN or VPN | **CorgiDesk** connects directly to built-in Screen Sharing with Windows text input and two-way file transfers. |
| Mac to Mac | Use the [macOS Screen Sharing app](https://support.apple.com/guide/mac-help/mh14066/mac). |
| RealVNC Server already installed on the Mac | Use [RealVNC Viewer](https://help.realvnc.com/hc/en-us/articles/360002712837-Additional-setup-steps-required-for-RealVNC-Connect-on-macOS) and check the server’s macOS permissions. |
| Remote devices include Windows, Mac and Linux | Consider [Sunlogin’s cross-platform clients](https://sunlogin.oray.com/news/57301.html). CorgiDesk connects to Macs only. |

</details>

[Privacy](PRIVACY.en.md) · [Report an issue](https://github.com/chenhm26/CorgiDesk/issues) · [Security](SECURITY.md) · [Build from source](USER_GUIDE.en.md#build-from-source) · [GPL-2.0-or-later](LICENSE)

Friends: [LINUX DO](https://linux.do/)

## Community & Feedback

- Questions / feature requests / device compatibility reports: [GitHub Discussions](https://github.com/chenhm26/CorgiDesk/discussions)
- Bug reports: [GitHub Issues](https://github.com/chenhm26/CorgiDesk/issues) (please include your Windows or Linux version, macOS version and steps to reproduce)

When reporting device compatibility, please include your Mac model and macOS version.
