# 更新记录 / Changelog

## 0.14.0-beta.9 · 预发布 / Prerelease

- 连接页可直接「查找附近的 Mac」。找不到时按 Esc 返回，仍可手填地址。附近查找需要你主动点击。
- 填好地址后可先「测试连接」，无需账号或密码。程序会提示地址解析、端口、服务响应或超时问题。测试通过后仍需核对设备，登录时才会检查账号权限。
- 标准模式下，若 Windows 输入法漏掉表情或生僻字，可开启本次共享，再到「会话设置 → 输入法」选择「Windows 输入法 · 特殊字符用粘贴」。含这些字符的整次选词会替换 Mac 剪贴板，请勿用于敏感内容。
- 改善高性能模式断开数秒后重新连接时声音迟迟不出的问题。每次连接仍默认静音。
- 修复标准模式切换同分辨率显示器、暂停后恢复或移除当前显示器时可能出现的旧画面、黑屏和断线。
- 高性能单屏可在「会话设置 → 虚拟屏」选择跟随窗口、自动 Retina 或强制 2×，并查看 Mac 实际采用的尺寸。
- 拖放文件时，支持的 Mac 会返回落点目录。核对目录和文件清单后点「发送」才会上传。
- 鼠标和触控板可分别调整滚动速度、方向，并在本机试滚。指针大小默认跟随 Windows 屏幕缩放。
- 快捷键支持本机通用或按已保存的 Mac 单独设置，可在发送前试按。「远程操作」可释放按键和鼠标、切换 Mac 桌面空间。
- 开启共享、左 Ctrl 映射和跨设备快捷键后，左 Ctrl + V 可将 Windows 截图发到 Mac，核对后粘贴一次。取回重复文字时会复查，仍相同则保留 Windows 剪贴板。可按 F6 主动取回。
- 高性能模式也可选用 Windows 输入法。新增「帮助 → 出门前检查」和「黑屏或无法操作」。
- 新增 Linux x86_64 桌面预览源码。标准模式支持键鼠及文字、图片共享，构建方法见 docs/Linux.md。

- Open **Find nearby Macs** directly from the connection form. Press Esc to return to manual entry. Discovery starts only when requested.
- Enter an address and choose **Test connection** before entering credentials. The check distinguishes name, port, service and timeout problems. Check the device yourself. Account access is tested during sign-in.
- If the Windows IME drops emoji or rare characters in Standard mode, enable sharing and choose **Session settings → Input method → Windows IME · Paste special characters**. The entire selection containing those characters replaces the Mac clipboard. Avoid sensitive text.
- Reduced the audio startup delay when reconnecting after a few seconds in High Performance mode. New connections still start muted.
- Fixed stale frames after switching displays or resuming the viewer, and black areas or disconnects after removing the selected display in Standard mode.
- High Performance sessions can match a single virtual display to the window with automatic or forced 2× Retina scaling. Session settings show the sizes accepted by the Mac.
- Dropping files over a supported Mac now fills in the folder reported for that location. Check the folder and file list before clicking **Send**.
- Adjust scrolling speed and direction for the mouse and touchpad separately and test them locally. The pointer follows Windows display scaling by default.
- Preview shortcuts and save them for this PC or a saved Mac. Remote actions can release keys and mouse buttons and switch Spaces.
- Enable sharing, Left Ctrl to Command and cross-device shortcuts to send a Windows screenshot with Left Ctrl+V and paste it once after verification. When a second read returns the same Mac text, Windows keeps its clipboard. Press F6 to fetch the text deliberately.
- Windows IME is available in High Performance mode. Help now includes Before leaving and Blank screen or no control.
- The Linux x86_64 source preview supports keyboard, mouse, text and images in Standard mode. See docs/Linux.md for build instructions.

## 0.14.0-beta.8 · 开发预览 / Development preview

- 修复标准模式下移除正在查看的显示器后，合并画面可能只显示主屏、其余屏幕变黑的问题。当 Mac 自动回到合并视图且仍有多个独立屏幕时，客户端会重新选择所有显示器。只剩一个屏幕时直接显示它。
- 修复同一操作偶发的 `PROTOCOL` 断开。若 Mac 先发来一个属于合并桌面的图块，客户端会等下一条布局确认移屏及图块范围，再请求完整画面。

