# 更新记录 / Changelog

## 0.14.0-beta.34 · Linux 启动与副屏传输 / Linux startup and file transfers

- Ubuntu 22.04 可以用 AppImage 打开连接页。Ubuntu 24.04 也请使用 AppImage，Debian 12 可选 AppImage 或 DEB。
- 修复 Linux 在 150% 缩放的副屏上读取访达选区时文件管理器可能卡住的问题。没有新选区时，本机先前复制的内容会保留。
- Windows 和 Linux 的兼容 TCP 与高性能 UDP 虚拟屏在连接时按本机显示器的刷新率申请，最低申请 60 Hz。实际帧率取决于 Mac、网络和解码能力。共享原屏沿用 Mac 的显示设置。
- Windows 发送文件时会区分已传完数据和已收到 Mac 的确认。

- The AppImage opens on Ubuntu 22.04. Use it on Ubuntu 24.04 too. Debian 12 supports both the AppImage and the DEB.
- On Linux, the file manager could get stuck reading a Finder selection on a second display at 150% scale. It now closes when the selection is unchanged and preserves the local clipboard.
- On Windows and Linux, Compatible TCP and High Performance UDP virtual displays request the local monitor’s refresh rate at connection time, with a minimum request of 60 Hz. Actual frame rates depend on the Mac, network and decoder. Screen sharing keeps the Mac’s display settings.
- Windows distinguishes uploading the last byte from receiving confirmation from the Mac.

## 0.14.0-beta.33 · 切屏、复制与 Linux 文件传输 / Display switching, clipboard and Linux file transfers

- Linux 可以收发文件和文件夹、查看各批传输、按项取消或重试。切换标签或把标签移到另一窗口时，原连接和授权会保留。
- Linux 增加虚拟屏、可选远端声音和系统密钥环密码保存。AppImage 可在退出后更新，并保留原文件备份。公开 DEB 适用于 Debian 12，Ubuntu 24.04 请使用 AppImage。

- 首屏按块检查画面是否收齐，减少高分辨率画面的重复复制。切换同分辨率显示器时，松开原屏按键并清除旧画面。
- 输入积压时保留「仅查看」和暂停设置。连续取回剪贴板内容时，忽略上一次的结果。
- Windows 多个标签可同时取件到同一目录。遇到同名文件仍会保留原件。修复接收分段压缩文件时可能中途停止的问题。
- 使用原始或无损压缩画面时，按需分配图块缓存。跳过没有像素变化的细化更新，减少整幅无损画面的解码开销。
- 修复连续输入长段中文时，输入队列积压可能丢失开头文字的问题。
- 切换显示器时，等窗口画出新屏幕后才恢复按键、点击、滚动和拖放。展开苹果菜单的延迟按键也会取消。若 Mac 在 4 秒内没有确认切换，客户端会请求刷新。
- 连续复制或关闭共享时，及时释放尚未发送的旧截图、文字和文件请求，减少内存占用，避免旧请求挤掉排队的按键。
- 当屏幕多处同时有小范围变化时，优先按位置合并更新，减少大面积复制。
- 修复切屏时按住鼠标，移动或滚轮操作可能在新屏误触拖动的问题。要在新屏拖动，请松开鼠标后重新按下。
- 发送文字或截图后，如果在自动粘贴前切换了显示器，客户端会保留 Mac 剪贴板中的内容，并跳过自动粘贴。
- 发送大截图时减少内存占用，用完后释放大块缓存。回读时如果发现多个项目、文件或互相冲突的内容，会暂停自动粘贴。
- 切换显示器时，停止取回旧屏幕的内容。新画面显示前，暂不发送文字和截图。连接中断后，丢弃尚未处理的剪贴板结果，保留已确认的文件传输。
- 修复反复关闭共享时可能丢失排队按键的问题。Linux 上取消复制或粘贴时，也会撤回尚未发出的剪贴板请求。

