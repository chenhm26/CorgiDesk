# Can I reach my Mac while away?

[Home](README.md) · [Setup](MAC_SETUP.en.md) · [Tested devices](COMPATIBILITY.md#english) · [简体中文](AWAY.md)

**Leave your Mac powered, online, signed in and locked.** Try a connection from another network while you can still check the Mac in person. In our public beta.33 test, a normal disconnect left the Mac unlocked.

| State of the Mac | Can I connect? | What to check |
| --- | --- | --- |
| Signed in and awake, display off or absent | In beta.33 we reached the login window and unlocked the desktop. A Mac mini without a monitor also worked in an earlier test. | Check that only the display is asleep. |
| Signed in, locked and awake | We connected. You may see a lock screen or go straight to the desktop. | Use your Mac login password if prompted. Verify the lock separately when you leave. |
| Asleep | Our first check across wired networks timed out. Screen Sharing returned after a recorded background wake. We then signed in. | Wake locally or use a tested LAN wake method. CorgiDesk sends a local wake broadcast. Remote wake is not guaranteed. |
| Signed out | Tailscale went offline. A separate private route showed a first picture in about 1.5 s. macOS stayed at the login window. We didn't enter a desktop. | Use a separate network path. If you rely on Tailscale alone, have someone sign in locally. |
| Restarted | The connection dropped. By the time we checked, a signed-in, locked session existed. The private route showed a picture in about 1.1 s and we unlocked the desktop. Tailscale registration timed out. | Check sign-in and networking. [Reopening Tailscale](TAILSCALE.en.md) helped in this test. We didn't verify Tailscale before the first sign-in. |
| FileVault waiting for disk unlock at startup | CorgiDesk cannot unlock the disk | Unlock locally or through a separately tested method. Wait for macOS, networking and Screen Sharing to start. |
| MacBook with lid closed | Untested. This doesn't apply to a Mac mini. If closing the lid puts the Mac to sleep, the connection can drop. | Open the lid, connect power, wake the Mac and reconnect. Test your actual display and accessory setup before leaving. |
| Shut down, without power or offline | No | Restore power, start the Mac and reconnect its network. The wake button cannot guarantee a cold start. |

We tested public beta.33 on Windows 11 and one M6 Mac mini running macOS 27.3.1 on separate networks. [Test scope and gaps](COMPATIBILITY.md#english)

**Using Tailscale?** The [Mac client runs in a signed-in user session](https://tailscale.com/docs/how-to/run-unattended). Even if a locked Mac is reachable, you may need to sign in locally after a restart. [Remote setup and troubleshooting](TAILSCALE.en.md)

## Prepare a Mac mini without a monitor

1. In **System Settings → General → Sharing**, enable [Screen Sharing](https://support.apple.com/guide/mac-help/mh11848/mac) for the accounts that need access. Test with the monitor disconnected.
2. If you need continuous access, use [Energy settings](https://support.apple.com/guide/mac-help/mchlp1168/mac) to prevent automatic sleep when the display is off. Consider **Wake for network access**. Keeping the Mac awake uses more power.
3. For power outages, check the setting for starting up when power returns. Options depend on the model and macOS version. The Mac can still stop at disk unlock or the login window.
4. In [Lock Screen settings](https://support.apple.com/guide/mac-help/mh11784/mac), require a password **immediately** after the screen saver starts or the display turns off. Keep FileVault and password protection in place.
5. Switch the PC to another network and connect over a trusted VPN. Use **Help → Before leaving** to check the service, then sign in. Lock the Mac and reconnect to check you can reach the desktop.
6. In control mode, choose **Session settings → Remote actions → Request screen lock**. Check the remote screen before disconnecting. You can't send this request in view-only mode or after losing the connection. Verify in person that the Mac still requires authentication.

**FileVault at startup.** Once the disk is unlocked, follow the normal lock check. Apple describes [manual unlock over SSH](https://support.apple.com/guide/deployment/dep82064ec40/web) on Apple silicon with macOS 26 or later, Remote Login already on and a supported network available at startup. We have not tested that route. Routine Screen Sharing works without SSH.