- Fixed a black area in Standard mode when the selected monitor was disconnected. If the Mac returns to the combined view with multiple displays still active, CorgiDesk reselects all displays to restore the full picture. A single remaining display needs no extra switch.
- Fixed an intermittent `PROTOCOL` disconnect during the same operation. When a combined-desktop tile arrives early, the viewer checks the next layout for the removal and the tile bounds before requesting a full picture.

## 0.14.0-beta.7 · 开发预览 / Development preview

- 标准模式切换到同分辨率显示器后，请求一次完整新画面，避免依赖局部更新而残留上一块屏幕的内容。
- 最小化或切换标签暂停画面期间，保留显示器或分辨率变化后的完整刷新请求；恢复查看时补齐画面。没有显示变化时仍使用局部更新。
- 新增两项模拟回归，覆盖同尺寸切屏、单屏与合并画面切换、暂停时切屏或改变尺寸，以及重复布局通知。真实 Mac 上的新增副屏空白区域残留仍待单独复测。

- Standard mode requests a complete picture after switching between monitors of equal size, so incremental updates do not leave content from the previous monitor behind.
- Screen or resolution changes during suspended viewing retain a pending full refresh until viewing resumes. Resuming an unchanged desktop still uses incremental updates.
- Two new simulated regressions cover equal-size monitor changes, combined and individual displays, changes while suspended, and repeated layout notifications. The previously observed empty-area artifact after adding a Mac display still needs a separate live retest.

## 0.14.0-beta.6 · 预发布 / Prerelease

- 连接页顶栏直接切换界面语言；模式卡片区分共享屏幕与虚拟显示器。菜单勾选更清晰，界面动效始终遵循 Windows 设置。
- GitHub 首页默认英文，提供简洁中文首页与完整双语使用手册，保留最新 Windows 下载入口。
- Release 提供运行包与签名校验文件，源码通过 Git 标签获取。发布前仍检查离线重建、程序与源码对应关系及自动更新兼容性。

- Switch languages directly from the connection header. Mode cards distinguish the shared screen from a virtual display, menu checks are clearer, and animations follow Windows settings.
- A short English homepage and Chinese translation link to full bilingual user guides and the current Windows download.
- Releases provide binaries and signature files; source is available at the matching Git tag. Offline rebuilding, signed source correspondence and updater compatibility remain checked before publication.

## 0.14.0-beta.5 · 开发预览 / Development preview

- 连接页集中展示模式和权限。工具栏保留传输、全屏、会话设置与断开。侧栏随当前标签切换。按 Alt + 空格可从窗口菜单聚焦工具栏。
- 进入设备列表或翻页时检查一次本页端口。同网直连后，可靠的网卡地址会自动填入唤醒窗口，仅留在当前网络的本次运行中。核对后手动确认广播。
- 新配置默认关闭连接提示音。高性能会话初始静音。切换只读会关闭共享，恢复控制后请重新授权。
- 打开共享设置不再取消传输。首次从传输菜单开启共享后，返回菜单等待选择。可在传输中查看任务。
- 改善窄窗、中英文、高对比度和键盘焦点。用快捷键切换标签、打开窗口菜单或本地缩放时，不再向 Mac 发送多余的修饰键。切换程序不再关闭唤醒确认窗口。

- The connection form groups modes and permissions. A session panel follows the active tab. Use Alt + Space to reach the toolbar from the window menu.
- Opening or paging a device list checks the visible ports once. A direct LAN connection can prefill a reliable wake address for this run and network. Broadcasting still requires confirmation.
- New profiles start with chimes off. High performance starts muted. View only turns off sharing. Grant it again after returning to control.
- Opening sharing settings preserves transfers. Enabling sharing from Transfer returns to the menu for a new selection. View tasks during a transfer.
- Improved narrow windows, both interface languages, high contrast and keyboard focus. Local tab switching, the window menu and zoom no longer forward stray modifiers to the Mac. The wake dialog stays open when switching apps.

## 0.14.0-beta.4 · 开发预览 / Development preview