- Linux can send and receive files and folders, track batches, and cancel or retry individual items. Moving a tab to another window keeps the connection and its permissions.
- Linux adds virtual displays, optional remote audio and password storage in the system keyring. AppImage updates can run on exit and keep a backup. The DEB is for Debian 12. Use the AppImage on Ubuntu 24.04.
- Reduced copying and first-frame checks on high-resolution screens. Switching between displays of the same size releases held keys and clears the previous image.
- View only and pause settings survive input backlogs. New clipboard requests discard results from earlier requests.
- Windows tabs can save files to the same folder concurrently. Existing files are preserved. Fixed interrupted downloads when a new compressed stream starts mid-transfer.
- Raw and lossless sessions allocate adaptive tile records only when needed. The decoder skips empty refinements and processes full-width lossless updates in one pass.
- Fixed missing text at the start of long IME commits when input backs up.
- After switching displays, typing, clicking, scrolling and file drops resume once the window draws the new picture. Switching also cancels the delayed key that expands the Apple menu. If the Mac does not confirm the selection within four seconds, the viewer requests a refresh.
- Replacing a pending clipboard request or turning off sharing now releases queued images, text and file requests earlier, keeping room for keyboard input.
- Switching displays before an automatic paste leaves the sent text or screenshot on the Mac clipboard and skips the paste.
- Large screenshots use less memory during transfer. The viewer releases large temporary buffers and skips automatic paste if the Mac returns multiple items, files or conflicting content.
- Small changes in distant parts of the screen are grouped by location to reduce copying.
- Moving the pointer or scrolling with a button held during a display switch no longer starts a drag on the new display. Release the button and press again to drag.
- Switching displays stops clipboard retrieval from the previous screen. Text and screenshot transfers wait for a new request on the visible display. A connection interruption discards pending clipboard results and preserves confirmed file transfers.
- Repeatedly turning off sharing no longer displaces queued keystrokes. On Linux, canceling a copy or paste also removes its unsent clipboard request.

## 0.14.0-beta.32 · Windows 和 Linux 预发布版 / Windows and Linux prerelease

- Windows 登录页把已保存的设备和连接设置放在左右两栏。可选择将设备密码存入当前用户的 Windows 凭据管理器。默认不保存，移除设备时会一并移除凭据。
- 连接后可单独开启文字互传。图片和文件需额外授权。更新了访达取件提示、传输期间的键鼠响应和重连处理。虚拟屏可选择兼容 TCP，部分 Mac 和分辨率仍需验证。
- Linux x86_64 首次提供 DEB 和 AppImage。支持共享原屏、键鼠、文字和图片。暂不支持文件传输、虚拟屏、远程声音和保存密码。
- Windows 构建更新至 Nettle 4.0。两个平台分别提供 GPG 签名的校验清单。Windows EXE 暂无 Authenticode 签名。

- Windows shows saved devices next to connection settings. You can opt in to storing a device password in Windows Credential Manager for the current user. Saving is off by default.
- Start with text sharing and grant access to images and files separately. This release updates Finder copy instructions, input handling during transfers and reconnection. Compatible TCP is available for virtual displays. Some Macs and resolutions still need testing.
- The first Linux x86_64 DEB and AppImage support the shared desktop, keyboard, mouse, text and images. File transfer, virtual displays, remote audio and password storage remain unavailable on Linux.
- Windows now uses Nettle 4.0. Each platform has a GPG-signed checksum manifest. The Windows executable has no Authenticode signature.

## 0.14.0-beta.31 · 本地预览 / Local preview

- 只开启文字互传时，复制图片或文件的提示会指向「传输 → 共享设置」。重复复制同一批访达项目或未取得文件路径时，提示会给出实际的取件菜单。仍需手动授权和确认。
- When only text sharing is on, copying an image or file points to Transfer → Sharing settings. If the Finder selection is unchanged or its path is missing, the hint now shows the full menu path for copying it. File sharing and confirmation remain explicit.

## 0.14.0-beta.30 · 本地预览 / Local preview

- 清理访达复制缓存时核对文件身份。取消复制或剪贴板内容改变后，保留其他程序放入的同名文件。
- 多个标签都符合本次连接设置时，可取消后自行选择标签，或按本次设置新建连接。
- 修复部分 Windows 环境中反复连接后系统句柄持续增加的问题。新手教程说明如何填写 Mac 短用户名，以及何时取消「仅查看屏幕」。
- Finder copy cleanup checks file identity. Cancelling a copy or replacing the clipboard now preserves same-name files put there by another app.
- When several tabs match, cancel to choose a tab yourself or explicitly start a new connection.
- Fixed handle growth on repeated connections on some Windows systems. The setup guide now explains the Mac short name and View only options.

