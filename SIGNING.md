# 下载验证 / Verifying downloads

## 中文

[公开预览版 v0.10.0-beta.6](https://github.com/chenhm26/CorgiDesk/releases/tag/v0.10.0-beta.6) 使用 `CorgiDesk Release` 签署 SHA-256 清单，EXE 暂无 Windows 数字签名。发布公钥指纹为 `0EAE F453 DB88 BA45 E152  3C50 A86D 7B42 D372 114F`。使用前请通过独立渠道确认指纹。

下载便携包时，同时下载 `SHA256SUMS.txt`、`SHA256SUMS.txt.asc` 和 `CorgiDesk-release-key.asc`。仅下载便携包时，下面示例的最后一项换成 `CorgiDesk-v0.10.0-beta.6-windows-x64.zip`。

v0.10.0-beta.3 的原始本地预览包没有 GPG 或 Windows 签名。可用 `Get-FileHash -Algorithm SHA256 .\CorgiDesk.exe` 与 `SHA256SUMS.txt` 中的同名项比较。两份文件来自同一下载地址时，校验值一致只能说明它们相符，无法证明发布者身份。

### 核对带 GPG 签名的版本

发布公钥只使用 `CorgiDesk Release` 这个名称。任何人都可以创建同名密钥，请务必核对完整指纹。

1. 从已经确认可信的渠道取得维护者的 **40 位主密钥指纹** 和验签脚本。只信任独立确认过的指纹。不要直接运行待验压缩包内的脚本。
2. 将下载的文件与同一版本的 `SHA256SUMS.txt`、`SHA256SUMS.txt.asc`、`CorgiDesk-release-key.asc` 放入同一目录。保持原文件名和换行符。
3. 使用 Python 3.9+ 和支持 `--assert-signer` 的 GnuPG，在可信的源码目录运行下方 PowerShell 命令。示例只检查独立的 EXE。检查便携包时，换成预期版本的完整 ZIP 文件名。

```powershell
$folder = Read-Host 'Download folder'
$fp = Read-Host 'Trusted GPG primary fingerprint'
python tools/verify_release.py "$folder" --fingerprint "$fp" --only CorgiDesk.exe
```

下载了全部四个文件时，去掉 `--only CorgiDesk.exe` 即可同时检查 EXE、便携包、离线源码包和仓库快照。工具在临时密钥库中离线核验签名，再检查文件哈希。只有退出码为 0 才表示通过。签名不能证明版本是最新的，也无法离线发现下载后新公布的密钥撤销。请另行核对目标版本和当前有效指纹。

若发布说明标为已签名，但文件缺失、指纹不符或验签失败，请停止使用，通过 [安全反馈渠道](SECURITY.md) 联系维护者。GPG 签署校验清单。Windows 的“数字签名”页显示的是单独的 Authenticode 签名。

## English

[Public preview v0.10.0-beta.6](https://github.com/chenhm26/CorgiDesk/releases/tag/v0.10.0-beta.6) ships with a checksum manifest signed by `CorgiDesk Release`. The EXE has no Windows Authenticode signature. Confirm the primary fingerprint `0EAE F453 DB88 BA45 E152  3C50 A86D 7B42 D372 114F` through an independent channel.

For the portable ZIP, download `SHA256SUMS.txt`, `SHA256SUMS.txt.asc` and `CorgiDesk-release-key.asc` alongside it. Use `--only CorgiDesk-v0.10.0-beta.6-windows-x64.zip` in the example below.

The original v0.10.0-beta.3 local preview has neither a GPG signature nor a Windows signature. Compare `Get-FileHash -Algorithm SHA256 .\CorgiDesk.exe` with its line in `SHA256SUMS.txt`. A matching checksum from the same download site cannot establish publisher identity.

### Verify a GPG-signed release

The release key uses the name `CorgiDesk Release`. Anyone can copy that name. Always verify the full fingerprint.

1. Obtain the maintainer’s **40-digit primary fingerprint** and verifier from an independently trusted channel. Never run a verifier from the archive you are checking.
2. Save your download alongside the matching `SHA256SUMS.txt`, `SHA256SUMS.txt.asc` and `CorgiDesk-release-key.asc`. Preserve names and line endings.
3. Use Python 3.9+ and GnuPG with `--assert-signer` support. Run the PowerShell example above from a trusted source checkout. Replace `CorgiDesk.exe` with the exact expected ZIP filename to check one archive. Omit `--only CorgiDesk.exe` to verify the standalone EXE and all three archives together.

The verifier checks the signature offline in a temporary keyring before checking hashes. Only exit code 0 means success. Check the intended version and current fingerprint separately. Offline verification cannot discover later key revocations or guarantee the newest release.

If a signed release lacks verification files or fails a check, stop and [contact the maintainer privately](SECURITY.md). GPG authenticates the checksum file. Windows shows Authenticode signatures separately.
