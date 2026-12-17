# 更新记录 / Changelog

## 0.10.0-beta.6 · 2026-12-17

首次 GitHub 公开预览。Windows x64 便携包支持通过 Mac 自带的屏幕共享远程办公。下载后请查看 [验证说明](SIGNING.md)。本次对校验清单进行 GPG 签名，EXE 暂无 Windows 数字签名。

First public preview on GitHub. The portable Windows x64 app connects to the built-in Mac Screen Sharing service. See [Verify downloads](SIGNING.md) for the GPG-signed checksums. The EXE has no Authenticode signature.

- 修复标准模式初次连接时可能只显示局部、其余区域持续黑屏的问题。首屏缺块时自动请求一次完整画面。连接页新增离线[新手教程](MAC_SETUP.md)，图解 Mac 端设置。
- Standard mode requests one full desktop when the first pushed updates leave gaps. The new offline [setup guide](MAC_SETUP.en.md) illustrates the Mac settings and first connection.

## 0.10.0-beta.5 · 2026-12-17 · 本地候选版 / Local candidate

- 修复登录时未开启共享就必须重连的问题。现在可在桌面顶栏「剪贴板」里随时开启或关闭共享。默认关闭，只读时暂停，断开后恢复关闭。
- Turn sharing on or off from Clipboard on the viewer toolbar without reconnecting, even if you left it off at sign-in. It starts off, pauses in View only mode and resets on disconnect.

## 0.10.0-beta.4 · 2026-12-17 · 本地候选版 / Local candidate

- 中英文说明和「关于」提供下载、反馈与私密安全报告入口。音频测试在模拟解码器重启时单独计时，避免并发启动造成误报。
- Updated both languages and About with project and reporting information. Media tests account for repeated decoder startups and avoid concurrent WebView2 launches.

- 打包工具可用 GPG 签署校验清单，验签时需提供独立确认的完整主密钥指纹。可以只核对下载的单个文件。旧包和已有版本标签保持不变。
- Packaging can now sign the checksum file with GPG. Verify one download or the full set with an independently confirmed primary key fingerprint. Earlier packages and tags are unchanged.

- 签名前从本次离线源码包重新编译，拒绝不匹配的 EXE。公钥只允许一个专用发布身份，避免附带个人邮箱。
- Signing now requires a matching offline rebuild from the source archive. Only a dedicated release identity is accepted to keep personal email addresses out of the public key.

## 0.10.0-beta.3 · 2026-12-17

- 修复部分 H.264 视频等待 B 帧期间反复请求关键帧、首帧超时的问题。
- 高性能模式遇到损坏的音频帧时会保留排队的后续帧。连续最多重试 3 次，声音无法恢复时仍可操作桌面。
- 使用真正的 HEVC 4:4:4 样本验证协商和组帧。有兼容解码器时才检查出图。
- 「关于 → 许可全文」支持离线阅读，打包前会核对内嵌许可。

High Performance now preserves buffered H.264 pictures and retries audio decoding after a bad packet. HEVC tests use a 4:4:4 sample and check output on compatible systems. The standalone EXE includes offline license texts under About → Licenses.

## 0.10.0-beta.2 · 2026-12-16

- 高性能模式改用 Windows Media Foundation。默认提供 H.264，只有 HEVC 4:4:4 试解成功时才同时提供 HEVC。
- 通过本机 WebView2 播放 Mac 远程声音。缺少运行时时保留画面与操作。Mac 无需安装软件。
- 便携包和离线源码包均移除 FFmpeg、GNU Make 及相关构建脚本。更新了组件许可和本机数据说明。

High Performance now uses Media Foundation with H.264 and a decode test for HEVC 4:4:4. WebView2 handles remote audio independently. A missing runtime leaves video and input available. The packages no longer include FFmpeg or GNU Make.

## 0.10.0-beta.1 · 2026-12-16

该早期版本仅供本地测试。

- **连接方式有变化。** 账号登录后必须成功建立加密桌面。旧 Mac 不提供会话加密时会断开。连接前请核对地址，客户端无法验证 Mac 身份。
- **剪贴板改为逐次开启。** 需要跨设备复制或传文件时，在本次连接前打开共享。关闭共享或进入只读模式会停止正在进行的传输。
- 连接页增加「关于」，可查看版本、许可证和反馈方式。预览版序号写入 EXE，打包时校验版本并拒绝覆盖旧目录。
- 同时提供便携包、带依赖的离线源码包和无历史的仓库源码快照。校验值见 SHA256SUMS.txt。

This local preview requires an encrypted desktop after sign-in. Check the Mac address first because the host identity cannot be verified. Enable clipboard sharing separately before each session. About shows the version, licenses and reporting instructions. Packages include a matching offline source archive, a separate source snapshot without Git history and SHA-256 checksums.

## 0.9.9

在发送窗口选择常用 Mac 文件夹，或切回访达选择目标，核对路径后确认。Added destination shortcuts and Finder folder selection with confirmation.

## 0.9.8

统一弹窗和菜单主题，明确粘贴目的地和发送确认。Updated themed dialogs, menus and destination review.

## 0.9.7

支持多文件、子目录、空目录及按批次取消。Added nested folder transfers and batch cancellation.

## 0.9.6

旧版和四个界面预览版的 EXE 都曾标为 0.9.6。以下为各自 EXE 的 SHA-256 前 12 位，仅供识别。验证完整性仍需核对原包的完整校验值。

These older builds shared one version number. Use these prefixes to identify a build, then verify the full checksum in its original package.

| 包 / Build | EXE SHA-256 prefix |
| --- | --- |
| CorgiDesk-v0.9.6 | `ffabf79b9639` |
| CorgiDesk-UI-preview | `1f92761f8598` |
| CorgiDesk-UI-preview-2 | `fb43f635d5b0` |
| CorgiDesk-UI-preview-3 | `2a4e3e88adb3` |
| CorgiDesk-UI-preview-4 | `fd7c88a5aa25` |