## 0.14.0-beta.29 · 本地预览 / Local preview

- 开启本次互传后，跨设备复制会核对 Mac 剪贴板的变化。没选中文字、应用复制较慢或重复选中同一批访达文件时，减少误把旧内容带回 Windows 的情况。没有检测到变化时，按 F6 可主动取回文字，文件可从「传输」取回。
- 顶栏和共享设置说明了何时读取剪贴板。只打开文字互传不会立即传输内容。仅开启手动传输时，复制粘贴键仍在 Mac 内使用。
- Windows 无法播放已收到的 Mac 声音时，会话设置会提示检查本机输出设备。选择可用的扬声器或耳机后，有新声音时会自动重试。
- Cross-device copy checks for changes on the Mac clipboard. If nothing is selected, an app is slow to copy, or the same Finder items are selected again, Windows can keep its clipboard. Press F6 to fetch the same text or use Transfer to retrieve the files.
- The toolbar and sharing settings explain when CorgiDesk reads the clipboard. Turning on text sharing alone sends nothing. In manual mode, copy and paste shortcuts stay on the Mac.
- If Windows cannot play incoming Mac audio, a message in Session settings suggests checking your speaker or headphones. Playback retries as more audio arrives.

## 0.14.0-beta.28 · 本地预览 / Local preview

- 均衡画质下，Mac 把一张大图分成多段传回时，客户端也能结合整张图的传输速度判断线路是否恢复。可以在原连接内恢复连续推送。
- 高性能模式下，减少电脑繁忙时后台调度导致的声音中断。遇到损坏的音频包时，可在原页面中重新启动音频解码器。
- 修复高性能模式下硬解回退或切换画面尺寸时可能发生的崩溃。Windows 软解启动时，减少收到 H.264 关键帧后仍要等下一帧才显示的情况。
- 修改或清除快捷键时，只刷新对应的那一行，减少设置窗口的停顿。
- At balanced quality, the viewer can now measure a large update across multiple records. Repeated fast transfers can restore continuous updates on the same connection.
- In High Performance mode, active audio processing is less likely to stall under heavy CPU load. After a damaged packet, the audio decoder can restart without reloading its page.
- Fixed a crash during hardware decoder fallback or resizing in High Performance mode. The Windows H.264 software decoder can now display a delayed first picture without waiting for another frame.
- Changing or clearing a shortcut refreshes only its own row, reducing pauses in the settings window.

## 0.14.0-beta.27 · 本地预览 / Local preview

- 共享原屏自动连接后，刚开始打字或连续操作时，快速返回的小块画面不再让启动限速一直持续。线路再次变慢时，客户端会根据回图速度和数据量放慢更新，恢复后逐步提速。全程保留省流量设置，无需重连。
- After connecting to a shared Mac screen in Auto, you can start typing right away. Small, fast updates no longer keep the startup limit in place as you type. If the link slows down again, the viewer can pace updates and gradually speed up as delivery improves. Your Low bandwidth setting and connection stay in place.

## 0.14.0-beta.26 · 本地预览 / Local preview

- 共享原屏自动连接时，如果首张画面较慢，启动时的限速可能让后续打字、点按钮也等得久。桌面安静后有键鼠操作，客户端会临时请求尽快推送。停手 1.5 秒或画面重新繁忙时恢复原来的节奏。无需手动关开省流量，也不用重连。
- On a shared screen, a slow first picture can leave typing and clicks waiting for the next scheduled update. Once the desktop is quiet, the viewer can briefly request immediate updates during input. The previous interval returns after 1.5 seconds without input or when the picture gets busy. Your data saver setting and connection stay in place.

## 0.14.0-beta.25 · 本地预览 / Local preview

