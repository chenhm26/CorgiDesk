# 下载验证 / Verifying downloads

## 中文

[公开预览版 v0.14.0-beta.6](https://github.com/chenhm26/CorgiDesk/releases/tag/v0.14.0-beta.6) 使用 `CorgiDesk Release` 签署 SHA-256 清单，EXE 暂无 Windows 数字签名。发布公钥指纹为 `0EAE F453 DB88 BA45 E152  3C50 A86D 7B42 D372 114F`。使用前请通过独立渠道确认指纹。

下载便携包时，同时下载 `SHA256SUMS.txt`、`SHA256SUMS.txt.asc` 和 `CorgiDesk-release-key.asc`。仅下载便携包时，下面示例的最后一项换成 `CorgiDesk-v0.14.0-beta.6-windows-x64.zip`。

### 核对 GPG 签名和 SHA-256

发布公钥只使用 `CorgiDesk Release` 这个名称。任何人都可以创建同名密钥，请务必核对完整指纹。

1. 从已经确认可信的渠道取得维护者的 **40 位主密钥指纹** 和验签脚本。只信任独立确认过的指纹。不要直接运行待验压缩包内的脚本。
2. 将下载的文件与同一版本的 `SHA256SUMS.txt`、`SHA256SUMS.txt.asc`、`CorgiDesk-release-key.asc` 放入同一目录。保持原文件名和换行符。
3. 使用 Python 3.9+ 和支持 `--assert-signer` 的 GnuPG，在可信的源码目录运行下方 PowerShell 命令。示例只检查独立的 EXE。检查便携包时，换成预期版本的完整 ZIP 文件名。

```powershell
$folder = Read-Host 'Download folder'
$fp = Read-Host 'Trusted GPG primary fingerprint'
python tools/verify_release.py "$folder" --fingerprint "$fp" --only CorgiDesk.exe
```

本地保留完整四项文件时，去掉 `--only CorgiDesk.exe` 即可同时检查 EXE、便携包、离线源码包和仓库快照。工具在临时密钥库中离线核验签名，再检查文件哈希。只有退出码为 0 才表示通过。签名不能证明版本是最新的，也无法离线发现下载后新公布的密钥撤销。请另行核对目标版本和当前有效指纹。

v0.14 起，Release 只附加 EXE、便携包及三份校验文件。同时验证两个运行文件时，把 `--only CorgiDesk.exe` 换成 `--public-only`。为兼容已有客户端，签名清单仍包含两份本地源码归档的摘要；这两份 ZIP 不作为公开附件。源码通过 GitHub 仓库的对应版本标签获取，发布任务从标签重建仓库快照并核对其签名摘要。

若发布说明标为已签名，但文件缺失、指纹不符或验签失败，请停止使用，通过 [安全反馈渠道](SECURITY.md) 联系维护者。GPG 签署校验清单。Windows 的“数字签名”页显示的是单独的 Authenticode 签名。

### v0.14 内置更新检查

客户端只从项目的 GitHub Releases 获取更新。列表和说明仅供阅读，签名覆盖校验清单。客户端内置上方指纹对应的公钥，使用 Nettle 核验当前发行格式的 OpenPGP v4 Ed25519Legacy / SHA-256 分离签名，无需安装 GnuPG。随后检查清单中的四个文件名、EXE 的 SHA-256、产品名和版本号，拒绝回退或重复安装。

程序不会联网查询撤销状态，也不会从下载包导入新公钥。若发布密钥、签名格式或有效期发生变化，内置检查可能停止。当前内置密钥有效期截至 2028 年 12 月 16 日 06:00:35 UTC。请核对系统时间，另行确认有效指纹，再按上文手动验证。若怀疑密钥泄露，请停用自动更新并联系维护者。

安装需要可写且支持硬链接与原子替换的目录，例如本地 NTFS。关闭所有实例后，将当前 EXE 移至别处，再把同目录中的 `CorgiDesk.exe.previous-v版本号.exe` 复制为 `CorgiDesk.exe` 即可回退。请保留备份，确认恢复后再清理。

## English

Starting with v0.14, Releases attach only the EXE, Windows ZIP and three verification files. Use `--public-only` instead of `--only CorgiDesk.exe` to verify both binaries. The signed manifest retains two local source archive entries for updater compatibility; those ZIPs are not uploaded. Clone the repository at the matching version tag for source. Publishing reconstructs the repository snapshot from that tag and verifies its signed checksum.

[Public preview v0.14.0-beta.6](https://github.com/chenhm26/CorgiDesk/releases/tag/v0.14.0-beta.6) ships with a checksum manifest signed by `CorgiDesk Release`. The EXE has no Windows Authenticode signature. Confirm the primary fingerprint `0EAE F453 DB88 BA45 E152  3C50 A86D 7B42 D372 114F` through an independent channel.

For the portable ZIP, download `SHA256SUMS.txt`, `SHA256SUMS.txt.asc` and `CorgiDesk-release-key.asc` alongside it. Use `--only CorgiDesk-v0.14.0-beta.6-windows-x64.zip` in the example below.

### Verify the GPG signature and SHA-256 checksums

The release key uses the name `CorgiDesk Release`. Anyone can copy that name. Always verify the full fingerprint.

1. Obtain the maintainer’s **40-digit primary fingerprint** and verifier from an independently trusted channel. Never run a verifier from the archive you are checking.
2. Save your download alongside the matching `SHA256SUMS.txt`, `SHA256SUMS.txt.asc` and `CorgiDesk-release-key.asc`. Preserve names and line endings.
3. Use Python 3.9+ and GnuPG with `--assert-signer` support. Run the PowerShell example above from a trusted source checkout. Replace `CorgiDesk.exe` with the exact expected ZIP filename to check one archive. Omit `--only CorgiDesk.exe` to verify the standalone EXE and all three archives together.

The verifier checks the signature offline in a temporary keyring before checking hashes. Only exit code 0 means success. Check the intended version and current fingerprint separately. Offline verification cannot discover later key revocations or guarantee the newest release.

If a signed release lacks verification files or fails a check, stop and [contact the maintainer privately](SECURITY.md). GPG authenticates the checksum file. Windows shows Authenticode signatures separately.

### In-app verification in v0.14

Updates come only from the project’s GitHub Releases. The signature covers the manifest. Treat the listing and notes as informational. The app embeds the public key matching the fingerprint above and uses Nettle to verify the current OpenPGP v4 Ed25519Legacy / SHA-256 detached signature format without installing GnuPG. It checks all four manifest names, the EXE hash, product name and version and rejects downgrades and reinstalls.

The app does not check revocation online or import new keys from downloads. Key rotation, expiration or a change in signature format can stop updates. The embedded key expires on 16 December 2028 at 06:00:35 UTC. Check the system clock, independently confirm the current fingerprint and verify manually as described above. Disable automatic updates and contact the maintainer if you suspect a compromised key.

Installation needs a writable folder with hard links and atomic replacement, such as local NTFS. To roll back, close all instances, move the current EXE aside and copy `CorgiDesk.exe.previous-vVERSION.exe` in the same folder to `CorgiDesk.exe`. Keep the backup until you have confirmed recovery.
