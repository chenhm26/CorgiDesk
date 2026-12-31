# 下载验证 / Verifying downloads

## 中文

### SmartScreen 提示

<img src="docs/smartscreen.png" width="820" alt="SmartScreen 提示示意。看到未知发布者时先不运行，核对来源、哈希和签名，有异常就停止。">

Windows 可能显示「Windows 已保护你的电脑」。先选择不运行，确认文件来自 [CorgiDesk 官方发布页](https://github.com/chenhm26/CorgiDesk/releases)。[微软对 SmartScreen 的说明](https://learn.microsoft.com/zh-cn/windows/apps/package-and-deploy/smartscreen-reputation)

| 看到的提示 | 接下来怎么做 |
| --- | --- |
| 未识别的应用，发布者未知 | 核对下载来源、版本和文件名。当前公开 EXE 没有 Windows 代码签名。 |
| 不确定文件是否完整 | 在下载目录打开 PowerShell，按下方方法比较 SHA-256，再验证 GPG 签名。 |
| 哈希不同、签名失败、报告威胁或组织策略阻止 | 停止运行。不要关闭防护或添加排除项。单位设备请联系管理员。 |

在 PowerShell 输入 `Get-FileHash -Algorithm SHA256 -LiteralPath `，在末尾空格后拖入下载的 ZIP，再按回车。对照**同一版本**的 `SHA256SUMS.txt` 中同名文件的完整 64 位值。ZIP 和 EXE 各有自己的哈希。哈希匹配只能说明文件与清单相符，确认清单来源仍需下方验签步骤。

也可把已公开的 EXE 的 SHA-256 粘贴到 [VirusTotal 搜索框](https://www.virustotal.com/gui/home/search)，[按哈希查已有报告](https://docs.virustotal.com/docs/searching)。不需要上传文件。没有报告或未检出威胁都无法保证安全。

下载 [v0.14.0-beta.34](https://github.com/chenhm26/CorgiDesk/releases/tag/v0.14.0-beta.34) 后，请确认 SHA-256 清单带有 `CorgiDesk Release` 的有效签名。EXE 暂无 Windows 数字签名。发布公钥指纹为 `0EAE F453 DB88 BA45 E152  3C50 A86D 7B42 D372 114F`。使用前请通过独立渠道确认指纹。

下载便携包时，同时下载 `SHA256SUMS.txt`、`SHA256SUMS.txt.asc` 和 `CorgiDesk-release-key.asc`。仅下载便携包时，下面示例的最后一项换成 `CorgiDesk-v0.14.0-beta.34-windows-x64.zip`。

### 核对 GPG 签名和 SHA-256

发布公钥只使用 `CorgiDesk Release` 这个名称。任何人都可以创建同名密钥，请务必核对完整指纹。

1. 从已经确认可信的渠道取得维护者的 **40 位主密钥指纹** 和验签脚本。只信任独立确认过的指纹。不要直接运行待验压缩包内的脚本。
2. 将下载的文件与同一版本的 `SHA256SUMS.txt`、`SHA256SUMS.txt.asc`、`CorgiDesk-release-key.asc` 放入同一目录。保持原文件名和换行符。
3. 使用 Python 3.9+ 和GnuPG 2.2 或更高版本，在可信的源码目录运行下方 PowerShell 命令。示例只检查独立的 EXE。检查便携包时，换成预期版本的完整 ZIP 文件名。

```powershell
$folder = Read-Host 'Download folder'
$fp = Read-Host 'Trusted GPG primary fingerprint'
python tools/verify_release.py "$folder" --fingerprint "$fp" --only CorgiDesk.exe
```

本地保留完整四项文件时，去掉 `--only CorgiDesk.exe` 即可同时检查 EXE、便携包、离线源码包和仓库快照。工具在临时密钥库中离线核验签名，再检查文件哈希。只有退出码为 0 才表示通过。签名不能证明版本是最新的，也无法离线发现下载后新公布的密钥撤销。请另行核对目标版本和当前有效指纹。

把 `--only CorgiDesk.exe` 换成 `--public-only` 即可核对两个 Windows 下载件。为兼容现有更新器，Windows 清单保留两份本地源码归档的摘要。源码通过 GitHub 对应版本标签提供。发布时会从标签重建仓库快照并核对其签名摘要。

### 验证 Linux 下载

从 beta.33 之后的版本起，目录下载名 `CorgiDesk-v<版本>-x86_64.AppImage` 是旧名 `CorgiDesk-v<版本>-linux-x86_64.AppImage` 的逐字节副本。签名清单保留旧名与原有三行顺序，旧客户端继续按旧名下载。新版验证工具的 `--linux --only` 接受该版本的准确别名，并按签名清单中的旧名核对哈希。全量验证需要两个文件。beta.33 及之前的下载不变。

下载所选的 DEB 或 AppImage、`SHA256SUMS-linux.txt`、`SHA256SUMS-linux.txt.asc` 和同一份发布公钥。请在可信的源码目录执行命令。在终端把独立核对的 40 位主密钥指纹赋给变量 `fp`。下例验证 DEB，验证 AppImage 时将文件名末尾的 `.deb` 改成 `.AppImage`。

```sh
python3 tools/verify_release.py ~/Downloads --fingerprint "$fp" --linux --only CorgiDesk-v0.14.0-beta.34-linux-x86_64.deb
```

Linux 清单还包含 `SHA256SUMS.txt` 的摘要，将两个平台关联到同一份源码。若要一次核对两个 Linux 包，同时下载 `SHA256SUMS.txt`，省略 `--only` 和文件名。

若发布说明标为已签名，但文件缺失、指纹不符或验签失败，请停止使用，通过 [安全反馈渠道](SECURITY.md) 联系维护者。GPG 签署校验清单。Windows 的“数字签名”页显示的是单独的 Authenticode 签名。

### v0.14 内置更新检查

客户端只从项目的 GitHub Releases 获取更新。列表和说明仅供阅读，签名覆盖校验清单。客户端内置上方指纹对应的公钥，使用 Nettle 核验当前发行格式的 OpenPGP v4 Ed25519Legacy / SHA-256 分离签名，无需安装 GnuPG。随后检查清单中的四个文件名、EXE 的 SHA-256、产品名和版本号，拒绝回退或重复安装。

程序不会联网查询撤销状态，也不会从下载包导入新公钥。若发布密钥、签名格式或有效期发生变化，内置检查可能停止。当前内置密钥有效期截至 2028 年 12 月 16 日 06:00:35 UTC。请核对系统时间，另行确认有效指纹，再按上文手动验证。若怀疑密钥泄露，请停用自动更新并联系维护者。

安装需要可写且支持硬链接与原子替换的目录，例如本地 NTFS。关闭所有实例后，将当前 EXE 移至别处，再把同目录中的 `CorgiDesk.exe.previous-v版本号.exe` 复制为 `CorgiDesk.exe` 即可回退。请保留备份，确认恢复后再清理。

## English

### SmartScreen on Windows

<img src="docs/smartscreen.en.png" width="820" alt="Illustrated SmartScreen warning. Pause, verify the source, hash and signature, and stop if anything differs.">

If you see “Windows protected your PC”, stop before running the file. Confirm it came from the [official CorgiDesk releases](https://github.com/chenhm26/CorgiDesk/releases). [Microsoft explains SmartScreen reputation](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/smartscreen-reputation).

| What you see | What to check |
| --- | --- |
| Unrecognized app or unknown publisher | Confirm the source, version and filename. The public EXE has no Windows code signature. |
| Unsure whether the file is intact | Compare the SHA-256 hash in PowerShell, then verify the GPG signature below. |
| Hash mismatch, invalid signature, malware warning or organization block | Stop. Keep protection enabled. Contact your administrator on a managed device. |

In PowerShell, type `Get-FileHash -Algorithm SHA256 -LiteralPath` followed by a space, drag in the downloaded ZIP and press Enter. Compare all 64 digits against the same filename in that release’s `SHA256SUMS.txt`. The ZIP and EXE have different hashes. A matching hash only shows agreement with the manifest. Verify the manifest signature as described below.

You can also paste the published EXE’s SHA-256 into [VirusTotal Search](https://www.virustotal.com/gui/home/search) to [look up an existing report](https://docs.virustotal.com/docs/searching). No upload is needed. Missing reports and zero detections cannot establish safety.

Use `--public-only` instead of `--only CorgiDesk.exe` to verify both Windows downloads. For updater compatibility the signed Windows manifest retains two local source archive entries. Clone the repository at the matching tag for source. Publication reconstructs the repository snapshot and checks its signed digest.

After downloading [v0.14.0-beta.34](https://github.com/chenhm26/CorgiDesk/releases/tag/v0.14.0-beta.34), verify that the checksum manifest has a valid signature from `CorgiDesk Release`. The EXE has no Windows Authenticode signature. Confirm the primary fingerprint `0EAE F453 DB88 BA45 E152  3C50 A86D 7B42 D372 114F` through an independent channel.

For the portable ZIP, download `SHA256SUMS.txt`, `SHA256SUMS.txt.asc` and `CorgiDesk-release-key.asc` alongside it. Use `--only CorgiDesk-v0.14.0-beta.34-windows-x64.zip` in the example below.

### Verify the GPG signature and SHA-256 checksums

The release key uses the name `CorgiDesk Release`. Anyone can copy that name. Always verify the full fingerprint.

1. Obtain the maintainer’s **40-digit primary fingerprint** and verifier from an independently trusted channel. Never run a verifier from the archive you are checking.
2. Save your download alongside the matching `SHA256SUMS.txt`, `SHA256SUMS.txt.asc` and `CorgiDesk-release-key.asc`. Preserve names and line endings.
3. Use Python 3.9+ and GnuPG 2.2 or later. Run the PowerShell example above from a trusted source checkout. Replace `CorgiDesk.exe` with the exact expected ZIP filename to check one archive. Omit `--only CorgiDesk.exe` to verify the standalone EXE and all three archives together.

The verifier checks the signature offline in a temporary keyring before checking hashes. Only exit code 0 means success. Check the intended version and current fingerprint separately. Offline verification cannot discover later key revocations or guarantee the newest release.

If a signed release lacks verification files or fails a check, stop and [contact the maintainer privately](SECURITY.md). GPG authenticates the checksum file. Windows shows Authenticode signatures separately.

### Verify a Linux download

For releases after beta.33, the catalog name `CorgiDesk-v<version>-x86_64.AppImage` is a byte-for-byte copy of the legacy download. The three signed lines and updater URL keep the legacy spelling. Use the updated verifier with `--linux --only` and the exact filename to check either copy against that signed digest. Full verification requires both copies for these releases.

Download `SHA256SUMS-linux.txt`, `SHA256SUMS-linux.txt.asc` and the same release public key alongside the DEB or AppImage. From a trusted checkout, set the shell variable `fp` to the independently confirmed fingerprint. Replace `.deb` with `.AppImage` for that package.

```sh
python3 tools/verify_release.py ~/Downloads --fingerprint "$fp" --linux --only CorgiDesk-v0.14.0-beta.34-linux-x86_64.deb
```

The Linux manifest includes a digest of `SHA256SUMS.txt` to bind both platforms to the same source snapshot. To verify both Linux packages together, also download `SHA256SUMS.txt` and omit `--only` and the filename.

### In-app verification in v0.14

Updates come only from the project’s GitHub Releases. The signature covers the manifest. Treat the listing and notes as informational. The app embeds the public key matching the fingerprint above and uses Nettle to verify the current OpenPGP v4 Ed25519Legacy / SHA-256 detached signature format without installing GnuPG. It checks all four manifest names, the EXE hash, product name and version and rejects downgrades and reinstalls.

The app does not check revocation online or import new keys from downloads. Key rotation, expiration or a change in signature format can stop updates. The embedded key expires on 16 December 2028 at 06:00:35 UTC. Check the system clock, independently confirm the current fingerprint and verify manually as described above. Disable automatic updates and contact the maintainer if you suspect a compromised key.

Installation needs a writable folder with hard links and atomic replacement, such as local NTFS. To roll back, close all instances, move the current EXE aside and copy `CorgiDesk.exe.previous-vVERSION.exe` in the same folder to `CorgiDesk.exe`. Keep the backup until you have confirmed recovery.
