<img src="assets/icon.svg" width="72" align="right" alt="">

# CorgiDesk

[简体中文](README.zh-CN.md) · [Setup with screenshots](MAC_SETUP.en.md) · [User guide](USER_GUIDE.en.md) · [QQ group (Chinese)](https://qm.qq.com/q/b7mGGfanEk) `1138890813`

**Control your Mac from Windows.** Open each Mac in its own tab and transfer files in either direction. CorgiDesk uses macOS Screen Sharing, so there’s nothing to install on the Mac.

**[Download for Windows x64 (portable ZIP)](https://github.com/chenhm26/CorgiDesk/releases/download/v0.14.0-beta.6/CorgiDesk-v0.14.0-beta.6-windows-x64.zip)** · [v0.14.0-beta.6 release notes](https://github.com/chenhm26/CorgiDesk/releases/tag/v0.14.0-beta.6) · [Verify download](SIGNING.md)

## Connect to your Mac

Use a trusted LAN or VPN. Check the Mac’s address before signing in. CorgiDesk requires desktop encryption but cannot verify the Mac’s identity.

1. **On the Mac**, open **System Settings → General → Sharing**, turn on **Screen Sharing** and allow your account. Run `whoami` in Terminal to find your short username.
2. **On Windows**, extract the ZIP and open `CorgiDesk.exe`.
3. Enter the Mac’s IP address or hostname, your short username and your Mac login password. Click **Connect to Mac**.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/connect.dark.en.png">
  <img src="docs/connect.en.png" width="680" alt="Connection form with the Mac address, username and password fields and the Balanced profile selected">
</picture>

## Once connected

| Task | How |
| --- | --- |
| [Switch between Macs](USER_GUIDE.en.md#devices-and-multiple-sessions) | Press **F12** for a new tab and **Ctrl+Tab** to switch tabs. |
| [Copy text](USER_GUIDE.en.md#share-text-with-a-mac) | Clipboard sharing is off by default. Open **Transfer → Sharing settings**, enable clipboard sharing and click **Apply**. |
| [Transfer files and folders](USER_GUIDE.en.md#images-and-files) | With clipboard sharing on and **View only** off, open **Transfer → File manager**. |
| [Use Mac shortcuts](USER_GUIDE.en.md#connect-to-a-mac) | **Left Ctrl** acts as **Command** by default. Change bindings under **Session settings → Shortcuts**. |

[Privacy](PRIVACY.en.md) · [Report an issue](https://github.com/chenhm26/CorgiDesk/issues) · [Security](SECURITY.md) · [Build from source](USER_GUIDE.en.md#build-from-source) · [GPL-2.0-or-later](LICENSE)

Friends: [LINUX DO](https://linux.do/)

## Community & Feedback

- Questions / feature requests / device compatibility reports: [GitHub Discussions](https://github.com/chenhm26/CorgiDesk/discussions)
- Bug reports: [GitHub Issues](https://github.com/chenhm26/CorgiDesk/issues) (please include your Windows/macOS versions and steps to reproduce)

When reporting device compatibility, please include your Mac model and macOS version.
