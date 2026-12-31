<img src="assets/icon.svg" width="72" align="right" alt="">

# CorgiDesk · 柯基远程桌面

[English](README.md) · [图文连接教程](MAC_SETUP.md) · [使用手册](USER_GUIDE.md) · [加入 QQ 交流群](https://qm.qq.com/q/b7mGGfanEk)（群号 `1138890813`）

**用 Windows 或 Linux 操作 Mac mini，Mac 不接显示器也能用。** 打开 Mac 自带的「屏幕共享」，就能用手边的键盘和鼠标操作 Mac、收发文件。Mac 端无需安装软件，也无需注册 CorgiDesk 账号。

**[下载 Windows x64 免安装版（ZIP）](https://github.com/chenhm26/CorgiDesk/releases/download/v0.14.0-beta.34/CorgiDesk-v0.14.0-beta.34-windows-x64.zip)** · [v0.14.0-beta.34 发布说明](https://github.com/chenhm26/CorgiDesk/releases/tag/v0.14.0-beta.34) · [验证下载](SIGNING.md)

**Linux x86_64** · [DEB · Debian 12](https://github.com/chenhm26/CorgiDesk/releases/download/v0.14.0-beta.34/CorgiDesk-v0.14.0-beta.34-linux-x86_64.deb) · [AppImage](https://github.com/chenhm26/CorgiDesk/releases/download/v0.14.0-beta.34/CorgiDesk-v0.14.0-beta.34-linux-x86_64.AppImage) · [安装和验签](docs/Linux.md#安装)

**Linux beta.34** 修复了 Ubuntu 22.04 的 AppImage 启动问题，以及在 150% 缩放的副屏上读取访达选区时文件管理器可能卡住的问题。[查看测试范围](COMPATIBILITY.md#linux-实测)

CorgiDesk 免费开源，无需购买或激活。请从 [GitHub 官方发布页](https://github.com/chenhm26/CorgiDesk/releases) 下载。第三方收费服务与项目作者无关。

EXE 暂无 Windows 数字签名，首次运行可能出现 [SmartScreen 提示](SIGNING.md#smartscreen-提示)。

[beta.33 跨网实测](COMPATIBILITY.md#虚拟屏实测)　Windows 11 通过 Tailscale 直连已解锁的 M6 Mac mini。1600 × 900 高性能 UDP 虚拟屏的局部动画为 **29.0 fps**，30 次按键回显中位数为 **143.3 ms**。测试动画为 30 Hz，尚未测得 beta.34 的真机帧率。

<details>
<summary>Windows 10 和 Windows 11 实测记录、网络条件与兼容性</summary>

**[跨网实测 · 公开版 beta.33](COMPATIBILITY.md#虚拟屏实测)**　Windows 11 x64 通过 Tailscale 直连 M6 Mac mini（macOS 27.3.1）。两端接网线，分处两个网络。

| 连接方式 | 30 秒局部动画 | 30 次按键回显中位数 |
| --- | ---: | ---: |
| 兼容 TCP 虚拟屏 · 从锁屏进入 | 26.7 fps | 109.8 ms |
| 高性能 UDP 虚拟屏 · 从锁屏进入 | 28.9 fps | 142.1 ms |
| 高性能 UDP 虚拟屏 · 已解锁 | 29.0 fps | 143.3 ms |
| 共享原屏 · 现场解锁后，3840 × 2160 | 27.8 fps | 79.3 ms |
| 共享原屏 · 较早两轮，1920 × 1080 | 3.2 fps / 22.3 fps | 81.5 ms / 68.6 ms |

测试窗口中的白条按 30 Hz 移动，统计 Windows 上看到的位置变化。表中虚拟屏均为 1600 × 900。两次 UDP 续测都完成了，早前曾在解锁后停画。遇到停画可手动改用兼容 TCP。各轮负载和显示布局有差异。兼容 TCP 的 Retina 2× 虚拟屏也验证到 **3840 × 2160** 像素，该档只核对了尺寸。

[出门在外怎么连](TAILSCALE.md) · [锁屏、睡眠与重启](AWAY.md) · [快捷键速查](SHORTCUTS.md) · [与 TigerVNC、RealVNC 和 UU 远程对照](COMPATIBILITY.md#选择连接工具)

| 已验证配置 | [同一台 M6 Mac mini 的其他测试](COMPATIBILITY.md) |
| --- | --- |
| Windows 11 x64 · macOS 27.3 | 公开版 beta.33 共享原屏首次出画面 **1.217 秒**，重连 **0.776 秒**，不含解锁。中文输入和小文件往返通过。 |
| Windows 10 x64 · macOS 27.3.1 | 公开版 beta.33 在有线局域网通过「测试连接」，收到 Mac 屏幕共享响应。未测登录和首屏。 |
| Windows 10 x64 · macOS 27.3 | beta.9 本地预览通过登录、重连和模拟中文输入。 |

</details>

**普通断开后，Mac 可能仍处于解锁状态。** 请先请求锁屏并检查结果。

[反馈你的设备和连接结果](https://github.com/chenhm26/CorgiDesk/discussions/2)。尤其欢迎 Intel Mac、MacBook 和其他 macOS 版本。连不上也欢迎反馈。

**30 秒演示 · 在 Windows 上操作 Mac，把照片带回本机**

<img src="docs/first-session.gif" width="820" alt="Windows 用户连接模拟 Mac，输入“湖边集合”并按 Ctrl + S 保存。随后，Linux 用户取回雪山照片，按 Ctrl + V 粘贴到 Inkscape 海报里。">

用熟悉的 Windows 输入法写中文，按 **左 Ctrl + S** 就能保存。换到 Linux，在「传输」中选「取回 Mac 图片」，回到本机按 **Ctrl + V** 粘贴。

演示使用 beta.34 客户端和模拟 Mac。Linux 片段已允许传输文字、图片和文件，照片已复制到模拟 Mac 的剪贴板。

**第一次使用？** 试试能否在 5 分钟内独立连上、认出桌面并断开。也可用[首次连接表单](https://github.com/chenhm26/CorgiDesk/issues/new?template=first_connection.md)记录结果。只需选一个地方反馈，请勿贴地址、账号、日志或截图。

## 从 Windows 首次连接

请使用可信内网或 VPN，登录前核对 Mac 地址。CorgiDesk 要求桌面会话加密，但无法验证 Mac 的身份。

1. **在 Mac 上**打开「系统设置 → 通用 → 共享」，开启「屏幕共享」，允许你的账号访问。在「终端」运行 `whoami` 可查看账号短名称。
2. **在 Windows 上**解压并运行 `CorgiDesk.exe`。同一局域网可直接点「查找附近的 Mac」。也可以手填主机名或 IP，先点「测试连接」，无需输入账号和密码。
3. **核对目标**，填 Mac 短用户名和登录密码。附近设备默认只能查看。需要控制键鼠时，取消「仅查看屏幕」，再点「连接到 Mac」。

**离开前请单独确认 Mac 已锁屏。** 即便只查看了桌面，断开后 Mac 也可能没有锁定。

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/connect.dark.png">
  <img src="docs/connect.png" width="680" alt="Windows 连接页。左侧填写地址、Mac 短用户名和密码，右侧可选仅查看屏幕">
</picture>

## Windows 端常用操作

在 Windows 上，可以先只开文字互传，需要取回文件时再允许文件。

1. 在顶栏点「开启文字互传」。在 Windows 复制文字，到 Mac 文稿按 **左 Ctrl + V** 粘贴。编辑后按 **左 Ctrl + S** 保存。
2. 点「文字互传已开」旁的箭头，勾选「本次也允许图片和文件」，再点「应用」。
3. 在访达选中 `Ride.txt`，按 **左 Ctrl + C**。看到「文件已就绪」后，到 Windows 文件夹按 **Ctrl + V** 粘贴。

| 想做什么 | 怎么操作 |
| --- | --- |
| [切换多台 Mac](USER_GUIDE.md#设备中心与多会话) | 按 **F12** 新建标签，按 **Ctrl+Tab** 切换标签。 |
| [复制文字](USER_GUIDE.md#在-windows-和-mac-之间复制文字) | 点「开启文字互传」，仅本次连接有效。图片和文件需另行授权。 |
| [互传文件和文件夹](USER_GUIDE.md#传图片和文件) | 取消「仅查看屏幕」，在「共享设置」允许文件后，打开「传输 → 文件管理器」。 |
| [使用 Mac 快捷键](SHORTCUTS.md) | **左 Ctrl** 默认对应 **Command**。在「会话设置 → 快捷键」中可更改按键。 |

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