- 共享原屏或使用兼容 TCP 虚拟屏时，如果 Mac 连续传来大块 Apple DCT 画面，客户端会在操作期间缩短按需取图的等待时间。停止操作后恢复原来的节奏。画面仍在排队时会保留等待。
- 均衡画质下，网络好转后可以根据多次大图的实际传输速度恢复推送。连续快速更新后突然降速时，客户端可以更早暂停后续推送。无需重新连接，保留省流量设置和 Mac 窗口布局。
- When you interact with a shared screen or a Compatible TCP virtual display, the viewer can request the next Apple DCT update sooner after a series of separate replies. It keeps a delay while earlier updates are still arriving and returns to normal pacing after input stops.
- At balanced quality, repeated fast transfers of large updates can help the viewer resume push delivery when the link recovers. It can pause pushes sooner if a fast stream slows down again. The connection stays open and keeps your data saver setting and Mac window layout.

## 0.14.0-beta.24 · 本地预览 / Local preview

- 首次连接有三步指引，之后可从「我的 Mac」继续。左 Ctrl+C / V 默认在 Mac 内复制粘贴，点一次「开启文字互传」才可跨设备传文字。图片和文件单独授权。记住已保存账号的普通输入法选择，在当前会话按屏恢复缩放。大文件上传遇到拥堵时优先响应键鼠，下载完成后可打开所在文件夹。
- Follow three steps to connect for the first time, then reconnect from My Macs. Left Ctrl+C / V work inside the Mac by default. Click Share text to copy text between devices for this session. Images and files need separate permission. Saved accounts remember the regular input method. Each display keeps its zoom during the session. Large uploads give input priority on busy links, and completed downloads offer a shortcut to the destination folder.

## 0.14.0-beta.23 · 本地预览 / Local preview

- 共享原屏和兼容 TCP 虚拟屏使用 Apple DCT 时，客户端会结合连续小块画面的实测速度，在下一大块传输缓慢时更早改为按需取图，减少旧画面排队。自动调节在同一连接内完成，保留手动省流量设置和 Mac 窗口布局。
- When a Mac sends Apple DCT updates, the viewer can use the speed of recent small transfers to request changes on demand sooner during a large, slow update. This helps prevent older frames from queuing on both shared screens and Compatible TCP virtual displays. The session stays connected and keeps your data saver setting and Mac window layout.

## 0.14.0-beta.22 · 本地预览 / Local preview

- 共享 Mac 原屏时，如果连续收到大块原始像素且线路突然变慢，客户端可以在当前大块传完前暂时调慢后续推送。自动模式还会在初次连接响应慢、随后大块画面也传得慢时提前减少排队。短暂限速本身不会更改传输分辨率。
- When sharing a Mac's physical screen, the viewer can briefly slow down pushes before a large raw update finishes on a congested link. Automatic mode also checks for a slow initial handshake followed by a slow transfer. This temporary limit leaves the image size unchanged.

## 0.14.0-beta.21 · 本地预览 / Local preview

- 通过带宽有限的中继连接 Mac 时，如果共享原屏或兼容 TCP 虚拟屏仍在接收过快的 Apple DCT 画面，客户端会自动改为按需获取变化区域。画面平静或带宽持续充足后恢复推送。无需重连或切换省流量，也不会重排 Mac 上的窗口。
- 共享原屏恢复推送后，可更早识别突然增多的画面变化。兼容 TCP 虚拟屏上多个区域轮流更新太慢时也会自动调速。两种屏幕都会优先响应点击和按键，并改进慢速线路上多个小块合并到达时的拥堵判断。
- 高性能 UDP 使用更精确的时钟等待乱序视频分包，避免在约定时间前误判丢包。保留原有的自适应等待上限。
- When a Mac keeps pushing Apple DCT updates too quickly over a limited link, Share Mac screen and Compatible TCP can switch to requesting changes on demand. Push resumes when the screen settles or the link has sustained spare capacity. The session stays connected, with your preset and Mac window layout intact.
- The viewer can react sooner when a shared screen gets busy again. It also adapts when regions of a Compatible TCP virtual display take too long to update in turn. Both modes prioritize clicks and keystrokes and detect congestion when small updates arrive in batches on slow links.
- High Performance UDP now uses a precise clock for out-of-order video packets. This avoids declaring loss too early while keeping the same adaptive wait limits.

## 0.14.0-beta.20 · 本地预览 / Local preview

