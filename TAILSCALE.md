# 在外面用 Tailscale 连回家里的 Mac

[首页](README.zh-CN.md) · [Mac 图文设置](MAC_SETUP.md) · [无人值守状态表](AWAY.md) · [English](TAILSCALE.en.md)

这是 CorgiDesk 的可选异地连接教程。Tailscale 负责让两台电脑通过私有网络互通，CorgiDesk 仍然连接 Mac 自带的屏幕共享。同一可信局域网或已有可达的 VPN 可以直接连接，无需安装 Tailscale。**不要把 5900 端口直接映射到公网。**

## 第一次设置

1. **先在家里连一次。** 在 Mac 的「系统设置 → 通用 → 共享」开启「屏幕共享」，只允许需要访问的账号。用 Windows 在同一局域网登录，核对桌面并断开。如果这一步失败，先查[账号和权限](MAC_SETUP.md)。
2. **让两台电脑加入同一个 Tailscale 网络。** 从官网安装 [Windows 版](https://tailscale.com/download/windows)和 [Mac 版](https://tailscale.com/download/mac)，按提示完成登录和系统授权。个人使用可在两端登录同一账号。组织设备要先确认允许安装、设备已批准，访问规则允许这台 Windows 访问目标 Mac 的屏幕共享。
3. **复制 Mac 的地址。** 在 Tailscale 设备列表核对 Mac，复制它的 Tailscale IPv4 地址，通常以 `100.` 开头。也可用已启用的 [MagicDNS 名称](https://tailscale.com/docs/how-to/connect-to-devices)。别填 Windows 自己的地址、家里路由器的公网地址或局域网的 `.local` 名称。
4. **用外部网络验证。** Mac 保持已登录、清醒和联网。把 Windows 切到手机热点，确认两端 Tailscale 在线。打开 CorgiDesk，手填上一步的地址，默认端口为 TCP 5900。点「测试连接」，跨网无需等待「查找附近的 Mac」。
5. **核对设备再登录。** 公开版 beta.9 选「标准」，开发预览 beta.31 选「共享原屏」。输入 Mac 短用户名和 Mac 登录密码。先只查看，确认看到了自己的 Mac 再开启控制。测试连接只检查服务响应，无法核实设备身份或登录权限。

## 连不上时，先看是哪一步

在 Windows PowerShell 运行以下命令。第一行的示例地址要换成自己 Mac 的 Tailscale 地址。最后一行只[检查指定端口](https://learn.microsoft.com/zh-cn/powershell/module/nettcpip/test-netconnection)。

```powershell
$macAddress = '100.101.102.103'
tailscale ping $macAddress
tailscale status
Test-NetConnection -ComputerName $macAddress -Port 5900 -InformationLevel Quiet
```

| 看到的结果 | 下一步 |
| --- | --- |
| `tailscale ping` 没有回应 | 先核对地址、两端登录状态和网络、设备批准及访问规则。再看 Mac 是否睡眠、已注销或刚重启。 |
| `tailscale status` 中目标 Mac 显示 `direct`、`peer-relay` 或 `relay` | 分别表示直连、经对等中继或经 DERP 中继。刚开始 `ping` 可能先显示 `DERP`，稍后再转成直连。中继也可继续测试，卡顿时先选「省流量」。 |
| 最后一行是 `False` | TCP 5900 未接通。查屏幕共享是否开启、防火墙及网络访问规则。若使用自定义端口，两处都要改。 |
| 最后一行是 `True`，却无法登录 | 端口可达。再点「测试连接」，核对目标和共享权限。登录用 Mac 账号，在 Mac 终端输入 `whoami` 可查短用户名。被拒绝后先核实，避免反复尝试。 |
| 高性能模式出现 `MEDIA_NO_UDP` | 已登录，但没收到高性能音视频数据。按下表切换连接方式。 |

## UDP 不通时怎样继续工作

**先区分两层连接。** 外网限制直连 UDP 时，Tailscale 可能经[中继保持连接](https://tailscale.com/docs/reference/connection-types)。仅看到 `DERP` 无法判断屏幕共享的 UDP 是否可用。CorgiDesk 的高性能模式还要在这条网络内收发 UDP 媒体，TCP 测试成功也不能保证有画面。

| CorgiDesk 版本 | 没有高性能画面时 |
| --- | --- |
| 公开下载 beta.9 | 点「切换为标准模式」，或回连接页选「标准」。需要时选「省流量」。 |
| 开发预览 beta.31 | 要保留虚拟屏，点「改用兼容 TCP」。要看现有桌面，点「切换为共享原屏」。若虚拟屏未获确认，改用共享原屏。 |

**切换后请重新核对目标、输入密码并连接。** 客户端不会自动重试登录。上述替代方式没有 Mac 声音。虚拟屏可能使实体屏暂时黑屏，先确认 Mac 前无人使用。

离开前试一次锁屏重连，再到 Mac 前检查断开后是否仍需认证。[Mac 上的 Tailscale 随用户会话运行](https://tailscale.com/docs/how-to/run-unattended)，注销和重启可能中断这条路。没有备用入口时避免远程试重启。

**验证范围**　菜单和错误处理依据两个版本的客户端。其他跨网线路上已有 [UDP 无画面和切回 TCP 的记录](COMPATIBILITY.md)。本教程尚未完成 Tailscale 双端实测。求助时只贴错误码、版本和路径类型，隐去地址、设备名和账号。