- 标准模式下选择「省流量」后，上传会根据画面响应调整发送节奏，减少慢速线路和突然降速时的按键排队。上传上限约为 4 Mb/s。
- 另存到 Windows 时，可选择在操作 Mac 时停止本批接收，默认关闭。已完成项保留，未完成项需在「传输 → 查看任务」重新确认后从头接收。已排队的数据仍可能拖慢第一次操作。
- 隐藏接收确认框中空白的翻页按钮。远程窗口不在前台时，下载重试会提示先切回窗口。
- 修复反复抓取窗口画面并重绘时内存持续上涨的问题。截图后仍会正常显示待刷新的画面。

- Standard mode now adjusts Low bandwidth uploads to screen response times. It caps uploads at about 4 Mb/s and limits how much file data can queue ahead of input when a connection slows down.
- When saving to Windows, you can stop the batch on input to the Mac. This is off by default. Finished items stay saved. Confirm a retry in **Transfer → View tasks** to restart unfinished items from the beginning. Data already in transit can still delay the first action.
- Receive dialogs hide unused page buttons. Download retries now prompt you to bring the remote window to the front when needed.
- Fixed rising memory use when window captures alternate with screen redraws. Captures also leave pending frame updates available for display.

## 0.14.0-beta.3 · 开发预览 / Development preview

- 标准模式选「省流量」后，发往 Mac 的文件按约 4 Mb/s 分批发送，给键鼠留出带宽。确认发送时可见提示。支持远端缩放时，可在 Mac 菜单中途取消限速，无需重新传文件。
- 修复高性能模式刚切换静音或声音输出失败时，连接详情可能仍显示 `+ AAC` 的问题。
- 唤醒前提示切换应用会取消广播，端口响应后提醒 Mac 可能再次睡眠。重启前提醒依赖这台 Mac 的 VPN 或中转可能需要登录才能恢复。

- In Standard mode, Low bandwidth paces file uploads to about 4 Mb/s to keep input responsive. The upload preview shows the limit. On Macs that support remote scaling, use the Mac menu to remove it without restarting the transfer.
- High Performance connection details no longer show a stale `+ AAC` indicator after you mute the session or audio output fails.
- Wake prompts explain that switching apps cancels the broadcast and that a reachable Mac can sleep again. Restart warns that a VPN or relay on the Mac may require sign-in to reconnect.

## 0.14.0-beta.2 · 开发预览 / Development preview

- 修正部分 Mac 只高亮苹果标志、没有展开菜单的问题。使用「重新启动」或通过苹果菜单打开「强制退出」时，客户端先聚焦菜单栏，稍后再发一次方向键。仍需手动选择并确认操作。
- 等待期间按 Esc、切回仅查看、切换标签或离开窗口会取消待发送的方向键。连接暂停后不会补发。

- On some Macs the Apple logo was highlighted without opening the menu. The client now gives the menu bar time to receive focus before sending Down for Restart or the Apple menu option for Force Quit. You still choose and confirm the action.
- Pressing Esc, turning on View only, switching tabs or leaving the window cancels the pending arrow. It will not be replayed after a connection pause.

## 0.14.0-beta.1 · 开发预览 / Development preview

- 更换目标或网络时重新核对地址、端口和账号。连接页提供 TCP 中转、低带宽和 VPN 提示。加密状态与设备身份分开显示。
- 控制模式可请求锁屏、先锁屏再断开，或打开苹果菜单后手动确认重启。设备中心可尝试局域网唤醒，随后检查共享端口。
- 「关于」提供离线更新记录和下载验证说明。默认手动检查，可选启动时检查、退出后安装。更新核验签名、文件和版本，保留上版备份。关闭前提醒处理待重试任务和剪贴板文件。
- 开发版已在 Windows 11 x64 进行模拟连接和更新测试。真实 Mac 锁屏、唤醒、重启和本版签名包升级待验收。

- Review the destination again when it or the network changes. New TCP, bandwidth and VPN guidance distinguishes desktop encryption from identity verification.
- Request a lock, lock before disconnecting or open the Apple menu to confirm a restart yourself. Devices can send a LAN wake request and check the sharing port.
- About includes offline release notes and verification instructions. Checks are manual by default. Opt into startup checks and installation on exit. The app verifies the signature, file and version, keeps a backup and warns before clearing pending retries or clipboard files.
- Windows 11 x64 tests used simulated peers and update scenarios. Real Mac lock, wake and restart behavior and upgrades to a signed build of this preview await testing.