- 共享原屏和兼容 TCP 虚拟屏现在能识别大量小块画面造成的持续拥堵。线路恢复后，即使这些小块成批到达，也可以在当前会话内逐步提速。保留手动设置和 Mac 桌面布局。
- On a shared screen or a Compatible TCP virtual display, the viewer can now detect congestion caused by many small updates. When the link recovers, it can gradually speed up even if the updates arrive in batches. Manual settings and the Mac desktop layout stay in place.

## 0.14.0-beta.19 · 本地预览 / Local preview

- 共享 4K 原屏时，自动均衡发现一张大图传得慢、下一张分段接收时仍然慢，就可以提前请求缩图。只改变传输图像，保留 Mac 窗口布局和用户手动设置。
- On a shared 4K display, Automatic Balanced can request a smaller picture while a second slow update is still arriving. This preserves the Mac window layout and manual picture settings.
- 兼容 TCP 虚拟屏连续传图时，若带宽突然大幅下降，可以在一大块画面收完前就请求 Mac 减少推送，避免更多旧画面排在操作反馈前。短时抖动结束后会自动撤销临时限频，无需重连或切换省流量。
- On a busy Compatible TCP virtual display, a sharp drop in bandwidth can trigger fewer updates while a large block is still arriving. This helps keep old pictures from queuing ahead of input feedback. The temporary limit clears automatically after a brief stall. No reconnect or change to Low bandwidth is needed.

## 0.14.0-beta.18 · 本地预览 / Local preview

- 共享原屏自动均衡连续缩图后，可保留同一档画质的慢传记录。如果只看到小块画面变快，先尝试长边最多 1920 像素的传输图像。收到新尺寸并确认带宽足够后再恢复原图。遇到拥堵可回退，Mac 桌面布局不变。
- Automatic Balanced on shared screens retains a slow delivery baseline through consecutive reductions. When only small updates speed up, the viewer first tries an image up to 1920 pixels across. It confirms the new size and sustained throughput before returning to native detail. Congestion can undo this step without rearranging the Mac desktop.

## 0.14.0-beta.17 · 本地预览 / Local preview

- 共享原屏在高速网络恢复后可能长时间停留在 1280×720。现在自动均衡可利用分批到达的图像数据判断是否有余量恢复 4K。小块图像一直传得很快时，仍会防止把中转的短时突发误判为带宽恢复。已有的降档、回退和手动省流量上限保留。
- On fast connections, Automatic Balanced can now use the measured arrival time of split screen updates to restore a shared 4K image. Consistently fast small transfers alone may come from a relay’s burst allowance. Congestion protection, rollback and the manual Low bandwidth cap still apply.

## 0.14.0-beta.16 · 本地预览 / Local preview

- 共享原屏自动连接 1080p 及以上桌面时，首图较慢会先降低更新频率，Mac 支持时同步缩图。接收首图期间减少重复请求，避免后续操作排在大图后面。
- 自动均衡恢复原始清晰度前，会排除积攒过久的零星小更新，复核集中到达的画面是否足以判断带宽。无需重新连接。
- 共享原屏和兼容 TCP 虚拟屏会根据持续传图的耗时判断拥堵，连续的小块画面也能触发限流。恢复顺畅后逐步提速，无需手动开关省流量。
- 自动连接兼容 TCP 虚拟屏时，若创建桌面较慢，先降低推送频率。虚拟屏尺寸保持不变。
- 刚连上或静止后遇到连续两张慢图时，可更早限流。兼容 TCP 虚拟屏在画面安静时可为键鼠操作短暂解除限频，减少偶发的整秒等待。持续传图时恢复原有限制，手动省流量仍保持至少 80 毫秒的推送间隔。
- 修复共享原屏缩放切换期间鼠标和滚轮位置偏移的问题，限制右下角坐标在屏幕内。
- 手动省流量恢复顺畅后，即使更新频率已经达到该档上限，也能清除本次拥堵标记。
- On shared screens at 1080p or above, automatic sessions start with fewer updates and a smaller picture when the first image is slow and the Mac supports scaling. Fewer duplicate requests keep the initial picture from delaying input feedback.
- Automatic Balanced now checks the amount of recent traffic before restoring native detail. Sparse background changes and short bursts of buffered updates are less likely to trigger a premature increase. The session stays connected.
- Both TCP modes now detect sustained congestion even when individual updates are short. The viewer slows down and recovers without toggling Low bandwidth.
- When a Compatible TCP virtual display takes longer to start, automatic sessions initially request fewer updates and keep the chosen desktop size.
- Two slow transfers in a row can now trigger pacing sooner after login or idle time. On quiet Compatible TCP virtual displays, input can briefly lift pacing to avoid waiting a second for feedback. The previous limit returns as traffic increases. Manual Low bandwidth retains an 80 ms minimum during sustained updates.
- Pointer and wheel events use the image visible when they occurred, even if the Mac has already acknowledged a new scale. Coordinates stay within the display.
- A manual Low bandwidth session clears its congestion flag when traffic recovers, even if the push rate is already at the preset limit.

