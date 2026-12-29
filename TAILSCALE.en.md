# Reach your Mac from another network with Tailscale

[Home](README.md) · [Mac setup](MAC_SETUP.en.md) · [Access while away](AWAY.en.md) · [简体中文](TAILSCALE.md)

This optional CorgiDesk guide uses Tailscale to connect two computers over a private network. CorgiDesk still uses built-in Mac Screen Sharing. A trusted LAN or an existing VPN with a route to your Mac works without Tailscale. **Keep port 5900 off the public internet.**

## Set up and test

1. **Try a local session first.** On the Mac, open **System Settings → General → Sharing**, enable Screen Sharing and allow only the accounts that need access. Connect from Windows on the same LAN, check the desktop and disconnect. Resolve [account or permission problems](MAC_SETUP.en.md) here first.
2. **Join the same Tailscale network.** Install Tailscale for [Windows](https://tailscale.com/download/windows) and [Mac](https://tailscale.com/download/mac). Sign in and approve the system prompts. For personal use, you can use the same account on both. On managed devices, check installation permission, device approval and rules allowing this Windows PC to reach Screen Sharing on this Mac.
3. **Copy the Mac’s address.** Identify the Mac in the Tailscale device list. Copy its Tailscale IPv4 address, usually starting with `100.`, or use its [MagicDNS name](https://tailscale.com/docs/how-to/connect-to-devices) if enabled. Avoid the PC’s own address, the router’s public address and LAN-only `.local` names.
4. **Try another network.** Leave the Mac awake, signed in and online. Switch Windows to a phone hotspot. Check that both devices are connected to Tailscale. Type the Mac’s address into CorgiDesk and click **Test connection**. The default is TCP 5900. You can skip nearby discovery.
5. **Verify the device and sign in.** Choose **Standard** in public beta.9 or **Share Mac screen** in development preview beta.31. Enter your Mac short username and Mac login password. Start in view-only mode. Check the desktop before enabling control. The test checks a service response. It cannot confirm device identity or account access.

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
| Public download beta.9 | Click **Use standard mode** or choose **Standard** on the connection page. Try **Low bandwidth** if needed. |
| Development preview beta.31 | Click **Use Compatible TCP** to keep a virtual display or **Share Mac screen** for the existing desktop. If the Mac does not confirm the virtual display, use **Share Mac screen**. |

**Recheck the target, enter the password and connect again.** The client does not retry sign-in automatically. These alternatives have no Mac audio. A virtual display may temporarily blank the physical screen. Check that nobody is using the Mac in person.

Before leaving, try reconnecting after a lock. Verify locally that authentication is still required after disconnecting. [Tailscale on macOS runs in the user session](https://tailscale.com/docs/how-to/run-unattended). Signing out or restarting can cut off access. Avoid testing a remote restart without a backup route.

**Test scope**　The menus and error paths match the two client builds. [UDP failure and TCP recovery](COMPATIBILITY.md#english) were observed on other routed networks. This Tailscale walkthrough still needs an end-to-end test. When reporting a problem, share the error code, version and route type. Omit addresses, device names and accounts.