## 0.13.0-beta.1 · 2026-12-18

**Windows x64 公开预览版** · [下载免安装包](https://github.com/chenhm26/CorgiDesk/releases/download/v0.13.0-beta.1/CorgiDesk-v0.13.0-beta.1-windows-x64.zip) · [下载验证](SIGNING.md)

- 在「传输 → 文件管理器」选择双向传输项目，遇到可预知的重名时选择跳过、保留两份或取消。
- 在「查看任务」按顶层项目查看结果、取消或重试。断开后先用原账号重连并重新授权。上传缺少回执时先核对访达，接收重试需重新选择相同路径。
- 在「Mac → 快捷键」统一设置 24 项键盘或鼠标快捷键。强制退出组合键无响应时，可改为展开苹果菜单，再自行选择「强制退出…」。
- 支持 Windows 拼音选词与取消。另可预览多行文字，开启共享后核对 Mac 剪贴板内容再粘贴。
- 修复上传时漏检同大小、同修改时间的内容变化。跳过重名项后释放候选名，下载重试保留清理失败的暂存路径。
- 解决访达把多个路径放在同一行时只识别一项的问题。传输提示和任务列表都将主动跳过的项目排除在剩余数量之外。
- 传输时尝试保留创建和修改时间。发送预览列出 Mac 写入子项时可能改变修改时间的非空子目录。
- 在一台 Mac 上实测时，上传中断后首项仍显示已完成。重连后只重传了第二项。Mac 保留了残件并为新目录改名，回传的 3 个文件哈希均一致。

**Windows x64 public preview** · [Portable ZIP](https://github.com/chenhm26/CorgiDesk/releases/download/v0.13.0-beta.1/CorgiDesk-v0.13.0-beta.1-windows-x64.zip) · [Verify downloads](SIGNING.md)

- File manager lets you select files and folders in both directions. Skip, keep both or cancel when a name clash is known in advance.
- View tasks, cancel or retry individual top-level items. Reconnect with the original account and enable sharing again. Check unacknowledged uploads in Finder. Reselect matching Finder paths for download retries.
- Customize keyboard and mouse bindings for 24 actions under Mac → Shortcuts. If the Force Quit chord fails, switch to the Apple menu and choose Force Quit yourself.
- Select or cancel Windows Pinyin candidates. Separately, preview multiline text and paste after verifying the Mac clipboard with sharing enabled.
- Uploads detect changed content even when size and modification time match. Skipping a duplicate leaves its proposed name available. Download retries retain staging paths where cleanup failed.
- Fixed a case where multiple Finder paths on one line appeared as a single item. Both the completion message and the task list now exclude skipped items from the remaining count.
- Transfers try to preserve creation and modification times. The preview lists nonempty subfolders whose modification times may change when the Mac writes their contents.
- In a test on one Mac, the first item stayed complete after a TCP disconnect. We reconnected and retried only the second item. The Mac kept the partial copy and renamed the new folder. All three files matched their original hashes on return.

## 0.12.0-beta.4 · 2026-12-17

**公开预览版** · Windows x64。[下载免安装包](https://github.com/chenhm26/CorgiDesk/releases/download/v0.12.0-beta.4/CorgiDesk-v0.12.0-beta.4-windows-x64.zip) · [下载验证](SIGNING.md)

- 在设备中心收藏、分组和搜索 Mac。设备偏好与最近连接分别保存。取消记住后，其他已打开的窗口不会自动写回已删除的历史。
- 按 F12 新建标签。再次连接同一台 Mac 时，可核对账号、端口和权限。切换菜单会区分同地址的不同账号。
- 在一台 Mac 上验证了标准模式加密连接、仅查看、20 次标签切换和权限差异提示。多台 Mac 并发、局域网发现、VPN 变化及多路音频尚待真机验证。
- Windows 输入法仍可在标准模式下使用。插入表情请用远端应用的「编辑 → 表情与符号」。

**Public preview** · Windows x64. [Download the portable ZIP](https://github.com/chenhm26/CorgiDesk/releases/download/v0.12.0-beta.4/CorgiDesk-v0.12.0-beta.4-windows-x64.zip) · [Verify the download](SIGNING.md)

- Star, group and search Macs in Devices. Device settings and recent history are stored separately. Other open windows respect your choice to forget an address or username.
- Press F12 for a new tab. Check the account, port and permissions before reusing a session. The tab menu distinguishes accounts at the same address.
- Live testing on one Mac covered encrypted Standard mode, view-only access, 20 tab switches and permission differences. Multiple Macs, LAN discovery, VPN changes and concurrent audio still need live testing.
- Windows IME remains available in Standard mode. Use Edit → Emoji & Symbols in the remote app to insert emoji.

## 0.12.0-beta.3 · 2026-12-17

**本地开发预览** · Windows x64，未签名，未上传。

- 收藏已保存的设备只更新星标，保留其他窗口刚修改的别名、用户名和仅查看偏好。
- 取消记住地址或用户名后，其他标签和窗口登录时不会自动写回。选择未保存用户名的设备登录，也会保留最近连接中单独保存的账号。
- 同一地址和端口有多个会话时，标签菜单和悬停提示显示账号。账号也相同时，补充画面模式和共享状态。
- 精简 Mac 菜单，移除 Windows 输入法的试用标记和重复的表情入口。

**Local development preview** · Windows x64, unsigned and unpublished.

- Starring a saved device preserves changes made in other windows to its name, username and view-only preference.
- Signing in from another tab or window no longer restores a forgotten address or username. Signing in with a device that has no saved username preserves the separate account in Recent.
- The tab menu and tooltips show accounts when sessions share a host and port. Sessions using the same account also show the display mode and sharing status.
- Removed the preview label from Windows IME and the duplicate emoji shortcut from the Mac menu.

## 0.12.0-beta.2 · 2026-12-17

**本地开发预览** · Windows x64，未签名，未上传。

- 标签内的关闭键只关闭当前标签，窗口按钮移到最上方。分开展示设备名、地址和权限，窄窗口自动换行，悬停可核对完整目标。
- 连接页简化教程、设备和历史入口。填写有效地址后显示「核对目标」。保留只读、共享和加密提示。
- 设备中心用下划线标出当前分类。突出每行的连接按钮，只有多页时才显示页码。

**Local development preview** · Windows x64, unsigned and unpublished.

- Close one tab from its own button. Window controls sit at the top right. The device name, address and permissions have separate space, with a second line on narrow tabs and details on hover.
- The login form gives priority to connecting. Check target appears once the address is valid. View-only, sharing and encryption notices remain visible.
- The device list underlines the current filter, highlights Connect on each row and shows page numbers only when needed.

## 0.12.0-beta.1 · 2026-12-17

**本地开发预览** · Windows x64，未签名，未上传。

- 新增设备中心。按别名、分组或地址搜索，收藏常用 Mac，单独保存每台设备的连接偏好。设备与最近连接分开加密，清空历史时保留收藏。
- 可主动查找局域网屏幕共享服务，或检查本页设备端口。发现结果仅供本次核对，离开列表即清除。
- 按 F12 新建标签，Ctrl+Tab 切换，Ctrl+F4 关闭。支持拆出与合并窗口。连接同一主机前核对账号、端口、画面模式、实际权限和网络状态。
- 切换桌面时释放按键，取消待粘贴内容，暂停后台声音。已确认且无需再访问剪贴板的文件传输可以继续。关闭窗口前列出受影响的多个标签和传输。
- 使用本机加密回环和独立 Windows 测试桌面验证。真实 Mac、局域网发现、VPN 切换和多路音频仍待实测。

**Local development preview** · Windows x64, unsigned and unpublished.

- Search by name, group or address, star Macs and save connection preferences per device. Clearing recent history preserves separately encrypted profiles and favorites.
- Look for nearby Screen Sharing services on demand or check the listed ports. Leaving the discovery page discards its results.
- Open tabs with F12, switch with Ctrl+Tab, close with Ctrl+F4 or detach and merge windows. Reconnecting to a host checks accounts, ports, display modes, live permissions and network status.
- Switching desktops releases keys, cancels pending pastes and mutes background audio. Confirmed file transfers independent of the clipboard continue. Review affected tabs and transfers before closing a window.
- Tested with encrypted loopback peers on isolated Windows desktops. Real Macs, LAN discovery, VPN changes and concurrent audio still need live testing.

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
