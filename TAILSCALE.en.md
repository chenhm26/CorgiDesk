# Reach your Mac from another network with Tailscale

[Home](README.md) · [Mac setup](MAC_SETUP.en.md) · [Access while away](AWAY.en.md) · [简体中文](TAILSCALE.md)

If your Windows PC can already reach the Mac on a trusted LAN or VPN, enter the Mac’s private address directly. Otherwise, Tailscale can connect the computers over a private network. CorgiDesk still uses built-in Mac Screen Sharing. **Keep port 5900 off the public internet.**

**If work devices block installation**, check whether your organization permits access to personal devices. Use an approved VPN that can reach your Mac. If there’s no approved route, use a personal device and network where this is permitted.

## Set up and test

1. **Try a local session first.** On the Mac, open **System Settings → General → Sharing**, enable Screen Sharing and allow only the accounts that need access. Connect from Windows on the same LAN, check the desktop and disconnect. Resolve [account or permission problems](MAC_SETUP.en.md) here first.
2. **Join the same Tailscale network.** Install Tailscale for [Windows](https://tailscale.com/download/windows) and [Mac](https://tailscale.com/download/mac). Sign in and approve the system prompts. For personal use, you can use the same account on both. On managed devices, check installation permission, device approval and rules allowing this Windows PC to reach Screen Sharing on this Mac.
3. **Copy the Mac’s address.** Identify the Mac in the Tailscale device list. Copy its Tailscale IPv4 address, usually starting with `100.`, or use its [MagicDNS name](https://tailscale.com/docs/how-to/connect-to-devices) if enabled. Avoid the PC’s own address, the router’s public address and LAN-only `.local` names.
4. **Try another network.** Leave the Mac awake, signed in and online. Switch Windows to a phone hotspot. Check that both devices are connected to Tailscale. Type the Mac’s address into CorgiDesk and click **Test connection**. The default is TCP 5900. You can skip nearby discovery.
5. **Verify the device and sign in.** Choose **Share Mac screen**. Enter your Mac short username and Mac login password. Start in view-only mode. Check the desktop before enabling control. The test checks a service response. It cannot confirm device identity or account access.

## Hear your Mac

Disconnect and choose **Virtual display → Customize → High perf. UDP**. Reconnect and turn on sound in the session. It starts muted. Make sure no one is working at the Mac because its physical display may go dark. If you hear nothing, check mute, the Windows output device and **Connection details**. AAC indicates that the viewer recognized an audio stream.

## Find where a connection stops

Run these commands in Windows PowerShell. Replace the sample address on the first line with your Mac’s Tailscale address. The last command [checks the specified port](https://learn.microsoft.com/en-us/powershell/module/nettcpip/test-netconnection).

```powershell
$macAddress = '100.101.102.103'
tailscale ping $macAddress
tailscale status
Test-NetConnection -ComputerName $macAddress -Port 5900 -InformationLevel Quiet
```

| Result | What to do |
| --- | --- |
| No response to `tailscale ping` | Check the address, connectivity, sign-in status, device approval and access rules. Check if the Mac is asleep, signed out or restarting. |
| `tailscale status` shows `direct`, `peer-relay` or `relay` for the Mac | These indicate a direct route, a peer relay or a DERP relay. The first `ping` can show `DERP` before switching to direct. Continue testing over a relay. Try **Low bandwidth** if it feels slow. |
| Last command returns `False` | Check Screen Sharing, firewall and network access rules for TCP 5900. If you use a custom port, change it in both the command and CorgiDesk. |
| Last command returns `True` but sign-in fails | The port responded. Use **Test connection**, check the target and review sharing permissions. Run `whoami` in Mac Terminal for the Mac short name. Verify the account before another sign-in attempt. |
| High Performance reports `MEDIA_NO_UDP` | Sign-in succeeded but no UDP media arrived. Use the options below. |

## When UDP is unavailable

**Check the two connections separately.** If the outside network blocks direct UDP, Tailscale can [keep devices connected through a relay](https://tailscale.com/docs/reference/connection-types). A `DERP` route alone tells you little about Screen Sharing media. High Performance also needs two-way UDP inside that network. A working TCP test only checks the desktop service port.

| CorgiDesk build | If High Performance has no picture |
| --- | --- |
| beta.33 | Click **Use Compatible TCP** to keep a virtual display or **Share Mac screen** for the existing desktop. If the Mac does not confirm the virtual display, use **Share Mac screen**. |
| Older beta.9 | Click **Use standard mode** or choose **Standard** on the connection page. Try **Low bandwidth** if needed. |

**Recheck the target, enter the password and connect again.** The client does not retry sign-in automatically. Neither TCP option carries Mac audio. If the picture stalls after unlock, disconnect, choose **Compatible TCP** on the connection page and reconnect.

Before leaving, try reconnecting after a lock. Verify locally that authentication is still required after disconnecting. [Tailscale on macOS runs in the user session](https://tailscale.com/docs/how-to/run-unattended). Signing out or restarting can cut off access. Avoid testing a remote restart without a backup route.

## What happened in our test

We used public beta.33 on Windows 11 and macOS 27.3.1 across networks. Both direct Tailscale follow-ups completed a small animation and key test on a 1600 × 900 High Performance UDP display. With the Mac unlocked, we measured **29.0 fps** and **143.3 ms** median key feedback. Starting from the lock screen, we measured **28.9 fps** and **142.1 ms**. With the same display layout, Compatible TCP from the lock screen measured **26.7 fps** and **109.8 ms**.

Three earlier UDP sessions received H.264 video but didn't complete the test after unlock. Two checks showed a stalled picture even though the route remained `direct`. A separate Compatible TCP session reached 29.9 fps with no Mac audio. [All measurements and limits](COMPATIBILITY.md#virtual-display-measurements)

**Sound**　Enabling Mac audio in a separate direct High Performance UDP session showed AAC. Two test tones on the Mac started 1600 ms apart. The CorgiDesk audio session on Windows registered two signals starting 1594 ms apart. We didn’t check physical speaker output.

**What if the first reply shows DERP?** Check the next replies. To [keep testing after a direct connection forms](https://tailscale.com/docs/reference/tailscale-cli), run this in the same PowerShell window.

```powershell
tailscale ping --c=12 --timeout=2s --until-direct=false $macAddress
```

In one check, the first reply took 341 ms through DERP. The next took 6 ms over a direct route. After an idle period, we ran 12 probes. The first took 724 ms through DERP. The next 11 took 5–6 ms each over a direct route. These times measure network probes only. Neither run stayed on a relay long enough to test frame rate or sound.

**Connected but unreachable after a restart?** In one test, registration timed out on the Mac. Check that a user is signed in and you have local help or another way in. Quit and reopen Tailscale on the Mac, wait for both devices to appear online and test again. This restored a direct connection and desktop access in our test.

When reporting a problem, share the error code, version and route type. Omit addresses, device names and accounts.
