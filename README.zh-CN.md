<img src="assets/icon.svg" width="72" align="right" alt="">

# CorgiDesk · 柯基远程桌面

[English](README.md) · [图文连接教程](MAC_SETUP.md) · [使用手册](USER_GUIDE.md) · [加入 QQ 交流群](https://qm.qq.com/q/b7mGGfanEk)（群号 `1138890813`）

**从 Windows 远程控制 Mac。** 你可以用标签页切换多台 Mac，双向传输文件和文件夹。Mac 端只需开启系统自带的「屏幕共享」，无需安装软件。

**[下载 Windows x64 免安装版（ZIP）](https://github.com/chenhm26/CorgiDesk/releases/download/v0.14.0-beta.6/CorgiDesk-v0.14.0-beta.6-windows-x64.zip)** · [v0.14.0-beta.6 发布说明](https://github.com/chenhm26/CorgiDesk/releases/tag/v0.14.0-beta.6) · [验证下载](SIGNING.md)

## 首次连接

请使用可信内网或 VPN，登录前核对 Mac 地址。CorgiDesk 要求桌面会话加密，但无法验证 Mac 的身份。

1. **在 Mac 上**打开「系统设置 → 通用 → 共享」，开启「屏幕共享」，允许你的账号访问。在「终端」运行 `whoami` 可查看账号短名称。
2. **在 Windows 上**解压下载的 ZIP，双击 `CorgiDesk.exe`。
3. 填入 Mac 的 IP 地址或主机名、账号短名称和 Mac 登录密码，点击「连接到 Mac」。

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/connect.dark.png">
  <img src="docs/connect.png" width="680" alt="连接窗口左侧填写 Mac 地址、用户名和密码，右侧已选中均衡模式">
</picture>

## 连接后常用操作

| 想做什么 | 怎么操作 |
| --- | --- |
| [切换多台 Mac](USER_GUIDE.md#设备中心与多会话) | 按 **F12** 新建标签，按 **Ctrl+Tab** 切换标签。 |
| [复制文字](USER_GUIDE.md#在-windows-和-mac-之间复制文字) | 共享默认关闭。在「传输 → 共享设置」开启剪贴板共享，点击「应用」。 |
| [互传文件和文件夹](USER_GUIDE.md#传图片和文件) | 开启剪贴板共享并退出只读模式，打开「传输 → 文件管理器」即可收发。 |
| [使用 Mac 快捷键](USER_GUIDE.md#远程桌面与快捷操作) | **左 Ctrl** 默认对应 **Command**。在「会话设置 → 快捷键」中可更改按键。 |

[隐私说明](PRIVACY.md) · [反馈问题](https://github.com/chenhm26/CorgiDesk/issues) · [安全反馈](SECURITY.md) · [从源码构建](USER_GUIDE.md#从源码构建) · [GPL-2.0-or-later](LICENSE)

友情链接：[LINUX DO](https://linux.do/)

## 社区与反馈

- 使用求助 / 功能建议 / 设备兼容反馈：[GitHub Discussions](https://github.com/chenhm26/CorgiDesk/discussions)
- Bug 报告：[GitHub Issues](https://github.com/chenhm26/CorgiDesk/issues)（请附 Windows/macOS 版本和复现步骤）

反馈设备兼容情况时请注明 Mac 机型与 macOS 版本，帮助完善兼容性验收。