## 0.14.0-beta.15 · 本地预览 / Local preview

- 共享原屏自动连接 4K 大屏时，如果连接响应或首张画面较慢，会从较小的图像和较低的更新频率起步，减少首批画面积压。
- 共享原屏缩图后，连续的小画面更新也能帮助恢复流畅度和清晰度。升档前会估算更大画面需要的传输时间，减少窄带下反复缩放。
- 会话设置会明确显示已保存或手动选择的「均衡」等预设。选择「自动编码」会退出无损编码，保留连接预设。
- On large 4K shared screens with a slow connection response or first picture, automatic sessions start with smaller images and fewer updates to limit the initial backlog.
- Small, frequent updates can now restore the update rate and detail on a shared Mac screen. Before increasing resolution, the viewer estimates how long the larger image would take to transfer to avoid repeated resizing on narrow links.
- Session settings now identify saved and manual presets such as Balanced. Automatic encoding turns off lossless encoding while keeping the connection preset.

## 0.14.0-beta.14 · 本地预览 / Local preview

- 共享原屏从自动均衡开始时，若画面持续传得慢，可在同一连接里缩小传输图像，网络稳定后逐步恢复。无需手动关开省流量，Mac 桌面布局不变。
- Mac 支持远端缩放但首次请求未生效时，继续收到旧尺寸画面会补发一次。会话设置可区分省流量预设与已缩小的传输图像。
- Share Mac screen can reduce the transmitted image during sustained congestion even when automatic quality started at Balanced. It gradually restores detail on a stable connection without signing in again or rearranging Mac windows.
- If a Mac with scaling support keeps sending the old dimensions, the viewer retries the automatic request once. Session settings distinguish the Low bandwidth preset from confirmed image scaling.

## 0.14.0-beta.13 · 本地预览 / Local preview

- 共享原屏和兼容 TCP 虚拟屏会在连续传输吃紧时请求减少画面更新，网络稳定后分步提速。自动选到省流量的虚拟屏也能提速，手动省流量保留限速。
- 高性能 UDP 会在多次补回乱序视频包后适当延长等待，画面稳定后缩短等待。连接详情可查看当前上限。上述调整无需重连，保持 Mac 桌面尺寸和连接方式。
- Share Mac screen and Compatible TCP request fewer updates under sustained load and gradually speed up when transfers recover. A virtual display can lift an automatic Low bandwidth limit. A manual limit stays in place.
- High Performance UDP waits a little longer after repeated out-of-order video recovery and shortens the wait as the stream settles. Connection details show the current limit. These changes keep the same session, transport and desktop size.

## 0.14.0-beta.12 · 本地预览 / Local preview

- 连接页先选「共享原屏」或「虚拟屏幕」。传输方式和画质移到「自定义」，虚拟屏幕默认用兼容 TCP。
- 填入地址后可点「测试连接」提前查看画质建议。直接连接时也会根据服务响应和当前连接页上次的画面传输情况，在均衡和省流量之间选择。保留手动设置和已保存设备的预设。
- Choose **Share Mac screen** or **Virtual display** first. **Customize** shows transport and picture settings. A new virtual display uses Compatible TCP by default.
- **Test connection** previews a suggested preset. Direct connections also use the service response and recent picture transfers on the same form to select Balanced or Low bandwidth. Manual choices and saved presets take priority.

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
