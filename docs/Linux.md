# CorgiDesk Linux 使用指南

适用于 x86_64 电脑上的 X11 和 Wayland。Mac 只需开启系统「屏幕共享」。请在可信内网或已验证对端的 VPN 中使用。

[beta.34](https://github.com/chenhm26/CorgiDesk/releases/tag/v0.14.0-beta.34) 修复了 AppImage 在 Ubuntu 22.04 上无法启动的问题。会话留在 150% 缩放的副屏上时，读取访达选区不再卡住文件管理器。共享和密码保存默认关闭。

![浅色连接页，可选显示方式和本次权限](linux-connect.png)

## 安装

不确定选哪一份时，请使用 AppImage。运行前按[验签说明](https://github.com/chenhm26/CorgiDesk/blob/v0.14.0-beta.34/SIGNING.md#验证-linux-下载)核对 Linux 校验清单的签名和安装包。

| 系统 | 安装或启动 |
| --- | --- |
| Debian 12、Ubuntu 22.04 或 24.04 | 运行 `chmod +x CorgiDesk-v0.14.0-beta.34-linux-x86_64.AppImage`，再运行 `./CorgiDesk-v0.14.0-beta.34-linux-x86_64.AppImage`。没有 FUSE 时加上 `--appimage-extract-and-run` |
| Debian 12 | 在 DEB 所在目录运行 `sudo apt install ./CorgiDesk-v0.14.0-beta.34-linux-x86_64.deb` |
| Ubuntu 22.04 或 24.04 | 请使用上面的 AppImage。Debian 12 的 DEB 依赖不同版本的 FFmpeg |

安装 DEB 后，从应用菜单打开 CorgiDesk，或在终端运行 `CorgiDesk`。界面缺少中文字形时请安装中文字体。

## 第一次连接

1. 在 Mac 打开「系统设置 → 通用 → 共享 → 屏幕共享」，允许自己的账号访问。可在 Linux 连接页打开「设置 → 新手教程」查看示意图。
2. 输入主机名、IP 或 `[IPv6]:端口`，默认端口为 5900。也可在「设置」中查找附近的设备，这需要 Avahi 服务和 `avahi-utils`。发现的设备默认只读。请自行核对地址。
3. 点「测试连接」。测试仅读取服务响应，不发送账号或密码。若 Mac 已休眠，可从「设置 → 局域网唤醒」发送请求。Mac 和网络需支持唤醒。
4. 输入 Mac 短用户名和登录密码，各最多 63 个 UTF-8 字节。可在 Mac 终端用 `whoami` 查看短用户名。第一次建议选择「共享原屏」和自动画质。客户端先登录再协商加密，无法验证 Mac 身份。加密失败时不会显示桌面。

## 选画面和声音

| 使用场景 | 显示方式 |
| --- | --- |
| 使用 Mac 现有桌面和显示器 | 选「共享原屏」。在 Mac 菜单中选择显示器、画质或传输分辨率 |
| 需要虚拟屏，网络只支持 TCP | 选「虚拟屏幕 · 兼容 TCP」。需 Mac 支持，不提供远端声音 |
| 需要流畅画面和远端声音 | 选「虚拟屏幕 · 高性能 UDP」。连接后在 Mac 菜单中勾选「播放 Mac 声音」。默认静音，切换到后台时暂停播放 |

beta.34 的两种虚拟屏均按连接时窗口所在显示器的刷新率向 Mac 申请，最低 60 Hz。beta.33 申请 30 Hz。Mac 支持的显示模式和实际传输帧率可能与申请值不同。

虚拟屏支持的尺寸及 Retina 选项以 Mac 返回的能力为准。高性能模式支持 H.264 和 HEVC。H.264 可优先使用 VA-API，硬解不可用时尝试软件解码。播放声音需要 ALSA 默认设备。「Mac → 连接详情」可查看当前编码、解码方式、延迟、丢包和音频状态。复制诊断摘要时会省略地址和账号。

## 操作与切换

- 左 Ctrl 默认对应 Command，右 Ctrl 对应 Control，Alt 对应 Option。可在「Mac → 键盘和鼠标」切换 Linux 输入法、调整滚动方向与速度，或在「自定义快捷键」中录入并试按键鼠组合。桌面环境可能会截获部分按键。
- 「自定义快捷键」包含 Windows 的 24 项操作，另可绑定上一个和下一个空间。选择「保存通用」可应用到各台 Mac。从「我的 Mac」带入已保存的设备后，可勾选「为此 Mac 单独保存快捷键」。取消勾选并保存即可恢复通用设置。更改绑定不会授予共享权限。以下为远程画面的默认按键。
- F8 适应窗口，F9 原始像素，Ctrl 加滚轮缩放，中键拖动画面，F11 全屏，Esc 退出全屏。F10 切到只读会停止传输并关闭共享。恢复控制后需要重新授权。
- F12 新建标签，Ctrl+Tab 和 Ctrl+Shift+Tab 切换，Ctrl+F4 关闭当前标签。切换时释放原标签的按键和鼠标。地址、账号、显示方式与权限等匹配时，留空密码可返回已有标签。
- 需要并排操作两台 Mac 时，在多标签窗口中打开「Mac → 移到新窗口」。连接页的「设置」里也有这项操作。窗口只剩一个标签时，从同一菜单选择「合并到窗口」和目标窗口。移动标签会释放按键，保留连接和本次共享权限。
- 离开前可在「Mac → 远程操作」请求锁屏，或开启「断开前询问锁屏」。Mac 没有返回锁屏结果，断开后请现场确认。即使是只读登录，也可能改变 Mac 的锁屏状态。

## 传文字、截图和文件

每次连接默认关闭共享。可在连接页点共享开关旁的「…」，或连接后打开「传输」菜单。先允许文字，图片和文件还要单独勾选「同时允许图片和文件」。只想手动传文字时，关闭「快捷键跨设备复制粘贴」，仍可使用 F6 和 F7。

- **文字**　在远程窗口按左 Ctrl+C 取回，左 Ctrl+V 发送并粘贴。F6 和 F7 仅取回或发送文字。单次最多 64 KiB。自动粘贴前会回读核对，请保持窗口焦点和剪贴板内容不变。
- **截图**　复制截图后在远程窗口按左 Ctrl+V。也可在「传输」菜单里手动收发。单张图片最多 12 MiB、1600 万像素。
- **发送到 Mac**　复制文件或文件夹后按左 Ctrl+V，或拖入远程画面。也可在「传输 → 文件管理器」中混选文件和文件夹。核对清单、隐藏项和目标目录再发送。无法取得落点时默认填入 `~/Downloads`。读取访达所选文件夹会替换 Mac 剪贴板。Mac 可能自动改名，请在访达核对。
- **取回到 Linux**　在访达选中项目后按左 Ctrl+C，看到「文件已就绪」再到本机文件管理器粘贴。也可在「文件管理器」中读取访达选区，或在「传输 → 从访达接收」另存已拷贝的项目。等待期间更换本机剪贴板会取消复制。请先粘贴再退出。
- **同名处理**　本机已有同名项目时可跳过或保留两份。Mac 可能在接收后改名，完成提示和传输任务会显示实际名称。

一次最多选择 256 项，每个文件须小于 4 GiB。目录最多 100,000 项、128 层，不支持符号链接和特殊文件。剪贴板缓存使用私有临时目录，另存时在目标目录暂存。异常退出可能留下临时文件。已有一次跨网大目录回传时 Mac 异常重启的记录，原因未明。请保留原件，在能现场恢复的环境先试小文件。

## 查看、取消或重试传输

1. 在远程桌面打开「传输 → 传输任务」，或断开后在连接页打开「设置 → 传输任务」。用顶部列表切换批次。各个窗口和标签可以看到本次运行的记录。剪贴板临时文件不计入已保存项目。
2. 按住 Ctrl 多选。选择「取消所选」后，排队中的所选项目会跳过，当前被取消的项目保留为未完成或待核对，其他项目继续。选择「停止整批」会停止这一批的传输。操作执行中的批次时请回到发起传输的标签。
3. 要重试，请用原来的地址、端口、账号和设备别名重新连接，允许控制和文件共享。选择未完成项目。状态为「请核对 Mac」时，先在访达确认文件尚未收全，再勾选确认框。如果收到完整文件，跳过该项即可。
4. 点「重试所选」。文件从头传输。上传时重新检查源文件，内容有变化时请重新添加。另存时需要先在访达重新选中相同项目，核对路径会替换 Mac 剪贴板。
5. 「清除本批记录」和退出程序会移除相应的任务清单，保留已保存的文件。如果详情中有未清理的暂存路径，请先检查这些文件。

## 设备、密码与更新

「设置 → 保存为设备」保存地址、显示方式、按键和只读偏好。可在「我的 Mac」中编辑名称、分组、收藏和唤醒地址。最近连接最多 10 条，读取或更新时清理 90 天未用的记录。主动保存的设备最多 64 台，保留至删除。

「记住密码」默认关闭。只在个人电脑上勾选并确认。收到加密画面后，密码才会存入系统 Secret Service 密钥环。复用时核对地址、端口、账号、网络接口、两端 IP 和可取得的直连网卡地址。线路变化或密钥环不可用时请核对设备后手动输入。清空最近连接会保留已保存的设备和密码。请在「我的 Mac」中选择「忘记密码」「移除」或「全部清空」。

### 更新和回退

打开「设置 → 在 GitHub 检查更新」。默认手动检查，可开启启动时检查。检查会访问 GitHub，下载后验证签名、版本和文件摘要。

- **AppImage**　可下载新文件后自行启动。在本人拥有且可写、其他用户不可写的文件夹内运行 AppImage 时，也可选「退出后更新」。核对原文件和备份路径再确认。关闭所有窗口前，可在连接页「设置」中取消。退出时会再次验签并比对文件，保留原文件备份，下次从原路径启动新版本。已存在同名备份时不会覆盖。
- **回退**　关闭程序。将新版本移到其他位置，再将原文件旁的 `.previous-v版本号.AppImage` 备份改回原文件名。回退后可能无法读取新版本保存的设置。
- **DEB**　仍由系统软件包管理器安装。内置下载使用已签名的 Debian 12 DEB 或 AppImage。Ubuntu 请使用 AppImage。没有「退出后更新」选项时也可手动下载。

卸载前按需清空设备，之后删除 AppImage 或运行 `sudo apt remove corgidesk`。本机用户配置中的外观、语言和通用快捷键会保留。单台 Mac 的快捷键随设备记录保存在系统密钥环，移除设备时一并删除。

[英文深色界面](linux-dark.png)

## 从源码构建

在 Debian 12 或 Ubuntu 24.04 上进入项目根目录，确认其中包含 CMakeLists.txt。构建依赖使用发行版软件源。

```sh
sudo apt install build-essential cmake ninja-build pkg-config libglib2.0-dev libsecret-1-dev \
  qt6-base-dev qt6-svg-dev qt6-wayland qt6-image-formats-plugins libxkbcommon-dev \
  libavcodec-dev libavutil-dev libswscale-dev libasound2-dev \
  zlib1g-dev nettle-dev libgmp-dev python3-cryptography xvfb xauth gnome-keyring dbus-x11
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DPython3_EXECUTABLE=/usr/bin/python3
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
QT_QPA_PLATFORM=xcb xvfb-run -a /usr/bin/python3 tests/linux_ui.py build/linux_ui_test
./build/CorgiDesk
```

### 制作可移植预览包

beta.33 的 AppImage 依赖 GLIBC_2.36。在 Ubuntu 22.04 上请改用 beta.34 或按以下步骤构建。需要 Linux amd64、普通用户可用的 Docker、Python 3.10+ 和已审核的完整源码。新增文件须纳入 Git 跟踪。下载 [type2-runtime](https://github.com/AppImage/type2-runtime/releases) 的 runtime-x86_64 后运行以下命令。

```sh
python3 tools/package_linux.py --portable /path/to/runtime-x86_64
```

脚本核验 fedfad5 对应的运行时 SHA-256。若上游 continuous 已更换文件，请复核来源、许可证和哈希后再更新固定值。保留宿主 glibc 和加载器。使用同一源码快照，在 Ubuntu 22.04 中编译 AppImage（GCC 12、Qt 6.2.4、FFmpeg 4.4），在 Debian 12 中单独编译 DEB。普通开发构建继续使用 Qt 6.4+。两种包都必须报告 VERSION 指定的版本，二进制内容会有差异。

AppImage 目标为 x86_64、glibc 2.35，支持范围以实测为准。先检查所有 ELF 和解包结果，再在三个无外网的容器中用 X11 启动实际 AppImage。查看 build-evidence 内的截图，核对连接页文字和控件。所有步骤通过后才将未签名的文件放入 dist 下的版本目录，不覆盖已有目录。交给签名流程前核对源码、构建日志和校验和。CI 不持有发布私钥。

首次打开时中文系统使用中文，其余语言默认使用英文。手动选择的语言优先。安装命令以 beta.34 为例。

如需为当前发行版单独制作 DEB，安装 `dpkg-dev desktop-file-utils` 后，运行 `python3 tools/package_linux.py build --native-deb`。这会按系统版本命名安装包。密钥环自动化测试只使用临时主目录和独立 D-Bus，会生成模拟账号，不读取个人密钥环。

## English

The published beta.33 AppImage cannot start with glibc 2.35. The revised packaging targets Ubuntu 22.04 x86_64 and builds the DEB separately on Debian 12. Run `python3 tools/package_linux.py --portable /path/to/runtime-x86_64` as a non-root user with Docker on Linux amd64. Inspect the offline screenshots in `build-evidence` before signing. On first use, the revised client selects Chinese for Chinese locales and English otherwise. A saved choice takes precedence.

Linux beta.34 fixes AppImage startup on Ubuntu 22.04 and a file manager dialog that could get stuck while reading the Finder selection on a second display at 150% scale. Sharing and password storage are off by default. [Verify the signed Linux manifest](https://github.com/chenhm26/CorgiDesk/blob/v0.14.0-beta.34/SIGNING.md#verify-a-linux-download) before running a download.

Use the x86_64 AppImage on Debian 12, Ubuntu 22.04 or Ubuntu 24.04. Make it executable with `chmod +x` and run it. Append `--appimage-extract-and-run` if FUSE is unavailable. The published DEB is for Debian 12 only. Install it with `sudo apt install ./CorgiDesk-v0.14.0-beta.34-linux-x86_64.deb`. The Debian package requires a different FFmpeg version from the one on Ubuntu.

1. Select **EN**. On your Mac, enable Screen Sharing and allow your account. Use a trusted LAN or VPN. Check the address and test the connection before signing in. Login precedes desktop encryption and the Mac’s identity is unverified.
2. Start with Shared screen. Use Virtual display over TCP when UDP is unavailable. Both virtual modes in beta.34 request the local monitor’s refresh rate at connection time, with a minimum of 60 Hz. Beta.33 requests 30 Hz. Actual frame rates can vary. For remote audio, use the UDP virtual display and choose **Mac → Play Mac audio**. Audio starts muted and pauses in the background. Check Connection details for codec and playback status.
3. Enable text sharing per session. Images and files require a second permission in **Transfer**. Use left Ctrl+C/V to copy and paste, or F6/F7 to get and send text. You can disable cross-device shortcuts separately. File manager lets you mix files and folders or read a Finder selection. Drag files onto the desktop or paste and review the destination. Copy in Finder and wait for the files to be ready before pasting locally. Keep the client open until you finish. You can also save copied items directly. Test small files first and retain the originals.
4. Open **Transfer → Transfer tasks** or **Settings → Transfer tasks** to switch batches. Cancel selected items while the others continue. Reconnect to the same Mac, port, account and alias with control and file sharing enabled to retry. Check Finder before resending an item without a receipt. Clearing records keeps saved files.
5. Use F8 to fit, F9 for actual pixels, F10 for view only and F11 for full screen. View only revokes sharing. F12 opens a tab, Ctrl+Tab switches and Ctrl+F4 closes it. In a window with several tabs, choose **Mac → Move to new window** or use **Settings** on the login page. In a single-tab window, choose **Merge into window** and the destination. Verify the lock on the Mac before leaving.
6. Remember password is off by default. Confirmation, an encrypted first frame and an available system keyring are required. A network or account change can require manual login. Clear recent keeps saved devices and passwords. Choose **My Macs → Forget password** to remove a password or **Clear all** to remove all records.
7. Update checks contact GitHub and are off by default. If your AppImage and its folder are writable only by you, choose **Update on exit** to install after the last window closes. You can cancel from Settings. To roll back, quit and restore the previous AppImage from the backup shown during confirmation. For a DEB, install the verified download through the system package manager.
