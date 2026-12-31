# 实测兼容性 / Compatibility

[中文首页](README.zh-CN.md) · [English](#english) · [首次连接反馈 / Report a first connection](https://github.com/chenhm26/CorgiDesk/issues/new?template=first_connection.md)

## 简体中文

截至 2026 年 12 月 30 日，以下真机测试使用同一台 M6 Mac mini。系统更新前后的记录分开列出。欢迎[反馈其他机型或连接问题](https://github.com/chenhm26/CorgiDesk/discussions/2)。请注明应用版本、电脑系统、Mac 机型、连接方式和实际结果。经同意后匿名整理，社区反馈与项目实测分开列出。

### Linux 实测

2026 年 12 月 31 日，在隔离环境中测试了 Linux x86_64 beta.34。**公开 beta.33 的 AppImage 在 Ubuntu 22.04 上仍会因缺少 GLIBC_2.36 而退出。**

| 测试 | beta.34 结果 |
| --- | --- |
| 断网启动 | 同一份 AppImage 在 Ubuntu 22.04、Ubuntu 24.04 和 Debian 12 上均显示了完整的连接页。使用普通用户和 `--appimage-extract-and-run` 解包运行，没有测试 FUSE 挂载。 |
| 副屏传输 | 在模拟的 100% 主屏与 150% 副屏上，会话留在副屏时，即使访达选区未变化，文件管理器也会正常关闭。本机剪贴板的图片保留，随后传图和中文文件往返通过。 |

[首页动图](README.zh-CN.md)取自 beta.34 的 Windows 和 Linux 客户端。两段操作分别连接模拟 Mac。Windows 片段用输入法测试事件输入「湖边集合」，左 Ctrl + S 发出 Command + S，模拟端保存的文稿包含这四个字。Linux 片段取回照片并粘贴到 Inkscape 海报中，保存后读出的照片与原图逐像素一致。分屏、按键提示和照片移动用于说明操作。以上测试未覆盖真实 Mac、实体双屏、硬件解码、音频设备或真机帧率。

### 公开版连接记录

[0.14.0-beta.33 公开下载](https://github.com/chenhm26/CorgiDesk/releases/tag/v0.14.0-beta.33)的 Windows EXE SHA-256 为 `331bcbb4a14ceca749d9cfd8fef4df065c7c615daee5f75e4173d88e2ac0a7ac`。

| 连接端与 Mac 系统 | 首次出画面 | 同进程重连 | 验证内容 |
| --- | ---: | ---: | --- |
| Windows 11 x64 · macOS 27.3 | 1.217 秒 | 0.776 秒 | 共享原屏，1920 × 1080。模拟输入法提交的中文只出现一次。上传小文件并取回修改版，两端校验一致。 |
| Debian 12 · macOS 27.3 | 1.211 秒 | 0.768 秒 | 安装 DEB 后在 Xvfb 中连接真实 Mac，核对加密首屏、重连和请求锁屏。 |
| Debian 12 · macOS 27.3 | 1.208 秒 | 0.765 秒 | 在 Xvfb 中运行解包后的 AppImage，验证范围同上。 |

每种程序只测一轮。从提交连接计到首次出画面，可能只看到登录窗口，解锁另计。Linux 文件互传和实际音频设备未在这轮真机测试中验证。**普通断开后 Mac 仍处于解锁状态。** 第二次连接时先请求锁屏，再断开，三次均核对到锁定标志。[离开前如何检查](AWAY.md)

### 虚拟屏实测

**Tailscale 直连复测**　Windows 11 x64 与 M6 Mac mini（macOS 27.3.1），两端分别接入不同的有线网络。使用同一份公开版 beta.33，画质选「均衡」。开始时 Mac 的两路 4K 显示器处于镜像模式。每行各测一次，每组统计 30 秒局部动画和 30 次按键。

| 模式和初始状态 | 实际像素 | 30 秒内位置变化 | 局部动画 | 按键中位数 | P95 | 最慢一次 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 高性能 UDP · 已解锁 | 1600 × 900 | 869 | 29.0 fps | 143.3 ms | 178.6 ms | 179.2 ms |
| 高性能 UDP · 从锁屏进入 | 1600 × 900 | 868 | 28.9 fps | 142.1 ms | 160.8 ms | 177.3 ms |
| 兼容 TCP · 从锁屏进入 | 1600 × 900 | 802 | 26.7 fps | 109.8 ms | 144.1 ms | 211.4 ms |
| 共享原屏 · 现场解锁后 | 3840 × 2160 | 833 | 27.8 fps | 79.3 ms | 126.2 ms | 128.9 ms |

前三行测的是虚拟屏，Windows 缩放为 125%。最后一行测的是共享原屏，Windows 缩放为 200%。首次连接 4K 原屏后尝试远程解锁，等待期间 Mac 仍显示锁定。表中这轮由现场人员先解锁。

两次 UDP 续测都收到 H.264 画面。动画结束时，连接详情分别显示收到 1193 和 31762 个视频包，缺失均为 0。两次都能完成按键测试。更早的测试出现过停画，单靠锁屏状态无法解释这些差异。

**较早的测试**　同一版本和设备，Mac 使用单屏 1920 × 1080。分别使用可路由的私网地址和 Tailscale 地址，画质选「均衡」。以下每行各测一次。

| 连接方式 | 实际像素 | 30 秒内位置变化 | 局部动画 | 按键中位数 | P95 | 最慢一次 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 私网地址 · 共享原屏 | 1920 × 1080 | 138 | 4.6 fps | 83.4 ms | 115.5 ms | 119.9 ms |
| 私网地址 · 兼容 TCP 虚拟屏 | 1600 × 900 | 83 | 2.8 fps | 242.9 ms | 535.3 ms | 3590.8 ms |
| Tailscale 直连 · 共享原屏 | 1920 × 1080 | 96 | 3.2 fps | 81.5 ms | 116.2 ms | 122.5 ms |
| Tailscale 直连 · 兼容 TCP 虚拟屏 | 1600 × 900 | 897 | **29.9 fps** | **111.5 ms** | 129.9 ms | 130.6 ms |
| 重启后复测 · 私网地址 · 共享原屏 | 1920 × 1080 | 780 | 26.0 fps | 78.9 ms | 98.8 ms | 116.6 ms |
| 重启后复测 · Tailscale 直连 · 共享原屏 | 1920 × 1080 | 670 | 22.3 fps | 68.6 ms | 113.0 ms | 116.5 ms |

**怎么测**　Mac 测试窗口以 30 Hz 为目标移动白条。从 Windows 客户端窗口采样，白条每变一次位置计一次，除以 30 秒。抽样可能漏帧，不能代表全屏视频或显示器刷新率。每组另发送 30 次右方向键，计时从 Windows 发出按键消息到读出 Mac 上色块变色，包含取样等待。每组都核对了 30 次按下和松开。P95 取从快到慢第 29 次。数值四舍五入到一位小数。

**读表时注意**　较早测试的前两组采样时，Windows 还在跑回归测试，其余各组在回归结束后测。两条线路的原屏结果都出现了较大波动。线路、时间和负载不同，不能据此判断哪种连接更快，也无法确定重启是否改善了表现。Tailscale 的 10 次直连探测在 9–12 ms 之间，探测时间与按键回显分开计算。

**高性能 UDP**　使用跨网私网地址时，约 14.5 秒后出现 `MEDIA_NO_UDP`。点击「改用兼容 TCP」后，密码框为空，客户端没有自动登录。

早前用 Tailscale 地址连接三次，均收到 1600 × 900 的 H.264 画面，解锁后均未取得可用的动画样本。两次复查时路径为 `direct`，Windows 的已绘制计数分别在约 9 秒和 8.5 秒内没有增加。第三次关闭了「H.264 优先硬解」，仍收到视频包，画面未恢复。画面停住时可手动改用兼容 TCP，Mac 声音随之不可用。[从外网连接与排查](TAILSCALE.md)

**高性能模式的声音**　另开一次 Tailscale 直连，启用声音后连接详情显示 AAC。Mac 播放两段测试音，起点相隔 1600 ms。Windows 的 CorgiDesk 音频会话检测到两段信号，起点相隔 1594 ms。未试听扬声器，也未测试持续中继时的声音。

**虚拟屏尺寸**　兼容 TCP 下，两端核对到 1× 的 1600 × 900。Retina 2× 分别测到 1280 × 720 逻辑点对应 2560 × 1440 像素、1920 × 1080 逻辑点对应 **3840 × 2160 像素**。这是本次验证的最高尺寸。2× 虚拟屏只查了尺寸，未测帧率和按键。切回 1× 后再断开，复查恢复到原屏 1920 × 1080。

**beta.31 本地预览** · Windows 11 x64，缩放 125% · macOS 27.3 · 私网，兼容 TCP，均衡预设。以下为历史点击样本。

| 测量项目 | 结果 |
| --- | --- |
| 普通虚拟屏，1600 × 900 | 30 Hz 局部移动条，30.01 秒内 Windows 绘制 898 帧，平均 **29.9 fps** |
| 点击到画面反馈 | 同一连接，30 次全部命中，中位数 **103.1 ms**，P95 **134.4 ms**，最慢 197.4 ms |
| Retina 2×，目标 1280 × 720 逻辑点 | Mac 确认 1280 × 720 逻辑点，Windows 收到 2560 × 1440 像素。仅查看锁屏画面，未测此档帧率和点击 |
| Retina 2×，目标 800 × 450 逻辑点 | 这次 Mac 仍返回 1600 × 900 逻辑点和相同像素数，未切到 2× |

beta.31 的帧率取「连接详情 → Windows 已绘制」增量除以时间，可能包含局部重绘。点击从 Windows 发出按下消息计到读出 Mac 测试窗口的变色标记，包含取样等待。与 beta.33 的位置变化和按键测试口径不同，请勿直接比较。

**用完虚拟屏**　在会话内已切回 1600 × 900。断开后短时间内仍看到额外显示器，稍后复查已恢复原来的两路镜像。立即重连时先核对布局和指针位置。[查看实际尺寸的方法](USER_GUIDE.md#核对-retina-尺寸)

### 选择连接工具

以下是产品说明和公开报道。其他工具未在本轮同机测试，套餐标注的帧率不能与上面的动画样本直接比较。

| 工具 | 选择时先确认 |
| --- | --- |
| CorgiDesk | 在 Windows 上用 Mac 自带的屏幕共享，可信局域网内无需注册。跨网需要已有的可达网络。 |
| [TigerVNC](https://github.com/TigerVNC/tigervnc) | 开源的跨平台 VNC 客户端和服务端。已有 VNC 服务时，核对它支持的认证方式。 |
| [RealVNC Connect Lite](https://www.realvnc.com/en/connect/plan/lite/) | 有免费非商业用途方案。涉及工作时请查看[适用范围](https://help.realvnc.com/hc/en-us/articles/360029954811-What-is-non-commercial-use)。 |
| [UU 远程](https://www.ithome.com/1/036/865.htm) | 据 IT 之家报道，免费档标称 30 帧/秒。具体权限请以当前客户端为准。 |

### 按设备和版本查看

| CorgiDesk | Windows x64 | macOS | 实测范围和结果 |
| --- | --- | --- | --- |
| 0.14.0-beta.33 公开版 `331bcbb4` | 10 | 27.3.1 | 有线局域网，在独立的 Windows 桌面上点「测试连接」，收到目标 Mac 的屏幕共享响应。未提交账号或密码，未验证登录和首屏。 |
| 0.14.0-beta.31 本地预览 `46e93cf6` | 11 | 27.3 | 三次兼容 TCP 虚拟屏连接分别约 4.69、4.80、4.79 秒收到首屏。后两次断开前仍有锁屏标志。收到首屏不保证可操作。参见[出门前检查](AWAY.md)。 |
| 0.14.0-beta.10 本地预览 `5ff33b17` | 11 | 27.3 | 跨网只读。高性能 UDP 无回包，显示 `MEDIA_NO_UDP`，此时锁屏标志已消失。手动改用兼容 TCP，约 4.2 秒显示 1600 × 900。原进程立即重连共享原屏时仍为虚拟屏尺寸，断开后复查已恢复单屏 1920 × 1080。现场解锁是否需要认证尚未核实。 |
| 0.14.0-beta.9 本地预览 `851add97` | 10 | 27.3.1 | 有线局域网，Mac 桌面 1920 × 1080。Windows 远程桌面已断开，CorgiDesk 仍连着 Mac。30 秒内从客户端窗口读到白条位置变化 880 次，约 29.3 次/秒。未测实际显示器刷新或按键回显。 |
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

As of 30 December 2026, we have tested one M6 Mac mini. We list each macOS version separately. [Report another setup or a failed connection](https://github.com/chenhm26/CorgiDesk/discussions/2). Include the app version, operating systems, Mac model, connection type and outcome. With permission, we'll summarize reports anonymously and separate them from our own tests.

### Linux tests

On 31 December 2026 we tested Linux x86_64 beta.34 in isolation. **The public beta.33 AppImage still fails on Ubuntu 22.04 because it requires GLIBC_2.36.**

| Check | beta.34 result |
| --- | --- |
| Offline startup | The same AppImage displayed the connection screen on Ubuntu 22.04, Ubuntu 24.04 and Debian 12. We ran it as a regular user with `--appimage-extract-and-run`. FUSE mounting was untested. |
| File transfers on a second display | We used virtual displays at 100% and 150% scaling. With the session on the second display, the file manager closed when the Finder selection stayed the same. The local clipboard kept its image. We then transferred an image and sent and retrieved a file with a Chinese name. |

The [homepage demo](README.md) shows the beta.34 Windows and Linux clients in separate sessions with a simulated Mac. Simulated Windows input method events entered four Chinese characters. Left Ctrl + S sent Command + S, and the saved document contained the four characters. On Linux, we retrieved a photo and pasted it into an Inkscape poster. The embedded photo matched the original pixel for pixel after saving. The split view, key prompts and moving photo illustrate the steps. These tests did not cover a physical Mac, dual-monitor hardware, hardware decoding, audio devices or real-world frame rates.

### Public build connection checks

The Windows EXE in [public 0.14.0-beta.33](https://github.com/chenhm26/CorgiDesk/releases/tag/v0.14.0-beta.33) has SHA-256 `331bcbb4a14ceca749d9cfd8fef4df065c7c615daee5f75e4173d88e2ac0a7ac`.

| Client and Mac OS version | First picture | Reconnect in the same process | What we checked |
| --- | ---: | ---: | --- |
| Windows 11 x64 · macOS 27.3 | 1.217 s | 0.776 s | Share Mac screen at 1920 × 1080. A simulated Chinese IME commit appeared once. A small upload and the edited return file both matched their checksums. |
| Debian 12 · macOS 27.3 | 1.211 s | 0.768 s | Installed DEB under Xvfb, connected to a real Mac. Encrypted desktop, reconnect and lock request. |
| Debian 12 · macOS 27.3 | 1.208 s | 0.765 s | Extracted AppImage under Xvfb. Same checks as the DEB. |

One run per build. Timing starts at Connect and stops at the first picture, which may show the login window. Unlock time is separate. We didn't test Linux file transfers or audio devices against the Mac in this run. **Disconnecting left the Mac unlocked.** On the second connection, all three clients requested a lock and we confirmed the lock indicator before disconnecting. [Check before leaving](AWAY.en.md)

### Virtual display measurements

**Direct Tailscale follow-up**　Windows 11 x64 and an M6 Mac mini on macOS 27.3.1 used Ethernet on separate networks. We used the same public beta.33 build and Balanced preset. The Mac started with two mirrored 4K displays. Each row covers one 30-second animation sample and 30 key presses.

| Mode and initial state | Pixels | Changes in 30 s | Small animation | Median key feedback | P95 | Slowest |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| High Performance UDP · Unlocked | 1600 × 900 | 869 | 29.0 fps | 143.3 ms | 178.6 ms | 179.2 ms |
| High Performance UDP · Locked | 1600 × 900 | 868 | 28.9 fps | 142.1 ms | 160.8 ms | 177.3 ms |
| Compatible TCP · Locked | 1600 × 900 | 802 | 26.7 fps | 109.8 ms | 144.1 ms | 211.4 ms |
| Share Mac screen · Unlocked locally | 3840 × 2160 | 833 | 27.8 fps | 79.3 ms | 126.2 ms | 128.9 ms |

Windows scaling was 125% for the first three rows (virtual displays) and 200% for the last row (the Mac’s existing 4K screen). The Mac stayed locked during our first remote unlock attempt on the 4K screen. For the sample above, someone unlocked the Mac locally.

Both UDP follow-ups showed H.264 video. At the end of the animation, Connection details reported 1193 and 31762 video packets received respectively, with zero missing in both cases. Both sessions completed the key tests. Earlier sessions stalled, so lock state alone doesn't explain the difference.

**Earlier runs**　The same build and devices, with a single 1920 × 1080 display on the Mac. We selected Balanced and ran each case once using either a routed private address or the Mac's Tailscale address.

| Connection | Pixels | Changes in 30 s | Small animation | Median key feedback | P95 | Slowest |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Private address · Share Mac screen | 1920 × 1080 | 138 | 4.6 fps | 83.4 ms | 115.5 ms | 119.9 ms |
| Private address · Compatible TCP virtual display | 1600 × 900 | 83 | 2.8 fps | 242.9 ms | 535.3 ms | 3590.8 ms |
| Direct Tailscale · Share Mac screen | 1920 × 1080 | 96 | 3.2 fps | 81.5 ms | 116.2 ms | 122.5 ms |
| Direct Tailscale · Compatible TCP virtual display | 1600 × 900 | 897 | **29.9 fps** | **111.5 ms** | 129.9 ms | 130.6 ms |
| After restart · Private address · Share Mac screen | 1920 × 1080 | 780 | 26.0 fps | 78.9 ms | 98.8 ms | 116.6 ms |
| After restart · Direct Tailscale · Share Mac screen | 1920 × 1080 | 670 | 22.3 fps | 68.6 ms | 113.0 ms | 116.5 ms |

**Method**　A small bar moved in a Mac test window at a target of 30 Hz. We counted changes in its position sampled from the Windows client window over 30 seconds. Sampling can miss frames. This measures a small animation only. For each of 30 Right Arrow presses, we timed the Windows key message to the first sample showing a color change on the Mac. The times include sampling delay. We verified 30 presses and releases per case. P95 is the 29th fastest reading. Values are rounded to one decimal place.

**Limits**　Other regression tests ran on Windows during the first two samples in the earlier table and finished before the remaining runs. Results for Share Mac screen varied considerably on both routes. We can't rank the routes or attribute the change to a restart. Ten direct Tailscale probes took 9–12 ms each, a separate network measurement.

**High Performance UDP**　The private route returned `MEDIA_NO_UDP` after about 14.5 seconds. After we clicked **Use Compatible TCP**, the password field was empty and the client did not retry sign-in.

All three earlier Tailscale sessions received a 1600 × 900 H.264 picture. None yielded a usable animation sample after unlock. Two checks showed a `direct` route while the Windows draw count stayed flat for about 9 and 8.5 seconds respectively. On the third run, with preferred H.264 hardware decoding off, video packets still arrived but the picture stalled. If the picture stalls, switch manually to Compatible TCP, which carries no Mac audio. [Remote setup and troubleshooting](TAILSCALE.en.md)

**Sound in High Performance mode**　In a separate direct Tailscale session, enabling sound showed AAC in Connection details. We played two test tones on the Mac, starting 1600 ms apart. The CorgiDesk audio session on Windows registered two signals starting 1594 ms apart. We did not check speaker output or sound over a sustained relay.

**Virtual display sizes**　We confirmed 1600 × 900 at 1× on both ends over Compatible TCP. Retina 2× produced 2560 × 1440 pixels at 1280 × 720 points and **3840 × 2160 pixels** at 1920 × 1080 points, the largest size verified here. We checked only the size of the 2× virtual display. After switching back to 1× and disconnecting, we confirmed the original 1920 × 1080 display returned.

**beta.31 local preview** · Windows 11 x64 at 125% scaling · macOS 27.3 · Private network, Compatible TCP, Balanced. These are historical click measurements.

| Measurement | Result |
| --- | --- |
| 1× virtual display, 1600 × 900 | A small moving bar at a target of 30 Hz. Windows drew 898 frames in 30.01 seconds, averaging **29.9 fps**. |
| Click to visible feedback | Same session. All 30 clicks landed on target. Median **103.1 ms**, P95 **134.4 ms**, slowest 197.4 ms. |
| Retina 2× targeting 1280 × 720 points | The Mac confirmed 1280 × 720 points. Windows received 2560 × 1440 pixels. We only verified the display size while locked. Frame rate and clicks at 2× remain untested. |
| Retina 2× targeting 800 × 450 points | The Mac kept 1600 × 900 points at 1600 × 900 pixels. This change to 2× did not take effect. |

In beta.31 we divided the change in **Connection details → Windows drawn** by elapsed time. This can include partial redraws. We timed mouse presses to the first observed color change, including sampling overhead. The beta.33 position and keyboard measurements use a different method, so the results aren't directly comparable.

**After using a virtual display** we restored the 1600 × 900 preset in the session. The Mac still reported extra displays shortly after disconnecting. A later check confirmed the original mirrored pair. If you reconnect immediately, check the layout and pointer position first. [Check actual sizes](USER_GUIDE.en.md#check-retina-dimensions)

### Choosing a client

These are product descriptions and published reports. We didn't benchmark the other tools on this Mac. A plan's advertised frame rate cannot be compared directly with the animation samples above.

| Tool | What to check |
| --- | --- |
| CorgiDesk | Connect from Windows to the Mac's built-in Screen Sharing. You don't need an account with CorgiDesk on a trusted LAN. Remote access requires a network path to the Mac. |
| [TigerVNC](https://github.com/TigerVNC/tigervnc) | An open-source, cross-platform VNC client and server. Check which authentication methods your existing VNC service supports. |
| [RealVNC Connect Lite](https://www.realvnc.com/en/connect/plan/lite/) | A free plan for non-commercial use. Review [what qualifies](https://help.realvnc.com/hc/en-us/articles/360029954811-What-is-non-commercial-use) before using it for work. |
| [UU Remote](https://www.ithome.com/1/036/865.htm) | IT Home reports an advertised rate of 30 frames per second for the free tier. Check the current app for plan details. |

### Checks by device and build

| CorgiDesk | Windows x64 | macOS | Observed result |
| --- | --- | --- | --- |
| 0.14.0-beta.33 public `331bcbb4` | 10 | 27.3.1 | Wired LAN. **Test connection** on an isolated Windows desktop received a Screen Sharing response from the intended Mac. No credentials were sent. This check did not cover sign-in or the first picture. |
| 0.14.0-beta.31 local preview `46e93cf6` | 11 | 27.3 | First pictures in three Compatible TCP virtual display sessions took about 4.69, 4.80 and 4.79 seconds. The lock indicator was on before the last two disconnects. A picture alone does not confirm control. [Before leaving](AWAY.en.md). |
| 0.14.0-beta.10 local preview `5ff33b17` | 11 | 27.3 | View only over a routed link. The lock indicator cleared even with `MEDIA_NO_UDP` and no picture. Switching manually to Compatible TCP showed 1600 × 900 in 4.2 s. Reconnecting to Share Mac screen in the same process initially showed the virtual size. A later check after disconnect confirmed one 1920 × 1080 display. Local authentication remains unverified. |
| 0.14.0-beta.9 local preview `851add97` | 10 | 27.3.1 | Wired LAN, 1920 × 1080 Mac desktop. CorgiDesk stayed connected after Windows Remote Desktop disconnected. We sampled 880 changes in the bar’s position in the client window over 30 seconds (29.3 per second). We didn’t measure monitor refresh or key feedback. |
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
