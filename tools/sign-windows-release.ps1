#requires -Version 7.2
param([Parameter(Mandatory)][string]$BuildDirectory)
$ErrorActionPreference = 'Stop'
$build = (Resolve-Path -LiteralPath $BuildDirectory).Path
$cache = Get-Content -LiteralPath (Join-Path $build 'CMakeCache.txt') -Raw
if ($cache -notmatch '(?m)^CMAKE_PROJECT_VERSION:STATIC=(\d+\.\d+\.\d+)\r?$') {
    throw 'Missing CMake project version'
}
$version = $Matches[1]
$exe = Join-Path $build 'Cliptiq.exe'
$bytes = [IO.File]::ReadAllBytes($exe)
if (!$bytes.Length -or $bytes.Length -gt 5MB -or
    [BitConverter]::ToUInt16($bytes, [BitConverter]::ToInt32($bytes, 60) + 4) -ne 0x8664) {
    throw 'Expected a Windows x64 executable up to 5 MiB'
}
$key = [Security.Cryptography.CngKey]::Open('Cliptiq.Windows.x64.Updates.v1')
try {
    $public = [Convert]::ToHexString($key.Export([Security.Cryptography.CngKeyBlobFormat]::EccPublicBlob))
    if ($public -ne '45435331200000007D0B633486D6241A04526AC1633803E7BCFBB40B2AD6BC70ECC0DA3A7AAA63B0E5EF5C28525C25393AB3DD6AA8946CF0BA53E45F08A3AAEEAB4CA0E3B1ABB320') {
        throw 'This key does not match the pinned Windows release key'
    }
    $signer = [Security.Cryptography.ECDsaCng]::new($key)
    $name = "Cliptiq-$version-Windows-x64.exe"
    $hash = [Security.Cryptography.IncrementalHash]::CreateHash([Security.Cryptography.HashAlgorithmName]::SHA256)
    $hash.AppendData([Text.Encoding]::ASCII.GetBytes($name + [char]10))
    $hash.AppendData($bytes)
    $digest = $hash.GetHashAndReset()
    $signature = $signer.SignHash($digest)
    if ($signature.Length -ne 64 -or !$signer.VerifyHash($digest, $signature)) { throw 'Invalid signature' }
    $dest = Join-Path $build $name
    [IO.File]::WriteAllBytes($dest, $bytes)
    [IO.File]::WriteAllBytes("$dest.sig", $signature)
    Write-Output $dest, "$dest.sig"
} finally {
    if ($hash) { $hash.Dispose() }
    if ($signer) { $signer.Dispose() }
    $key.Dispose()
}
