<img src="assets/icon.svg" width="72" align="right" alt="">

# CorgiDesk · 柯基远程桌面

[English](README.md) · [图文连接教程](MAC_SETUP.md) · [使用手册](USER_GUIDE.md) · [加入 QQ 交流群](https://qm.qq.com/q/b7mGGfanEk)（群号 `1138890813`）

**用 Windows 的键盘和鼠标操作 Mac mini。** Mac 不接显示器也能用。开启系统自带的「屏幕共享」即可，Mac 端无需安装软件。Windows 端解压即用，无需注册。

**[下载 Windows x64 免安装版（ZIP）](https://github.com/chenhm26/CorgiDesk/releases/download/v0.14.0-beta.6/CorgiDesk-v0.14.0-beta.6-windows-x64.zip)** · [v0.14.0-beta.6 发布说明](https://github.com/chenhm26/CorgiDesk/releases/tag/v0.14.0-beta.6) · [验证下载](SIGNING.md)

EXE 暂无 Windows 数字签名，首次运行可能出现 SmartScreen 提示。[如何核对下载](SIGNING.md#smartscreen-提示) · [实测兼容性](COMPATIBILITY.md)

[Linux x86_64 桌面预览版](docs/Linux.md)可从源码构建，适用于 X11 和 Wayland。标准模式支持键鼠操作和文字、图片共享。

<img src="docs/first-session.gif" width="820" alt="30 秒操作示意。开启本次共享，从 Windows 复制周末骑行计划，粘贴到 Mac，把集合时间改为十点，最后把 Ride.txt 复制回 Windows。">

**想请 5–10 位新用户试一次。** 5 分钟内能自己连上、看到桌面并退出吗？[告诉我们结果或卡住的那一步](https://github.com/chenhm26/CorgiDesk/issues/new?template=first_connection.md)。请带上软件版本、Windows 版本、Mac 芯片和 macOS 版本，别贴地址、账号或密码。

## 首次连接

请使用可信内网或 VPN，登录前核对 Mac 地址。CorgiDesk 要求桌面会话加密，但无法验证 Mac 的身份。

1. **在 Mac 上**打开「系统设置 → 通用 → 共享」，开启「屏幕共享」，允许你的账号访问。在「终端」运行 `whoami` 可查看账号短名称。
2. **在 Windows 上**解压并运行 `CorgiDesk.exe`。同一局域网先点「设备中心 → 查找附近的 Mac」。如果连接页已有「查找附近的 Mac」，可直接点。找不到时按 Esc，改填主机名或 IP。
3. **核对目标**，填短用户名和 Mac 登录密码。附近设备默认只读，需要操作时取消「只读模式」，再点「连接到 Mac」。

图中为开发预览界面。公开版可从设备中心查找，未提供单独的「测试连接」。

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/connect.dark.png">
  <img src="docs/connect.png" width="680" alt="连接窗口左侧填写 Mac 地址、用户名和密码，右侧已选中均衡模式">
</picture>

## 连接后常用操作

要按动图操作，先在连接页勾选「共享剪贴板与文件」，或连接后手动开启。在 Windows 复制文字，到 Mac 文稿按 **左 Ctrl + V**。修改保存后，在访达选中文件，按 **左 Ctrl + C**，等文件就绪再回 Windows 文件夹按 **Ctrl + V**。

| 想做什么 | 怎么操作 |
| --- | --- |
| [切换多台 Mac](USER_GUIDE.md#设备中心与多会话) | 按 **F12** 新建标签，按 **Ctrl+Tab** 切换标签。 |
| [复制文字](USER_GUIDE.md#在-windows-和-mac-之间复制文字) | 共享默认关闭。在「传输 → 共享设置」开启剪贴板共享，点击「应用」。 |
| [互传文件和文件夹](USER_GUIDE.md#传图片和文件) | 开启剪贴板共享并退出只读模式，打开「传输 → 文件管理器」即可收发。 |
| [使用 Mac 快捷键](USER_GUIDE.md#远程桌面与快捷操作) | **左 Ctrl** 默认对应 **Command**。在「会话设置 → 快捷键」中可更改按键。 |

<details>
<summary>哪种连接方式适合我？</summary>

| 你的场景 | 可以怎么选 |
| --- | --- |
| Windows 操作同一内网或可信 VPN 里的 Mac | **CorgiDesk** 直连 Mac 自带的屏幕共享，支持 Windows 输入法和文件互传。 |
| 两端都是 Mac | 使用 [macOS 自带的屏幕共享 App](https://support.apple.com/zh-cn/guide/mac-help/mh14066/mac)。 |
| Mac 已部署 RealVNC Server | 使用配套的 [RealVNC Viewer](https://help.realvnc.com/hc/en-us/articles/360002712837-Additional-setup-steps-required-for-RealVNC-Connect-on-macOS)，按说明配置 Mac 端权限。 |
| 需要从多种系统控制 Windows、Mac 或 Linux | 可评估[向日葵的跨平台客户端](https://sunlogin.oray.com/news/57301.html)。CorgiDesk 目前只能连接 Mac。 |

</details>

[隐私说明](PRIVACY.md) · [反馈问题](https://github.com/chenhm26/CorgiDesk/issues) · [安全反馈](SECURITY.md) · [从源码构建](USER_GUIDE.md#从源码构建) · [GPL-2.0-or-later](LICENSE)

友情链接：[LINUX DO](https://linux.do/)

## 社区与反馈

- 使用求助 / 功能建议 / 设备兼容反馈：[GitHub Discussions](https://github.com/chenhm26/CorgiDesk/discussions)
- Bug 报告：[GitHub Issues](https://github.com/chenhm26/CorgiDesk/issues)（请附 Windows/macOS 版本和复现步骤）

反馈设备兼容情况时请注明 Mac 机型与 macOS 版本，帮助完善兼容性验收。

## 社区与反馈

- 使用求助 / 功能建议 / 设备兼容反馈：[GitHub Discussions](https://github.com/chenhm26/CorgiDesk/discussions)
- Bug 报告：[GitHub Issues](https://github.com/chenhm26/CorgiDesk/issues)（请附 Windows/macOS 版本和复现步骤）

反馈设备兼容情况时请注明 Mac 机型与 macOS 版本，帮助完善兼容性验收。
