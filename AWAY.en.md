# Can I reach my Mac while away?

[Home](README.md) · [Setup](MAC_SETUP.en.md) · [Tested devices](COMPATIBILITY.md#english) · [简体中文](AWAY.md)

**Before leaving**, keep your Mac powered, awake, signed in and locked. Connect Windows through a phone hotspot, try a real session, then check in person that the Mac still requires authentication after disconnecting. Keep the lock password and FileVault protections in place.

| State of the Mac | Can I connect? | What to check |
| --- | --- | --- |
| Signed in and awake, display off or absent | Usually yes | Check that only the display is asleep. A Mac mini without a monitor worked in testing. |
| Signed in, locked and awake | Try connecting. An unlock may be required. | In beta.31 we received a first picture with the lock indicator still on. In other tests, viewing alone cleared it. Check the actual password prompt in person after disconnecting. |
| Asleep | Wake first, then connect | A wired LAN wake worked once. The Mac went back to sleep after about 25 seconds. Wake across networks remains untested. |
| Signed out or at the macOS login window after restart | Depends on the network and sharing service | A VPN that starts at sign-in may be offline. Access before sign-in remains unverified on this build. |
| FileVault waiting for disk unlock at startup | CorgiDesk cannot unlock the disk | Unlock locally or through a separately tested method. Wait for macOS, networking and Screen Sharing to start. |
| Shut down, without power or offline | No | Restore power, start the Mac and reconnect its network. The wake button cannot guarantee a cold start. |

Observations come from one Mac mini across builds. Reconnecting after a lock and wired wake were early tests. A beta.9 preview also revealed a risk after disconnecting. [Test scope and gaps](COMPATIBILITY.md#english)

**Using Tailscale?** The [Mac client runs in a signed-in user session](https://tailscale.com/docs/how-to/run-unattended). Even if a locked Mac is reachable, you may need to sign in locally after a restart. [Remote setup and troubleshooting](TAILSCALE.en.md)

## Rehearse while you have physical access

1. **Try an outside network.** Allow your account in [Screen Sharing](https://support.apple.com/guide/mac-help/mh11848/mac). Switch networks, connect to a trusted VPN and type the Mac address. Use **Help → Before leaving** to test the service. A response only confirms the service answered. Sign in and check the desktop.
2. **Try a locked session.** Check [when the Mac requires a password](https://support.apple.com/guide/mac-help/mh11784/mac). Lock the Mac locally and reconnect from Windows. An ordinary disconnect does not request a lock. In control mode, request a screen lock, check the remote image, disconnect and verify in person that the Mac requires authentication. Resolve any unexpected access before leaving.
3. **Check sleep and backup access.** Review [Wake for network access](https://support.apple.com/guide/mac-help/mh27905/mac) for your model. CorgiDesk sends a wake broadcast only on the local network. Avoid remote sleep, sign-out or restart tests without local help or another way in.

**FileVault at startup.** Once the disk is unlocked, follow the normal lock check. Apple describes [manual unlock over SSH](https://support.apple.com/guide/deployment/dep82064ec40/web) on Apple silicon with macOS 26 or later, Remote Login already on and a supported network available at startup. We have not tested that route. Routine Screen Sharing works without SSH.
