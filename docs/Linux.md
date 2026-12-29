# CorgiDesk Linux 桌面预览版

在 Linux x86_64 桌面上操作开启了「屏幕共享」的 Mac。首版面向 Debian 12 和 Ubuntu 24.04，支持 X11 和 Wayland。仅支持 Apple RFB 3.889 和 Mac 账号登录。

![中文连接界面](linux-connect.png)

## 安装

在 [GitHub 预发布页](https://github.com/chenhm26/CorgiDesk/releases/tag/v0.14.0-beta.32) 选择 [DEB](https://github.com/chenhm26/CorgiDesk/releases/download/v0.14.0-beta.32/CorgiDesk-v0.14.0-beta.32-linux-x86_64.deb) 或 [AppImage](https://github.com/chenhm26/CorgiDesk/releases/download/v0.14.0-beta.32/CorgiDesk-v0.14.0-beta.32-linux-x86_64.AppImage)。也可以[从源码构建](#从源码构建)。

安装前按[验签说明](https://github.com/chenhm26/CorgiDesk/blob/v0.14.0-beta.32/SIGNING.md#验证-linux-下载)核对所选文件。项目用 GPG 签署独立的 `SHA256SUMS-linux.txt` 清单。更新时下载新版本，重新验签并安装 DEB 或替换 AppImage。

- 推荐使用 DEB。在软件包所在目录运行 `sudo apt install ./CorgiDesk-v0.14.0-beta.32-linux-x86_64.deb`。从应用菜单打开 CorgiDesk，或执行 `CorgiDesk`。卸载前可在最近连接中清空记录，再执行 `sudo apt remove corgidesk`。
- AppImage 已包含 Qt。先执行 `chmod +x CorgiDesk-v0.14.0-beta.32-linux-x86_64.AppImage`，再运行 `./CorgiDesk-v0.14.0-beta.32-linux-x86_64.AppImage`。没有 FUSE 时在末尾加 `--appimage-extract-and-run`。卸载时删除文件即可。

需要图形桌面和中文字体。可用 `QT_QPA_PLATFORM=xcb CorgiDesk` 或 `QT_QPA_PLATFORM=wayland CorgiDesk` 选择对应的已运行桌面。系统密钥环不可用时，仍可正常连接。

## 连接和操作

1. 在 Mac 的「系统设置 → 通用 → 共享」开启「屏幕共享」，允许登录账号访问。客户端无法验证 Mac 身份，先登录后协商加密。仅使用可信网络或 VPN。协商失败时不会进入桌面。
2. 输入主机名、IP 或 `[IPv6]:端口`，默认端口 5900。填 Mac 短用户名和登录密码。各最多 63 个 UTF-8 字节。如需共享剪贴板，每次连接前单独开启。
3. 日常办公选均衡，跨网或 TCP 中转选省流量，高速局域网可选无损。省流量会按情况请求 Mac 调低传输分辨率。Mac 菜单可调整画质，切换远端支持的显示器和分辨率。
4. F8 自适应，F9 原始像素，Ctrl 加滚轮缩放，中键拖动超出窗口的画面。F10 只读，F11 全屏，Esc 退出全屏或取消正在建立的连接。左 Ctrl 默认对应 Command，右 Ctrl 保留 Control，Alt 对应 Option。中文输入推荐使用 Mac 输入法。系统保留快捷键由桌面环境处理。

## 剪贴板和历史

- 开启共享后，F6 取回 Mac 文字，F7 发送本机文字。启用左 Ctrl 映射时，左 Ctrl+C 在远程复制后取回文字，左 Ctrl+V 发送文字、回读核对成功后粘贴。Mac 应用复制较慢时可等完成后按 F6。只读模式暂停共享。
- 文字最多 64 KiB。图片通过剪贴板菜单手动收发，发送 PNG，读取 PNG、JPEG 和 TIFF，单张最多 12 MiB、1600 万像素。图片仅复制到目标剪贴板，需在目标应用里粘贴。收到结果前保持窗口焦点，避免更换剪贴板内容。Linux 端复制后建议先粘贴，再退出。
- 不保存登录密码。勾选记住选项后，收到首帧才将地址和可选用户名写入系统 Secret Service 密钥环。最多 10 条，下次读取或更新时清理 90 天未使用的记录。取消勾选只影响本次保存，删除已有记录请在「最近连接」中清空。语言和主题通过系统用户配置保存。
- 本版只提供标准桌面模式。文件和文件夹传输、高性能虚拟屏及远程音频尚未提供。模拟连接测试无法确认真实 Mac 的兼容性。

[查看英文深色界面](linux-dark.png)

## 从源码构建

在 Debian 12 或 Ubuntu 24.04 上进入项目根目录，确认其中包含 CMakeLists.txt。构建依赖使用发行版软件源。

```sh
sudo apt install build-essential cmake ninja-build pkg-config libglib2.0-dev libsecret-1-dev \
  qt6-base-dev qt6-svg-dev qt6-wayland qt6-image-formats-plugins libxkbcommon-dev \
  zlib1g-dev nettle-dev libgmp-dev python3-cryptography xvfb xauth
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DPython3_EXECUTABLE=/usr/bin/python3
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
QT_QPA_PLATFORM=xcb xvfb-run -a /usr/bin/python3 tests/linux_ui.py build/linux_ui_test
./build/CorgiDesk
```

打包使用 Debian 12 amd64，另装 `dpkg-dev desktop-file-utils squashfs-tools librsvg2-bin`，运行 `python3 tools/package_linux.py build /path/to/runtime-x86_64`。脚本核验 [AppImage type2-runtime](https://github.com/AppImage/type2-runtime/releases) 的 SHA-256，使用 fedfad5 对应的 x86_64 运行时。若上游更新需先复核版本及许可。输出目录在 dist 下，已有版本不覆盖。

## English

Download the [DEB](https://github.com/chenhm26/CorgiDesk/releases/download/v0.14.0-beta.32/CorgiDesk-v0.14.0-beta.32-linux-x86_64.deb) or [AppImage](https://github.com/chenhm26/CorgiDesk/releases/download/v0.14.0-beta.32/CorgiDesk-v0.14.0-beta.32-linux-x86_64.AppImage) for x86_64. [Verify the signed checksums](https://github.com/chenhm26/CorgiDesk/blob/v0.14.0-beta.32/SIGNING.md#verify-a-linux-download) before installing. For the DEB on Debian 12 or Ubuntu 24.04, run `sudo apt install ./CorgiDesk-v0.14.0-beta.32-linux-x86_64.deb`. For the AppImage, run `chmod +x CorgiDesk-v0.14.0-beta.32-linux-x86_64.AppImage`, then `./CorgiDesk-v0.14.0-beta.32-linux-x86_64.AppImage`. Append `--appimage-extract-and-run` if FUSE is unavailable. To update, download and verify the new package and repeat the installation or replace the AppImage.

Choose **EN** in the header. Use a trusted network and an authorized Mac with Screen Sharing enabled. Check the address before signing in. The session is encrypted but the Mac’s identity is unverified. This preview supports the standard desktop, keyboard, mouse, text and images. File transfer, virtual displays and remote audio are unavailable. Passwords are never saved. Saving an address and username requires your consent and Secret Service. Sharing starts off for each session. Check that the Mac is locked before leaving it unattended.
