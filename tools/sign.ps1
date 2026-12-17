param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][ValidatePattern('^[a-fA-F0-9]{40}$')][string]$Thumbprint,
    [Parameter(Mandatory)][ValidatePattern('^https?://')][string]$TimestampServer
)

$ErrorActionPreference = 'Stop'
$program = Get-Item -LiteralPath $Executable
if ($program.Name -ne 'CorgiDesk.exe' -or $program.PSIsContainer) {
    throw 'Expected the staged copy of CorgiDesk.exe'
}
$cert = Get-ChildItem -Path Cert:\CurrentUser\My,Cert:\LocalMachine\My -CodeSigningCert |
    Where-Object { $_.Thumbprint -eq $Thumbprint -and $_.HasPrivateKey } |
    Select-Object -First 1
if (-not $cert -or $cert.NotBefore -gt (Get-Date) -or $cert.NotAfter -lt (Get-Date)) {
    [Console]::Error.WriteLine('No matching, current code signing certificate with a private key')
    exit 2
}
$signed = Set-AuthenticodeSignature -LiteralPath $program.FullName -Certificate $cert -HashAlgorithm SHA256 -TimestampServer $TimestampServer
$verified = Get-AuthenticodeSignature -LiteralPath $program.FullName
if ($signed.Status -ne 'Valid' -or $verified.Status -ne 'Valid' -or
    $verified.SignerCertificate.Thumbprint -ne $Thumbprint -or -not $verified.TimeStamperCertificate) {
    throw "Authenticode signature or timestamp verification failed. $($verified.StatusMessage)"
}
