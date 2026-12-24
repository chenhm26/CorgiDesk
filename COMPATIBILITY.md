# 实测兼容性 / Compatibility

[中文首页](README.zh-CN.md) · [English](#english) · [首次连接反馈 / Report a first connection](https://github.com/chenhm26/CorgiDesk/issues/new?template=first_connection.md)

## 简体中文

截至 2026-12-24，以下真机测试使用同一台 Apple M6 Mac mini。每行只说明当次验证的功能。开发预览的结果不能直接套用到公开下载。

| CorgiDesk | Windows x64 | macOS | 实测范围和结果 |
| --- | --- | --- | --- |
| 0.14.0-beta.9 合并预览 `c5f71c2e` | 10 | 27.3 | 在有线局域网约 3.4 秒发现 Mac。预填的 `.local` 名称和手填地址均收到屏幕共享响应，未输入账号密码。此项只验证连接前检查。 |
| 0.14.0-beta.9 合并预览 `c5f71c2e` | 10 和 11 | 27.3 | 两台 Windows 均完成加密登录、模拟输入法一次提交中文、主动断开后在同一进程重新登录。Win11 完成小文件往返，Win10 分别核对上传和独立样本下载。普通断开后 Mac 均未立即报告锁定。 |
| 0.14.0-beta.9 便携预览 `0593a4cc` | 10 | 27.3 | 同一有线局域网，标准均衡、1080p。在同一进程中逐次新建会话，20/20 次在 5 秒内可操作，最慢 1.794 秒。Mac 专用窗口收到 20 次定向按键。 |
| 0.14.0-beta.9 便携预览 `0593a4cc` | 10 | 27.3 | **断开与锁屏**　约 8 小时时，Mac 在实时活动到期后结束了共享。重新启动客户端后，一次登录成功。两次只读会话结束后，Mac 的锁屏标志都消失了，包括第二次主动断开。断开后请单独确认 Mac 是否仍锁定。 |
| 0.14.0-beta.9 诊断预览 `b65267fb` | 11 | 27.3 | 跨网高性能连接未收到 UDP 媒体数据，实机显示 `MEDIA_NO_UDP`。标准模式仍可用，原线路的高性能画面未恢复。 |
| 0.14.0-beta.6 公开版 | 家庭局域网，系统版本未单独记录 | 27.3 | 7 个文件、4 个目录共 109,577,310 字节，双向往返后每个文件的 SHA-256 和目录结构一致。 |
| 0.14.0-beta.8 开发预览 | 10 和 11 | 27.3 | 移除当前选中的虚拟屏后恢复合并画面。Win10 便携程序 3 轮，Win11 会话库 13 轮。未验证实体屏热插拔。 |
| 0.14.0-beta.9 开发预览 | 11 | 27.3 | 连接页手填地址，未填账号密码即收到共享服务响应。另用会话库发送中文，在 Mac 测试文稿中修改后取回小文件，内容和哈希一致。 |
| 0.14.0-beta.9 修复预览 · 输入 | 10 和 11 | 27.3 | 两台电脑均使用原版便携程序。确认真实前台和键盘焦点后，开启共享和「特殊字符用粘贴」。模拟输入法先提交「骑行🙂计划，甲𠮷乙」，紧接着提交「好」。两次 Mac 文稿均逐字匹配，各粘贴一次。尚未覆盖真人选词。 |
| 0.14.0-beta.9 修复预览 · 音视频 | 10 和 11 | 27.3 | 同一有线局域网内，Win10 便携程序首次登录和同进程重连均收到加密 H.264 画面，开启会话声音后均显示 AAC。未测扬声器听感。Win11 在本次跨网线路中标准模式可用，高性能模式下的会话库未收到媒体数据。 |
| 0.14.0-beta.9 开发预览 | 10 | 27.3 | 同一有线局域网内，发现的 `.local` 名称和手填地址均通过免密码自检。首次登录和断开后重新登录均收到 2560 × 1440 加密首屏，默认只读、共享关闭。模拟输入法（IME）提交的「中文骑行」显示一次，直接输入时测试文稿漏掉 🙂 和 𠮷。开启共享后，「发送一段文字」完整粘贴混合文本一次，两个中文文件名的小文件双向传输通过 SHA-256 核对。 |
| 0.14.0-beta.2 历史测试 | 11 | 27.2.1 | 无外接显示器。20 次首屏，标准模式持续 8 小时。同网有线唤醒另做过一次观察，不能保证每次唤醒。 |

**已知风险**　跨网回传约 109 MB 目录时，测试 Mac 曾发生内核崩溃，根因未确定。首次试用只用虚构的小文件，请勿尝试复现。遇到异常重启请停止测试。

**希望补测**　Intel Mac、其他 macOS 大版本、实体多屏和混合 HiDPI、Wi-Fi 下的附近查找、Win10 微软拼音真人选词、访达与资源管理器间手动复制、睡眠后重连。模拟环境的 100%–200% 窗口布局检查与真实 HiDPI 使用体验分开记录。

**五分钟试用**　准备有权操作的 Mac 和同一可信局域网内的 Windows 电脑。记下屏幕共享起初是否开启，自己跟着[图文教程](MAC_SETUP.md)连接、核对设备、查看桌面并断开。卡住或不愿继续时即可停止。[告诉我们用时、版本和最先遇到的问题](https://github.com/chenhm26/CorgiDesk/issues/new?template=first_connection.md)。请勿提交真实地址、账号、密码或截图。

## English

These checks used one Apple M6 Mac mini as of 24 December 2026. Each result applies only to the indicated build and scenario.

| CorgiDesk | Windows x64 | macOS | Observed result |
| --- | --- | --- | --- |
| 0.14.0-beta.9 merged preview `c5f71c2e` | 10 | 27.3 | Discovery took about 3.4 seconds on a wired LAN. Both the suggested `.local` name and a manual address returned a Screen Sharing greeting with the account and password fields empty. This check covered preflight only. |
| 0.14.0-beta.9 merged preview `c5f71c2e` | 10 and 11 | 27.3 | Both PCs signed in over encrypted sessions, sent Chinese text once via a simulated IME commit and signed back in after disconnecting in the same process. Windows 11 completed a small file round trip. Windows 10 verified an upload and a separate download. The Mac did not report an immediate lock after either PC disconnected. |
| 0.14.0-beta.9 portable preview `0593a4cc` | 10 | 27.3 | Standard, Balanced, 1080p on a wired LAN. All 20 fresh sessions in one process were usable within 5 seconds, with a maximum of 1.794 seconds. The Mac test window received all 20 key presses. |
| 0.14.0-beta.9 portable preview `0593a4cc` | 10 | 27.3 | **Screen lock after disconnecting**　The Mac ended Screen Sharing when its Live Activity expired at about 8 hours. After restarting the client, we signed in on the first attempt. The Mac’s lock indicator cleared after both view-only sessions, including the second session’s manual disconnect. Check the Mac’s lock state separately. |
| 0.14.0-beta.9 diagnostic preview `b65267fb` | 11 | 27.3 | High Performance received no UDP media on the routed link and displayed `MEDIA_NO_UDP`. Standard remained usable. High Performance video still failed on this route. |
| 0.14.0-beta.6 public | Home LAN, OS version unrecorded | 27.3 | Seven files in four folders, 109,577,310 bytes. All SHA-256 hashes and the folder tree matched after a round trip. |
| 0.14.0-beta.8 development | 10 and 11 | 27.3 | Combined view recovered after removing a selected virtual display. Three runs with the portable app on Windows 10 and thirteen with the session library on Windows 11. Physical hot-plugging remains untested. |
| 0.14.0-beta.9 development | 11 | 27.3 | A manually entered address returned a Screen Sharing greeting without credentials. Separately, the session library sent Chinese text and retrieved the edited sample file with matching contents and hash. |
| 0.14.0-beta.9 fixed preview · input | 10 and 11 | 27.3 | The portable app had foreground and keyboard focus on both PCs. With sharing and **Paste special characters** enabled, simulated IME commits sent 骑行🙂计划，甲𠮷乙 followed immediately by 好. Both Mac documents matched exactly, with one paste each. Manual candidate selection remains untested. |
| 0.14.0-beta.9 fixed preview · media | 10 and 11 | 27.3 | On a wired LAN, the Windows 10 portable app received encrypted H.264 video and showed AAC after unmuting, both on first login and on reconnect in the same process. Speaker output was not evaluated. On the tested routed link, Standard worked on Windows 11 but the High Performance session library received no media. |
| 0.14.0-beta.9 development | 10 | 27.3 | The discovered `.local` name and a manual address passed the check without credentials on a wired LAN. First login and a fresh login after disconnecting both showed an encrypted 2560 × 1440 desktop, view-only with sharing off. With simulated IME input, 中文骑行 appeared once, but 🙂 and 𠮷 were missing from the test document. With sharing on, **Send text** pasted the complete mixed text once. Two small files with Chinese names passed SHA-256 checks, one in each direction. |
| 0.14.0-beta.2 historical | 11 | 27.2.1 | No monitor attached. Twenty first desktops and an eight-hour Standard session. One separate wired LAN wake observation offers no guarantee of wake reliability. |

**Known risk**　The test Mac experienced a kernel panic during a cross-network folder return of about 109 MB. The cause remains unknown. Use small synthetic files only. Do not try to reproduce the crash. Stop testing if the Mac unexpectedly restarts.

**More reports needed**　Intel Macs, other macOS major versions, physical displays with mixed HiDPI, discovery over Wi-Fi, selecting words with Microsoft Pinyin on Windows 10, manual copies between Finder and File Explorer, and reconnecting after sleep. Simulated window layout tests at 100–200% scaling cover the client UI only.

**Five-minute trial**　Use an authorized Mac and Windows PC on the same trusted LAN. Note whether sharing was already on. Follow the [setup guide](MAC_SETUP.en.md), connect, identify the target, view the desktop and disconnect. Stop whenever you feel unsure. [Report your versions, elapsed time and first obstacle](https://github.com/chenhm26/CorgiDesk/issues/new?template=first_connection.md). Omit real addresses, credentials and screenshots.
