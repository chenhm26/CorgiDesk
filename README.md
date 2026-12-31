<img src="assets/icon.svg" width="72" align="right" alt="">

# CorgiDesk

[简体中文](README.zh-CN.md) · [Setup with screenshots](MAC_SETUP.en.md) · [User guide](USER_GUIDE.en.md) · [QQ group (Chinese)](https://qm.qq.com/q/b7mGGfanEk) `1138890813`

**Control a Mac mini from Windows or Linux, even when the Mac has no monitor.** Turn on Screen Sharing on the Mac to use your keyboard and mouse and transfer files. No Mac installation or CorgiDesk account is required.

**[Download for Windows x64 (portable ZIP)](https://github.com/chenhm26/CorgiDesk/releases/download/v0.14.0-beta.34/CorgiDesk-v0.14.0-beta.34-windows-x64.zip)** · [v0.14.0-beta.34 release notes](https://github.com/chenhm26/CorgiDesk/releases/tag/v0.14.0-beta.34) · [Verify download](SIGNING.md)

**Linux x86_64** · [DEB · Debian 12](https://github.com/chenhm26/CorgiDesk/releases/download/v0.14.0-beta.34/CorgiDesk-v0.14.0-beta.34-linux-x86_64.deb) · [AppImage](https://github.com/chenhm26/CorgiDesk/releases/download/v0.14.0-beta.34/CorgiDesk-v0.14.0-beta.34-linux-x86_64.AppImage) · [Install and verify](docs/Linux.md#english)

**Linux beta.34** fixes AppImage startup on Ubuntu 22.04 and a file manager dialog that could get stuck when reading a Finder selection on a second display at 150% scale. [Test coverage](COMPATIBILITY.md#linux-tests)

CorgiDesk is free and open source. No purchase or activation is required. Get official downloads from [GitHub Releases](https://github.com/chenhm26/CorgiDesk/releases). Paid third-party services are independent of the project.

The EXE has no Windows code signature. You may see a [SmartScreen warning](SIGNING.md#smartscreen-on-windows).

[Across networks on beta.33](COMPATIBILITY.md#virtual-display-measurements)　Windows 11 connected directly over Tailscale to an unlocked M6 Mac mini. On a 1600 × 900 High Performance UDP virtual display, a small 30 Hz animation averaged **29.0 fps**. Median feedback for 30 key presses was **143.3 ms**. Frame rates on physical Macs with beta.34 remain unverified.

<details>
<summary>Windows 10 and Windows 11 tests, network conditions and compatibility</summary>

**[Across networks on public beta.33](COMPATIBILITY.md#virtual-display-measurements)**　Windows 11 x64 connected directly over Tailscale to an M6 Mac mini running macOS 27.3.1. Both used Ethernet on separate networks.

| Mode | Small animation over 30 s | Median feedback for 30 key presses |
| --- | ---: | ---: |
| Compatible TCP virtual display · Started locked | 26.7 fps | 109.8 ms |
| High Performance UDP virtual display · Started locked | 28.9 fps | 142.1 ms |
| High Performance UDP virtual display · Unlocked | 29.0 fps | 143.3 ms |
| Share Mac screen · Unlocked locally, 3840 × 2160 | 27.8 fps | 79.3 ms |
| Share Mac screen · Two earlier runs at 1920 × 1080 | 3.2 fps / 22.3 fps | 81.5 ms / 68.6 ms |

We counted visible changes in a bar’s position on Windows. The bar moved at a target of 30 Hz. All virtual displays in the table ran at 1600 × 900. Both UDP follow-ups completed. Earlier sessions stalled after unlock. If this happens, switch manually to Compatible TCP. Load and display layout varied between runs. We also verified a **3840 × 2160** Retina 2× virtual display over Compatible TCP. We checked only its size.

[Connect over Tailscale](TAILSCALE.en.md) · [Lock, sleep and restart](AWAY.en.md) · [Keyboard shortcuts](SHORTCUTS.en.md) · [Compare TigerVNC, RealVNC and UU Remote](COMPATIBILITY.md#choosing-a-client)

| Tested setup | [Other checks on the same M6 Mac mini](COMPATIBILITY.md#english) |
| --- | --- |
| Windows 11 x64 · macOS 27.3 | On public beta.33, Share Mac screen showed the first picture in **1.217 s** and reconnected in **0.776 s**, excluding unlock time. Chinese input and a small file round trip worked. |
| Windows 10 x64 · macOS 27.3.1 | On public beta.33, **Test connection** received a Mac Screen Sharing response over a wired LAN. Sign-in and the first picture were untested. |
| Windows 10 x64 · macOS 27.3 | A beta.9 local preview passed sign-in, reconnect and simulated Chinese input. |

</details>

**Disconnecting can leave the Mac unlocked.** Request a lock first and verify the result.

[Report your setup and result](https://github.com/chenhm26/CorgiDesk/discussions/2). We're looking for Intel Macs, MacBooks and other macOS versions. Failed connections help too.

**30-second demo · Control a Mac from Windows and bring a photo back to Linux**

<img src="docs/first-session.gif" width="820" alt="A Windows user connects to a simulated Mac, types a meeting place in Chinese and saves it with Ctrl + S. On Linux, the user retrieves a mountain photo and pastes it into an Inkscape poster.">

Type in Chinese with your Windows keyboard and press **Left Ctrl + S** to save. On Linux, choose **Transfer → Get Mac image**, then press **Ctrl + V** in your local editor.

The beta.34 clients connect to a simulated Mac. In the Linux clip, text, image and file sharing are on. The photo is already on the Mac clipboard.

**First time here?** Try connecting, identifying the desktop and disconnecting on your own in five minutes. You can also use the [first connection form](https://github.com/chenhm26/CorgiDesk/issues/new?template=first_connection.md). One report is enough. Omit addresses, credentials, logs and screenshots.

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

On Windows, start with text sharing and allow files only when you need them.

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
