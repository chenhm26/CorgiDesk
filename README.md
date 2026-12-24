<img src="assets/icon.svg" width="72" align="right" alt="">

# CorgiDesk

[简体中文](README.zh-CN.md) · [Setup with screenshots](MAC_SETUP.en.md) · [User guide](USER_GUIDE.en.md) · [QQ group (Chinese)](https://qm.qq.com/q/b7mGGfanEk) `1138890813`

**Use your Windows keyboard and mouse with a Mac mini, even without a monitor attached to the Mac.** Turn on macOS Screen Sharing and unzip CorgiDesk on Windows. Nothing to install on the Mac and no CorgiDesk account required.

**[Download for Windows x64 (portable ZIP)](https://github.com/chenhm26/CorgiDesk/releases/download/v0.14.0-beta.6/CorgiDesk-v0.14.0-beta.6-windows-x64.zip)** · [v0.14.0-beta.6 release notes](https://github.com/chenhm26/CorgiDesk/releases/tag/v0.14.0-beta.6) · [Verify download](SIGNING.md)

The EXE has no Windows code signature. You may see a [SmartScreen warning](SIGNING.md#smartscreen-on-windows). Check [tested configurations](COMPATIBILITY.md#english) before you start.

[Linux x86_64 preview](docs/Linux.md#english) · Build from source for X11 or Wayland. Standard sessions support keyboard, mouse, text and images.

<img src="docs/first-session.gif" width="820" alt="30-second walkthrough. Enable sharing, copy a Chinese cycling plan from Windows to the Mac, edit the time, then copy Ride.txt back to Windows.">

**Trying this for the first time?** We’re looking for 5–10 people to try connecting, viewing the desktop and disconnecting in five minutes. [Tell us what worked or where you stopped](https://github.com/chenhm26/CorgiDesk/issues/new?template=first_connection.md). Include the app version, Windows version, Mac chip and macOS version. Leave out addresses and credentials.

## Connect to your Mac

Use a trusted LAN or VPN. Check the Mac’s address before signing in. CorgiDesk requires desktop encryption but cannot verify the Mac’s identity.

1. **On the Mac**, open **System Settings → General → Sharing**, turn on **Screen Sharing** and allow your account. Run `whoami` in Terminal to find your short username.
2. **On Windows**, extract the ZIP and open `CorgiDesk.exe`. On the same LAN choose **Devices → Find nearby Macs**, or use **Find nearby Macs** directly if it appears on the form. For manual entry, press Esc and enter a hostname or IP address.
3. **Check the target**, then enter the Mac short name and login password. Nearby Macs start in **View only**. Clear that option for keyboard and mouse control and click **Connect to Mac**.

The images show the development preview. The public build offers discovery under Devices and lacks the separate Test connection button.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/connect.dark.en.png">
  <img src="docs/connect.en.png" width="680" alt="Connection form with the Mac address, username and password fields and the Balanced profile selected">
</picture>

## Once connected

To follow the demo, enable **Share clipboard and files**. Copy text on Windows, then press **Left Ctrl + V** in a Mac document. Edit and save it. Select the file in Finder and press **Left Ctrl + C**. Wait for the file to be ready, then press **Ctrl + V** in a Windows folder.

| Task | How |
| --- | --- |
| [Switch between Macs](USER_GUIDE.en.md#devices-and-multiple-sessions) | Press **F12** for a new tab and **Ctrl+Tab** to switch tabs. |
| [Copy text](USER_GUIDE.en.md#share-text-with-a-mac) | Clipboard sharing is off by default. Open **Transfer → Sharing settings**, enable clipboard sharing and click **Apply**. |
| [Transfer files and folders](USER_GUIDE.en.md#images-and-files) | With clipboard sharing on and **View only** off, open **Transfer → File manager**. |
| [Use Mac shortcuts](USER_GUIDE.en.md#connect-to-a-mac) | **Left Ctrl** acts as **Command** by default. Change bindings under **Session settings → Shortcuts**. |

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
- Bug reports: [GitHub Issues](https://github.com/chenhm26/CorgiDesk/issues) (please include your Windows/macOS versions and steps to reproduce)

When reporting device compatibility, please include your Mac model and macOS version.

## Community & Feedback

- Questions / feature requests / device compatibility reports: [GitHub Discussions](https://github.com/chenhm26/CorgiDesk/discussions)
- Bug reports: [GitHub Issues](https://github.com/chenhm26/CorgiDesk/issues) (please include your Windows/macOS versions and steps to reproduce)

When reporting device compatibility, please include your Mac model and macOS version.
