# 开发与验证

## 项目定位

CorgiDesk 从 Windows 或 Linux 桌面连接 macOS 原生「屏幕共享」。客户端仅接受苹果 3.889 握手、Mac 账号认证和非空的原生命令表。若对端未提供原生剪贴板，桌面可继续使用，剪贴板共享保持关闭。

## 参与开发

提交前请确认有权按 GPL-2.0-or-later 提交相关代码、图标、音效或其他材料。改编上游内容时保留版权和许可文本，在 THIRD_PARTY.md 标注来源、版本和改动。请在本地提交身份中使用可公开的姓名与邮箱，并在提交前核对暂存内容。请用虚构地址和数据复现问题。安全问题按 [SECURITY.md](SECURITY.md) 私下沟通。

## 构建

### Linux x86_64 预览版

按 [Linux 构建说明](docs/Linux.md#从源码构建)安装依赖并运行测试。桌面测试可使用 X11 或 Wayland。Linux 和 Windows 共用屏幕共享、剪贴板和文件传输协议。公开 DEB 适用于 Debian 12。Ubuntu 24.04 用户请使用 AppImage。

### Windows x64

推荐 Windows 11 x64、WinLibs GCC 16.1.0 UCRT POSIX、CMake 4.3.3、Ninja 1.13.2、Git for Windows 和 Python 3。其他兼容工具链可参考[从源码构建](USER_GUIDE.md#从源码构建)。Python 只用于测试和打包，纯构建可传 `-DBUILD_TESTING=OFF`。

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCORGIDESK_UI_TESTS=ON
cmake --build build --parallel 4
$env:CORGIDESK_ISOLATED_UI = '1'
ctest --test-dir build --output-on-failure
py tools/package.py build
```

窗口测试需要已登录的交互式 Windows 会话。上面的命令让测试窗口在独立桌面运行，避免日常键鼠操作干扰弹出菜单。没有交互式桌面时，用 `-DCORGIDESK_UI_TESTS=OFF` 构建并注明未测窗口交互。用 `ctest --test-dir build -N` 查看当前用例。完整测试机需具备 Media Foundation 的 H.264 解码能力和 WebView2 运行时。自动化连接测试只使用本机回环端口和虚构凭据。唤醒测试将请求截留在独立测试目录，等待 30 秒后用回环端口复查，确认不重新广播或自动登录。测试窗口截图位于构建目录的 `captures`，不会自动进入发布包。

改动时可先用 `ctest --test-dir build -R '^(copy_ui|clipboard_windows)$' --output-on-failure` 复现单个场景，提交前再跑完整测试。常用入口如下。

| 要复核的行为 | CTest 用例 |
| --- | --- |
| 首次连接、双语教程、离线手册 | `history_ui`、`release_safeguards` |
| 中文改名、文字粘贴、授权取件、核对和取消 | `office_trial_ui` |
| 同一地址多个标签、只读与切换 | `reuse_ui`、`tabs_ui` |
| 复制内容是否过期、清理时保留同名替换文件 | `copy_freshness_ui`、`copy_ui`、`clipboard_windows` |
| 传输中断、重名、重试 | `apple_desktop_transfer`、`transfer_ui`、`tasks_ui` |
| 反复建立和关闭网络连接、空闲与恢复 | `socket_lifetime`、`apple_desktop_idle`、`apple_desktop_recover` |

### v0.14 验收与兼容性

查看[实测兼容性](COMPATIBILITY.md)了解各版本的真机结果、已知风险和待测设备。请记录版本、系统、机型和网络条件，分别报告模拟测试和真机结果。跨网大目录回传期间曾发生 Mac 异常重启，原因未明，请勿尝试复现。

1. 使用获准的测试设备和账号。核对两台 Mac 的完整地址。分别在确认时切换标签、改网络或断开一台，另一台不能收到操作。仅查看时禁用远程操作。请求锁屏后返回查看，确认需要解锁。重启前保存工作，先取消一次，再由有权限的用户在 Mac 确认。
2. 在允许广播的局域网，启用网络唤醒，记录睡眠前的网卡地址。确认只发一次请求，对照 Mac 实际状态。端口不通时等 30 秒再检查，不广播第二次、不自动登录。禁用网络唤醒时可请现场人员唤醒。
3. 默认 CTest 使用固定的已签名清单和独立测试程序模拟更新。可另行运行 `build\update_test.exe --online` 读取公开列表并下载、核验 v0.13.0-beta.1，不安装。测试替换时只把 `update_test.exe` 复制到空目录并命名为 `update-rehearsal.exe`，传入该版已验证的下载目录。比较替换后的程序和备份哈希，复制备份到新目录后再次启动。不要对日用程序做这项测试。
4. 正式验收时使用已签名发行包，保持另一窗口连接并传输文件。选「退出后更新」，确认传输完成且最后退出前 EXE 不变。分别检查取消、断网、错签和正常安装。用同目录备份回退，复查设备、隐私偏好和新增设置兼容性。

### v0.13 真机验收

1. 使用独立测试账号和临时目录。先关闭共享，按 v0.11 的步骤验证中文输入、失焦、切换标签与只读。输入拼音后直接点标签或菜单，核对首次点击生效且未写入拼音。检查「Mac → 快捷键」三组默认值。改用键盘组合键、鼠标中键和侧键，验证冲突、长按、只读、恢复默认、八项 Mac 按键和跨标签生效。强制退出只检查选择窗口是否出现，按 Esc 取消。单独发送「聚焦菜单栏」，确认苹果标志高亮后按 ↓，手动选择「强制退出…」并按 Esc 取消。开启共享后复测改键后的复制、粘贴和文字收发。
   - 若「聚焦菜单栏」可用，开启「强制退出用苹果菜单」。用「发送」及临时改键分别展开苹果菜单，确认需要本人选择菜单项。只读时两种入口都不发送。取消、应用、恢复默认和断开后分别核对开关状态。
2. 单独授权共享，在文本编辑里预览、编辑、取消和发送中英文多行文字。检查不额外回车、失焦或核对失败时不粘贴。记录 Mac 的输入法和应用版本。
3. 分别从两端选择中文文件、同名文件、带隐藏项和空目录的文件夹。测试跳过、保留两份、取消单项、停止整批。保存后核对目录结构和内容，已有文件不被替换。用创建和修改日期不同的样本，检查访达简介和原名回传的 UTC 时间，分别记录文件、空目录和非空子目录。
   - 在发送预览核对「修改时间可能变化」的路径和数量。只包含空目录的子目录也要标出。根目录、空目录、普通文件及已跳过项不标。更改目标、重试和翻页后再次核对。
4. 先完成一项，在下一文件夹接近完成时断网。检查清单、最终位置和暂存目录。换账号或关闭共享时不能重试。原账号重连并授权后，只重传选中的未完成项。修改源文件再试，应提示重新选择。
5. 在上传发完但未收到回执时断开，先在访达核对后才能重试。复制到剪贴板中途断开时，确认没有发布部分结果。清除记录或退出后，已另存的文件仍保留。

记录 Windows 版本、Mac 机型、macOS 版本、网络、运行模式及逐项结果。`transfer_tasks`、`tasks_ui` 和 `shortcuts_ui` 使用本机临时文件和模拟对端，不能替代上述真机验收。

### v0.12 真机验收

1. 在可信局域网内用两台开启屏幕共享的 Mac，检查重名设备、端口与 IPv6 地址。离开附近列表再打开，检查发现结果是否重新获取。切换 VPN 后检查可达状态重置和手填地址连接。
2. 分别保存别名、分组、收藏和仅查看偏好，重启后按分组搜索。删除分组应保留设备，清空历史应保留收藏。在一个标签忘记另一标签仍在使用的 Mac，断开后检查资料未恢复。
3. 一台传文件，另一台打字，连续切换 20 次，拆出并合并一次。检查按键释放、候选词、剪贴板、缩放、显示器和音频。关闭传输标签时先取消，再检查停止传输。切断单台网络，确认另一台可继续操作。
4. 同一主机分别改变端口、账号、标准或高性能模式、仅查看、共享权限和网络，检查差异提示与取消。请求仅查看时不能复用可控制的桌面。相同设置返回原标签时检查原始权限。

`devices_and_permissions`、`nearby_services`使用虚构设备和服务记录。`devices_ui`、`saved_data_ui`、`tabs_ui` 在独立的临时目录中操作真实客户端和本机模拟服务，不能替代真机验收。

### v0.11 真机验收

每组记录 Windows 版本、Mac 机型和系统版本、网络、显示器、测试应用及结果。使用有权操作的测试设备和临时文件，公开反馈前去掉账号、地址及文件内容。回环连接和模拟输入法消息只能验证客户端行为。

1. 在标准模式核对目标，分别验证错误密码、关闭屏幕共享及正常登录。核对失败步骤和摘要，确认预览不会改动剪贴板。检查桌面显示前的按键不会在登录后执行。
2. 静置和最小化各 10 分钟。分别在拖动、中文选词、粘贴、发送文件时暂停测试线路的响应。从检查发出算起，分别模拟 5 秒和超过 15 秒无响应，各做 5 次。记录暂停、恢复或断开时刻，检查整屏刷新后才可操作，无卡键、重放、重复粘贴或重复文件。
3. 在 Mac 主动结束共享，确认不自动登录。另测断线后手动重连，核对密码和共享已清空、只读限制保留、缩放和可用显示器恢复。记录原显示器被移除时的表现。
4. 两端剪贴板各留一段不同的测试文字，关闭共享，勾选「Mac → Windows 输入法」。用 Windows 拼音在访达重命名、文本编辑、浏览器输入框分别输入「十二月报表 2026」和中英文标点。逐项记录实际结果，检查空格、数字、回车选词无额外按键，确认文字只出现一次。取消、失焦和切到只读时不应提交。核对两端剪贴板内容未变且无剪贴板传输。切回 Mac 输入法和粘贴不计入通过。

Windows 直接输入表情暂缓开发，不纳入 v1.0 验收。通过远端 Mac 应用的「编辑 → 表情与符号」插入和通过剪贴板传输的结果单独记录。

## 代码入口

- `src/window.cpp` 管理窗口生命周期和会话切换。`frame.cpp` 处理标题栏、窗口按钮和边缘命中，`controls.cpp` 绘制连接页和历史面板，`toolbar.cpp` 绘制会话工具栏和悬停提示，`input.cpp` 处理键鼠。界面通过 DirectWrite 使用 Windows 自带的 Segoe UI、Microsoft YaHei UI 和 Segoe MDL2 Assets。修改布局后请检查中英文和最小窗口宽度。
- `src/tabs.cpp` 管理同一进程中的标签、窗口、权限比较和关闭确认。`device_center.cpp` 管理设备列表和编辑，`discovery.cpp` 负责按需发现、端口检查与本机网络变化通知。`devices.cpp` 单独保存设备资料，与历史共用 `private_file.cpp` 的 DPAPI 读写和文件锁。
- `src/dialog.cpp` 统一绘制传输、剪贴板、隐私和历史对话框。`src/input.cpp` 在 Windows 原生菜单上绘制应用配色。请复核中英文、明暗主题、长路径、键盘焦点和取消操作，保留系统文件选择器。
- `src/guide.cpp` 用固定示例绘制四步离线教程，不能读取登录框、剪贴板或远端画面。更新时复核 `history_ui` 输出的两种语言和四页示意，更新 `MAC_SETUP.md`、`MAC_SETUP.en.md` 和 `docs/setup-*.png`。
- `src/feedback.cpp` 按 Windows 设置控制动效计时器，并管理提示音和本机偏好。两段原创 WAV 由资源脚本嵌入，异步播放。只有连接等待和过渡期间需要动画定时器。窗口测试在临时配置目录中关闭提示音。
- 柯基图标的矢量源文件是 `assets/icon.svg`。任务栏和连接页共用 `assets/CorgiDesk.ico`，连接页读取其中的 128 像素图标。更新时请从 SVG 导出 16、20、24、32、40、48、64、96、128 和 256 像素的透明 PNG，合成 ICO，并更新中英文截图。
- `src/history.cpp` 仅在用户选择保存、客户端收到首帧后记录地址、端口、可选用户名和时间。历史按主机和端口去重，最多 10 条，加载和更新时清理 90 天未使用的记录。取消保存立即移除对应值，密码不得进入历史。
- `history.txt` 内为当前用户的 Windows DPAPI 密文。本机的 UTF-16LE 明文记录须经用户确认才能导入，日期从导入算起。临时文件也只写密文。读写或解密失败时保留原文件。
- `PRIVACY.md` 和 `PRIVACY.en.md` 随包分发，也通过 `assets/CorgiDesk.rc.in` 嵌入 EXE。`src/privacy.cpp` 直接读取资源并离线显示，请保持两份说明为 UTF-8 纯文本段落。
- `src/viewport.hpp` 只使用本地物理像素，绘制和鼠标换算共用同一矩形。
- `src/transport.cpp` 使用 WinSock 处理 DNS、非阻塞 TCP 和事件等待。`session.cpp` 在网络线程中驱动苹果会话，处理画面、输入和取消。`apple_wire.hpp` 按网络字节序读写，有界缓冲区允许跨包解析。
- `src/viewer_clip.cpp` 处理手动传输和快捷键。`windows_clip.cpp` 检查前台焦点和剪贴板序号。跨设备粘贴前须核对 Mac 返回的文字。
- `src/shortcuts.cpp` 管理会话内的快捷键和文字预览。`keyboard.hpp` 定义键位冲突和 Mac 组合键，`session.cpp` 在一个命令内依次按下、逆序释放。
- `src/transfer_tasks.hpp` 记录顶层项目、目标账号及回执状态，`task_list.cpp` 管理任务查看、取消和重试。`native_transfer.cpp` 负责选择、核对、冲突处理和调度。清单由程序内各窗口共享，不写入设备文件或诊断摘要。
- `src/apple_session.cpp` 处理 RFB 3.889 的桌面会话、能力协商和剪贴板请求。`src/apple_clip.cpp` 对纯文本进行打包和限长解压。桌面客户端在握手时声明支持的剪贴板与文件接收能力，不自动订阅内容。用户授权由 `Window::applyClipboard` 单独控制，未开启时禁止传输。
- `src/apple_channel.cpp` 使用 Nettle、GMP 和系统随机源执行类型 30 登录、会话密钥协商和双向加密记录。握手和记录校验失败后终止连接。没有远端身份认证。
- `src/apple_desktop.cpp` 逐行接收原始像素，并处理 Apple Zlib、布局和光标缓存。`src/apple_tiles.cpp` 处理 1011 编码。量化表和细化缓存按连接保存，尺寸改变时重建图块位置记录。
- `src/apple_policy.hpp` 只在省流量模式下判断大块画面的到达时间。至少 16 KiB 的更新连续两次耗时达到 180 ms 时降档，继续降档至少间隔 5 秒。恢复一档需连续 16 次不超过 65 ms 且距离上次调档至少 15 秒。仅在收到单屏布局并支持命令 8 时申请缩放。
- 标准模式的省流量档还会控制文件上传。每累计 32 KiB 文件消息，下一批安排在约 60 ms 后。只累计文件通道新增的字节，目录和小文件共享额度。到期时间交给网络事件循环，等待期间继续处理输入和取消。切出此档即清除等待时间。测试 `apple_desktop_transfer` 覆盖切换和取消，`transfer_ui` 核对菜单及发送确认窗口。
- `src/frames.hpp` 合并更新区域，`canvas.cpp` 把区域上传到 Direct2D 位图。持锁期间不执行窗口呈现。
- `src/apple_files.cpp` 在会话线程每次发送最多 32 KiB，接收每块最多 64 KiB。`transfer_tree.cpp` 负责可取消的后台扫描、上传前复核、目录暂存和按文件身份清理。`native_transfer.cpp` 在发送前确认目标，每个顶层项目按顺序传输并每秒读取进度，`transfer_paths.hpp` 检查文件名并解析 Windows 拖放或粘贴的文件列表。`native_image.cpp` 使用 Windows WIC 编解码。
- `src/apple_media.cpp` 在网络线程处理双 UDP 通道和接收报告。`media_offer.cpp`、`media_rtp.cpp` 分别处理协商和认证组帧。`media_video.cpp` 仅在高性能模式加载系统 Media Foundation，试解合成的 HEVC 4:4:4 帧后决定是否向 Mac 声明支持。支持 NV12、AYUV 输出。解码器要求更多输入时保留状态。只有拿到可显示的图像，才标记首帧并更新界面。
- `media_audio.cpp` 的独立线程负责有上限的音频队列和 PCM 播放。`web_audio.cpp` 通过内置加载器启动 WebView2。固定页面由进程在内存中提供，使用 WebCodecs 解码 48 kHz 双声道 AAC-ELD。与页面之间只交换音频和状态，不向 WebView2 传输登录信息。每次只交给解码器一帧。已启动的解码器失败后最多连续重试 3 次，成功解码后重新计数，缺少运行时不重试。
- `cmake/Dependencies.cmake` 锁定上游版本和 SHA-256。更新依赖时一并更新 `tools/package.py` 的源码包哈希，保留许可文本。

## 验证范围

`tests/history_test.cpp` 验证密文读写、损坏保护、90 天边界、明文记录导入、端口、IPv6、中文、排序、容量及跨窗口删除。`tests/history_ui.py` 用临时目录和系统 DPAPI 独立检查实际写入，覆盖默认不保存、只记地址、另存用户名、失败登录、取消即删、重启回填、键鼠操作、处理明文记录的三种选择和中英文隐私说明。另在「关于」中打开许可全文，滚动至末尾，返回简介并检查滚动位置。打包前会逐一核对 EXE 中的五份许可原文。生成发布截图请只使用虚构地址和用户名。

`tests/loopback.py` 模拟苹果握手、Mac 账号登录、光标、原始图块和尺寸更新，覆盖拒绝其他握手、缺少扩展、异常长度、未知编码、取消和分段传输大画面。`tests/connection_test.cpp` 检查网络字节序、缓冲边界、局部更新和按键映射。

`tests/ui_smoke.py` 检查合并标题栏、窗口按钮、顶栏语言切换、主题与连接提示音、两栏表单、输入纠错、连接取消、画面模式方向键切换、三档工具栏布局、加密提示、缩放、悬停提示、剪贴板弹窗、四角颜色、全屏、只读、断开、坐标、键盘和中键拖动。窗口测试用地址框隐藏判断首帧到达。RDP 下通过重定向绘制获取 Direct2D 客户区。`tests/stream.py` 在 3840 × 2160 桌面上，按每秒 60 次的目标发送 180 个 1024 × 512 的 Apple Zlib 压缩区域，检查末帧和未更新区域。该测试仅测本机合成负载，不能代表整帧视频或跨网延迟。

剪贴板测试覆盖双向文字、窗口中的 F6 请求、只读保护、长度限制、中文和换行。`tests/windows_clip_test.cpp` 使用独立窗口站的剪贴板。`tests/clipboard_ui.py` 在独立临时目录中检查快捷键、主动关闭共享和缺少原生剪贴板时的行为。

`apple_desktop_startup` 模拟只推送右上角局部画面的 Mac。标准模式按实际覆盖范围等待首屏，开始推送后 250 ms 仍缺块时请求一次全屏，再等最多 1500 ms 后允许渐进显示。`startup_complete` 检查正常分块时没有多余请求，`startup_timeout` 检查未收到补帧时不会永久等待。

`tests/apple_desktop.py` 模拟苹果布局、光标缓存、尺寸确认、精细滚动和自动推送。用 Windows AES 独立构造加密记录。`apple_desktop_slow` 每 32 ms 传输约 4000 字节，检查两次慢更新后从 1280 × 720 降到 960 × 540。`apple_ui` 在独立临时目录检查实际窗口解码像素、加密标签、画面与传输菜单分组和剪贴板设置。还会交替执行窗口截图和重绘，预热 16 次后检查接下来 96 次的私有内存增量是否低于 128 MiB。`frame_store` 检查截图后待刷新的区域仍能交给窗口绘制。测试仅使用回环网络。

`tests/apple_tiles_test.cpp` 验证位流、边缘裁剪、细化、缓存以及损坏数据。可选回放使用 [Marionette 的四个公开样本](https://github.com/TuringSoftware/Marionette/tree/854290c3f68b9f6e46e73fc097eb10842d10f0ac/Packages/AppleScreenSharing/Tests/ARDProtocolTests/Fixtures/adaptive)。按文件名顺序给 `apple_tiles_test.exe` 传入四组 `x y w h 文件路径`，最后传一个原始像素输出路径。2048 × 64 BGRA 数据的 SHA-256 应为 `f39cbc17c9377392ebc929922f5dba500187ff331320e2884f513fe704ba2680`。这些样本未随包分发。

`tests/apple_clip_test.cpp` 覆盖压缩结尾、混合格式、UTF-8、UTF-16 和异常长度。`tests/apple_peer.py` 模拟 Mac 账号认证、会话选择、缺失能力、分段收包、过期响应、写入核对和 Mac 主动断开。`tests/paste_ui.py` 使用仅链接内存剪贴板的 `clipboard_fixture.exe` 测试 F6、F7、自动粘贴、内容不一致、失焦和只读模式。便携包不包含该测试程序。

`apple_desktop_display` 测试覆盖画质、长边限制、多屏和鼠标坐标。`tests/image_test.cpp` 仅使用内存位图。`tests/apple_transfer.py` 覆盖 33 MiB 加密往返、空文件、收据、跨块 zlib 历史、取消、断线和下载中途出现同名文件。`tests/transfer_ui.py` 使用临时文件和内存剪贴板测试拖放消息、左 Ctrl+V、只读、排队以及 64 MiB 上传期间取消。`tests/copy_ui.py` 模拟访达提供文件地址或只返回文件名和图标，验证左 Ctrl+C 补取路径、失焦保护、名称核对、带附加数据的文件头、180.8 MB 文件与中文文件、取消及缓存释放。`tests/windows_clip_test.cpp` 在独立窗口站验证真实 CF_HDROP、复制操作和剪贴板变更保护。

`apple_desktop_display_switch` 验证同分辨率切屏、单屏与合并画面切换后只请求一次完整画面，重复布局通知不重复请求。`apple_desktop_display_resume` 验证暂停时切屏或改变分辨率，保留完整刷新直到恢复；一次 1×1 保活响应不能代替完整画面，没有显示变化时仍使用局部更新。这两项使用模拟对端，不替代真实 Mac 热插拔验收。

`apple_desktop_display_remove` 模拟移除当前选中的第三块屏。Mac 先发送合并桌面的一个图块，再报告双屏并只推送主屏。验证客户端重新选择全部屏幕后两边的像素均正确，重复布局不会再次切屏，移除最后一块副屏后只显示主屏，镜像不参与选择。`apple_desktop_display_invalid` 和 `apple_desktop_display_unconfirmed` 分别验证图块超出新布局、下一条画面数据未确认布局变化时仍然拒绝该更新。

`tests/apple_media.py` 用 Windows AES 独立构造 SRTP，检查序号回绕、错误认证、重复包、缺包刷新、拒绝与超时。H.264 测试包含 B 帧，正常缓冲期间不应请求关键帧。音频测试覆盖连续静音帧、坏帧后恢复、重试次数和运行时缺失。`hevc_444_packetization` 检查样本的色度格式和组帧字节。只有本机通过 4:4:4 试解时才检查 HEVC 输出像素，否则验证客户端拒绝未协商的格式。`tests/media_ui.py` 从连接页进入高性能模式并核对视频颜色。所有协议样本都是合成数据。

目录回归覆盖加密混选、空目录和零字节文件、257 个子项、跨文件压缩、层级回退、截断、同名保护及取消清理。`tests/copy_ui.py` 和 `tests/transfer_ui.py` 使用内存剪贴板检查访达取路径、失焦保护、目标目录确认及修改。`tests/transfer_ui.py` 还会点击常用目录，在访达选取时模拟鼠标、快捷键和取路径响应，核对整批目标、失焦、多选、返回及迟到响应。选中项和拖放落点都不能证明访达当前目录。回归时还应确认左 Ctrl+V 不会复用上次路径，取消或剪贴板变化不会上传。实机请混选一个普通文件和一个带中文、空目录及隐藏项的文件夹，双向检查相对路径及 SHA-256，再检查取路径后的 Mac 剪贴板、同名改名和中断残留。

实机建议先在原 TCP 线路切换画质与缩放，用无敏感信息的图片、小文件和超过 32 MiB 的文件双向收发并比对内容。在访达复制多个文件，验证 Windows 只需选一次保存目录。再验证拖入、粘贴、取消及同名文件处理。在访达按左 Ctrl+C 复制多个文件，等文件就绪后到资源管理器粘贴并比对内容。随后在 Apple 芯片 Mac 的可信内网试用高性能，确认现场无人使用后再连接，测试滚动、音频、静音和断开后实体屏恢复。模拟数据无法验证真实系统声音输出和现场网络延迟。

实机验收高性能模式时，分别测试三档虚拟屏、运动画面、彩色小字、持续音画同步、静音和恢复、断开重连。检查没有 HEVC 4:4:4 时是否实际协商到 H.264。对比有无 WebView2 的设备，确认解码失败只影响声音。避免把本机合成帧测试写成真实 Mac 验收结果。

实机验收剪贴板时，先保持登录页默认关闭，进入加密桌面后在顶栏「剪贴板」勾选「共享 Mac 原生剪贴板」并应用。用无敏感信息的中英文和表情互传，检查 F6、F7、左 Ctrl+C 和左 Ctrl+V，再验证切换焦点、只读、关闭共享和断开重连后默认关闭。另测登录页预先开启。测试会替换两端剪贴板。

在真实 Mac 上验收时，先用现有共享设置和均衡模式。检查滚动长网页、输入、拖动窗口、四角点击、切换分辨率和断开重连。保持网络与内容不变，再对比其他模式。反馈请附 Windows 和 macOS 版本、分辨率、缩放比例、网络类型以及工具栏读数。请勿提交主机名、真实 IP、密码、敏感截图或个人数据。

## 发布

`tools/package.py` 生成便携包、同版本离线源码包、无 Git 历史的仓库快照、单独的 EXE 和 SHA-256 清单。离线包提供 `vendor-cache`，无需重新下载依赖。编译器和系统 SDK 由构建环境提供。要从源码重建静态依赖，可用 CMake 的 `cmake -E tar xf` 解开每个 `.src.tar.zst`，在 MSYS2 UCRT64 环境中按各自的 PKGBUILD 构建。

构建版本以根目录 VERSION 为准，例如 0.14.0-beta.33 对应标签 v0.14.0-beta.33。CMake 生成 Windows 资源和程序清单，预览版序号为 1 至 65534，正式版的第四段为 65535。更新开发版本时同步修改双语使用手册的构建示例、[Linux 安装说明](docs/Linux.md#安装)中的包名和更新记录。发布前解压本地离线源码重新构建，再从便携包启动程序并跑窗口测试。公开源码通过同版本 Git 标签提供。

普通推送和拉取请求只做构建和检查。手动运行 Windows x64 可以下载未签名测试包。向本仓库推送新版本标签会触发自动发布，必须配套使用下方的本地签名命令。版本标签的 CI 测试包只供排查问题。公开下载使用发布机签过名的那组文件。

每次向 GitHub 发布通过验收的新版本，都要同步发布对应的 Release。开发期间，首页保留最新公开下载。准备发布时，在待发布提交中同时更新英文 README.md 和中文 README.zh-CN.md 顶部的免安装包、发布说明链接，以及 SIGNING.md 的验证示例和更新记录。首页不链接额外源码 ZIP；公开主分支在附件验证通过后才更新。

### 版本和隐私

- 每次分发新构建都递增 VERSION，预览版也有独立序号。核对 Windows 属性、双语说明和更新记录后，用 `git tag v0.12.0-beta.1` 这样的本地标签标记对应提交。请勿移动已交付的标签。复测同一版本时可指定不同的 `--output-root build-check/dist`。
- 本地 `*-repository.zip` 仅收录构建、测试、文档、许可和维护文件，不含提交记录、个人设置或 vendor-cache。使用固定文件顺序、时间和无压缩 ZIP 格式，可在另一台机器上从 Git 标签重建出完全相同的字节。发布任务核对其签名摘要，仍会拒绝源码不符。打包检查常见的私钥、令牌、个人路径及邮箱格式，截图和文字仍需人工复核。
- 本地 `*-source.zip` 另含固定的依赖归档和构建脚本，保留用于签名前的离线重建。v0.14 起，两份源码 ZIP 都不上传为 Release 附件。用户通过 `git clone` 和对应版本标签取得源码；构建脚本下载并核验固定依赖。
- 自 beta.32 起，Windows 的清单仍保留原有四项摘要，兼容现有更新器。用 `verify_release.py --public-only` 核对两个 Windows 下载件。Linux 清单记录 DEB、AppImage 和 Windows 清单的摘要。使用 `--linux` 核对这三项。发布工具还会将 Linux 源码逐文件对照同一次构建的仓库快照。
- 发布前检查 [私密漏洞报告](https://github.com/chenhm26/CorgiDesk/security/advisories/new)、SECURITY.md、关于窗口和双语说明。实机兼容性记录应注明具体系统、架构、模式和测试范围，模拟连接单列。

### 签名前核对源码

在已经审核的源码根目录使用 `python tools/package.py build` 或 `python -m tools.package build`。默认生成未签名开发包，不触发第二次编译。

指定 GPG、Windows 签名或两者时，工具先生成待交付的离线源码包，在空目录中解压该包，用 CMake、Ninja 和本机 MinGW-w64 工具链以 Release 模式只构建 CorgiDesk。重建时从包内 `vendor-cache` 读取依赖。只有重建结果与暂存的未签名 EXE 完全一致时才允许签名。缺失依赖、编译失败或校验不符会终止打包。请检查源码、编译器、构建参数和构建目录，使用相同环境重新构建。

如果同时启用两种签名，工具在复核通过后对 EXE 的临时副本进行 Windows 签名，再生成便携包和最终校验清单，最后用 GPG 签署清单并验签。此检查只能确认本机重建结果一致，发布前仍应审核源码、依赖和构建脚本。

### GPG 发布签名

本地开发和普通 CI 构建保持默认设置，不接触正式密钥。发布负责人审核变更和测试结果后，在可信的 Windows 机器上用 GPG 对最终 `SHA256SUMS.txt` 做分离签名。GPG 和 Windows 代码签名可以独立使用。下载者的检查步骤见 [下载验证](SIGNING.md)。

#### 首次发布前

1. 使用 GnuPG 2.2 或更高版本。验证脚本核对签名状态和主密钥指纹。支持 [`--assert-signer`](https://www.gnupg.org/documentation/manuals/gnupg/Operational-GPG-Commands.html) 时还会传入指定指纹。脚本先从 PATH 中的绝对目录查找 `gpg.exe`，也支持 Git for Windows 默认安装位置。确保当前环境只使用已核对的程序和密钥库。
2. 先检查已有主密钥。若没有专用密钥，发布负责人在受控设备上执行下方单独列出的生成命令。通过 GPG 提示设置强口令，离线保管加密备份和撤销证书。切勿把口令写进命令行、仓库、日志或普通 CI。打包时只接受主指纹匹配且唯一用户标识为 `CorgiDesk Release` 的专用公钥。不要填写邮箱、姓名或注释。打包脚本在内存中核对导出结果，排除照片属性。发现其他身份时直接停止，不修改原密钥。
3. 通过另一条可信渠道告知下载者完整主密钥指纹和验签工具来源。更换或撤销密钥时，先通过可信渠道公告。只有通过独立渠道核对后才可将指纹用于验签。

```powershell
$gpg = Get-Command gpg.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty Source
if (-not $gpg) { $gpg = "$env:ProgramFiles\Git\usr\bin\gpg.exe" }
& $gpg --version
& $gpg --list-secret-keys --fingerprint
```

仅首次创建专用密钥时运行。示例使用两年有效期，届时需提前续期或轮换。详见 [GnuPG 密钥管理](https://www.gnupg.org/documentation/manuals/gnupg/OpenPGP-Key-Management.html)。

```powershell
& $gpg --quick-generate-key 'CorgiDesk Release' ed25519 sign 2y
& $gpg --list-secret-keys --fingerprint 'CorgiDesk Release'
```

#### 打包与复核

先按 [Linux 构建说明](docs/Linux.md#从源码构建)核对 Linux 构建和测试。将 `tools/package_linux.py` 生成的整个目录复制到发布机，以下用 `$linux` 指向此目录。保持两端源码逐字节一致。

从源码根目录运行 `python tests/gpg_release.py build "$linux"`，将 `build` 换成已编译的 Release 目录。演练只用临时密钥和临时输出目录，覆盖错误指纹、额外身份、源码无法编译、同版本构建不一致、签名损坏、文件被改或缺失和单文件验签。完成后删除临时密钥和产物。此步骤需要同目录下的 GPG 和 gpgconf。

下列命令只写本地文件。使用已审核的构建目录和新版本号，保持签名密钥由 GPG 管理。在 GPG 提示框中解锁密钥。

```powershell
$fp = Read-Host '经独立确认的 GPG 主密钥完整指纹'
python tools/package.py build --output-root dist/approved --linux-dir "$linux" --gpg-fingerprint "$fp"
if ($LASTEXITCODE -ne 0) { throw '打包失败' }
$version = (Get-Content -LiteralPath VERSION -Raw).Trim()
python tools/verify_release.py "dist/approved/CorgiDesk-v$version" --fingerprint "$fp"
if ($LASTEXITCODE -ne 0) { throw 'Windows 验签失败' }
python tools/verify_release.py "dist/approved/CorgiDesk-v$version" --fingerprint "$fp" --linux
```

完整验签成功后分发九个文件，包括 EXE、便携 ZIP、DEB、AppImage、两份校验清单、两份分离签名和一份公钥。离线源码包和仓库快照在本地保留。签名后不改动文件或清单换行符。签名、导出或复验失败会停止打包。请排查失败原因，保留签名选项。

#### 同步发布到 GitHub

在发布机安装 GitHub CLI 并登录维护账号。确保 `origin` 指向本项目的 GitHub HTTPS 地址。先将 `.github/workflows` 和 `tools` 的变更单独审查并合入主分支。再从最新的公开主分支准备一个仅含公开文件的版本提交，核对邮箱、版本号、发布说明和双语下载链接。保留内部历史。发布说明放在构建目录，保持工作区干净。此时暂不推送主分支和标签。

在该版本提交的干净工作区完成构建和验收，用已核对的指纹执行下列命令。它会自动从本地离线源码包重建、对比程序、在本机用 GPG 签署清单，随后推送标签并上传九个公开文件到 Release 草稿。如果已按上节完成签名，把 `--build build --linux-dir "$linux"` 换成 `--folder "dist/approved/CorgiDesk-v$version"`，可直接使用已验证的文件。

```powershell
$commit = git rev-parse HEAD
python tools/publish_release.py publish --build build --linux-dir "$linux" --fingerprint "$fp" --commit "$commit" --notes build/release-notes.md
if ($LASTEXITCODE -ne 0) { throw '发布准备失败，请核对签名、标签和草稿附件' }
```

命令成功表示草稿已就绪。打开 [Windows x64](https://github.com/chenhm26/CorgiDesk/actions/workflows/windows.yml) 查看该标签的运行结果。只有 Windows 构建、测试和打包以及 Linux 构建和测试都通过后，`publish` 作业才会下载草稿，核对标签、提交、签名、全部文件哈希和仓库快照，随后公开 Release。带 `-beta.` 的版本标为预发布。公开文件重新下载验签通过后才快进更新 `main`。主分支的普通推送还会只读核对当前版本的公开下载。签名私钥只保留在发布机。

如果测试失败，草稿不会公开。如果只有标签，缺少签名草稿或附件，工作流会停止。修复上传问题时，核对原签名文件，只补齐缺失附件，再重跑原标签的失败作业。公开后检查失败时，先核对公开附件和主分支，再重跑。工具不会覆盖已有附件或强制更新分支。需要修改已推送的代码时使用新版本号，保留原标签。

#### 后续的 Windows 签名

公开并积累发布记录后，可根据 [SignPath Foundation 条件](https://signpath.org/terms) 评估申请资格。届时核对所有依赖的许可证及来源，公布贡献、审核、签名批准角色和隐私政策，启用多因素认证，并为可核验的构建设置人工批准。当前未接入该服务。签名服务或证书变更后，仍需最后生成并签署校验清单。

### Windows 签名

默认打包不签名。需要签名时请使用 PowerShell 7 或可执行本地脚本的 Windows PowerShell，以及 Windows 个人证书库中带私钥的代码签名证书。用证书指纹和签发方提供的时间戳地址设置当前进程的环境变量，再运行以下命令。

```powershell
py tools/package.py build --sign-with $env:CORGIDESK_CERT_THUMBPRINT --timestamp-server $env:CORGIDESK_TIMESTAMP_SERVER
```

只对临时副本执行 SHA-256 签名，要求签名有效、证书指纹匹配且带时间戳。校验通过后才生成压缩包和校验清单。失败时停止打包，保留原程序和已有的发布文件。请勿提交私钥或证书密码。

### 依赖维护

在完整仓库的根目录按需运行以下两项联网检查。它们都不会安装软件或修改锁文件。离线源码包不含分栏原型，只有第一项适用。

| 命令 | 检查内容 | 如何处理结果 |
| --- | --- | --- |
| `py tools/check_dependencies.py` | 比较 MSYS2 发布目录和固定的 WebView2 Loader、Nettle、GMP、zlib 版本 | 有新版时返回 1。先核对版本说明和安全公告，网络或索引异常时查看错误输出 |

[依赖检查工作流](.github/workflows/dependencies.yml)每月独立运行这两项检查，也可以手动触发。Dependabot 每月检查工作流使用的 Actions。本地构建 Windows 客户端不需要 npm。升级前核对上游版本说明、安全公告、许可证和源码。同步 CMake、打包脚本、二进制与源码哈希和 THIRD_PARTY.md。使用新构建目录完成测试和离线重建。涉及登录、加密和媒体解码时重点回归失败断开、加密传输和音视频播放。
