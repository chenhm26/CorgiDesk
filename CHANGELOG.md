# 更新记录 / Changelog

## 0.11.0-beta.2 · 2026-12-17

**公开预览版** · Windows x64。[下载免安装包](https://github.com/chenhm26/CorgiDesk/releases/download/v0.11.0-beta.2/CorgiDesk-v0.11.0-beta.2-windows-x64.zip) · [下载验证](SIGNING.md)

- 本次公开版包含 v0.11.0-beta.1 的连接进度、目标核对、脱敏诊断、标准模式断线恢复和 Windows 输入法试用。
- 修复微软拼音选词时 F10 不能切回只读的问题。关闭输入法试用后，本机处于中文状态时也能发送英文字母和英文标点。
- 拼音候选栏靠近上次点击的远程画面位置，随本机缩放调整。
- 表情未显示时可用「Mac → 表情与符号」打开远端面板。Mac 明确报告 Unicode 十六进制输入时，尝试使用该输入源发送扩展字符。两种方式均不访问剪贴板，实际落字仍取决于 Mac 应用。

**Public preview** · Windows x64. [Download the portable ZIP](https://github.com/chenhm26/CorgiDesk/releases/download/v0.11.0-beta.2/CorgiDesk-v0.11.0-beta.2-windows-x64.zip) · [Verify downloads](SIGNING.md)

- This release includes the connection progress, destination review, redacted diagnostics, Standard mode recovery and Windows IME preview introduced in v0.11.0-beta.1.
- F10 cancels Microsoft Pinyin composition and enters view-only mode. English letters and punctuation work after switching back to Mac input while Windows Pinyin is in Chinese mode.
- The candidate list follows the last click in the remote desktop and adjusts to local zoom.
- Choose **Mac → Emoji and Symbols** to open the Mac character viewer. If the Mac explicitly reports Unicode Hex Input, the viewer tries that layout for supplementary characters. Both paths leave the clipboard untouched. Results depend on the Mac app.

## 0.11.0-beta.1 · 2026-12-17

**本地开发预览** · Windows x64。未签名，未上传。以下结果限自动化测试，尚未完成 Mac 实机验收。

- 登录前可核对目标，连接时显示五步进度。点「已加密」或失败提示下方的「查看连接详情」，可预览并复制不含账号和地址的诊断摘要。
- 标准模式在原连接上检查响应。检查发出 3 秒后仍无应答会暂停操作，恢复后等完整画面再开放输入。15 秒内未恢复则断开。需手动重连、输入密码并重新授权共享。
- 标准模式可试用 Windows 输入法。支持远端缩放时，可在 Mac 菜单临时切到省流量或恢复原始清晰度。
- 左 Ctrl 映射为 Command 时，大写锁定不再改变复制等快捷键。按住 Shift 和普通文字输入仍保留大小写。

**Local development preview** · Windows x64. Unsigned and unpublished. Automated tests only. Real Mac validation is pending.

- Review the destination before login and follow five connection steps. Open **Encrypted** or **Connection details** after a failure to preview and copy a summary without addresses or usernames.
- Standard mode pauses input after a check goes unanswered for 3 seconds. A refreshed desktop is required to resume. At 15 seconds the viewer disconnects. Reconnection requires a new password entry and sharing consent.
- Try the Windows IME in Standard mode. On displays that support remote scaling, switch to low bandwidth and restore native clarity during a session.
- Caps Lock no longer changes shortcuts such as Copy when Left Ctrl maps to Command. Shift and regular typing still work as before.

## 0.10.0-beta.6 · 2026-12-17

**首次公开预览** · 在 Windows x64 上解压即用，通过 macOS 自带的「屏幕共享」连接 Mac。

- 在连接页打开[新手教程](MAC_SETUP.md)，按四步图示设置 Mac 并完成首次连接。
- 使用 Mac 账号登录，可缩放桌面、切换显示器或开启只读模式。标准模式会自动补齐首屏缺失的画面。
- 剪贴板共享默认关闭。在远程桌面顶栏可随时开关，无需重连。支持双向复制文字、传送图片、文件和文件夹。
- 程序不保存密码。可选择在本机加密保存连接地址和用户名，详见[隐私说明](PRIVACY.md)。

[下载验证](SIGNING.md)提供 GPG 签名和 SHA-256 校验步骤。EXE 暂无 Windows 数字签名。

**First public preview** · Extract the portable Windows x64 app and connect to your Mac using the Screen Sharing service built into macOS.

- Open the illustrated [setup guide](MAC_SETUP.en.md) on the connection screen for four steps to set up your Mac and sign in.
- Use your Mac account to view the desktop, zoom, switch displays or enable View only. Standard mode requests a complete desktop if the initial image has gaps.
- Clipboard sharing starts off. Toggle it in the desktop toolbar without reconnecting to copy text both ways and transfer images, files and folders.
- CorgiDesk never saves passwords. You can choose to encrypt and save addresses and usernames locally. See the [privacy notice](PRIVACY.en.md).

See [Verify downloads](SIGNING.md) for GPG and SHA-256 checks. The EXE has no Windows Authenticode signature.
