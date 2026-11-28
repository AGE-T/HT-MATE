$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'

$uri = 'https://github.com/pbatard/libwdi/releases/download/v1.5.1/zadig-2.9.exe'
$expectedSha256 = '4ECAA95DF3DA3621486A043AEF8B3050B8BAFE7C901402871E816229EF82039B'
$expectedVersion = '2.9.788'
$expectedSigner = 'Akeo Consulting'

$bundledZadig = Join-Path $PSScriptRoot 'third_party\zadig-2.9.exe'
$toolRoot = Join-Path $env:LOCALAPPDATA 'GriffinPowerMate\tools'
New-Item -ItemType Directory -Path $toolRoot -Force | Out-Null
$cachedZadig = Join-Path $toolRoot 'zadig-2.9.exe'
$zadigPath = if (Test-Path -LiteralPath $bundledZadig) { $bundledZadig } else { $cachedZadig }

Write-Host 'Griffin PowerMate driver setup'
Write-Host 'This utility will install the official WinUSB driver for VID 077D / PID 0410.'
Write-Host 'It will not change any driver automatically. Review the selected device in Zadig.'

if (-not (Test-Path -LiteralPath $zadigPath)) {
    Write-Host 'Downloading the pinned official Zadig 2.9 release...'
    Invoke-WebRequest -Uri $uri -OutFile $zadigPath -UseBasicParsing
}

$actualHash = (Get-FileHash -LiteralPath $zadigPath -Algorithm SHA256).Hash.ToUpperInvariant()
if ($actualHash -ne $expectedSha256) {
    Remove-Item -LiteralPath $zadigPath -Force -ErrorAction SilentlyContinue
    throw "Zadig SHA-256 mismatch. Expected $expectedSha256, received $actualHash. The file was removed."
}

$signatureVerified = $false
try {
    Import-Module Microsoft.PowerShell.Security -Force -ErrorAction Stop
    $signature = Get-AuthenticodeSignature -LiteralPath $zadigPath
    if ($signature.Status -ne 'Valid') {
        throw "Authenticode status is $($signature.Status)."
    }
    if (-not $signature.SignerCertificate -or $signature.SignerCertificate.Subject -notmatch [regex]::Escape($expectedSigner)) {
        throw 'The Authenticode signer is not Akeo Consulting.'
    }
    $signatureVerified = $true
}
catch {
    Write-Warning "PowerShell Authenticode cmdlet unavailable or failed: $($_.Exception.Message)"
    Write-Host 'Falling back to the Windows WinVerifyTrust API for signature validation.'
    if (-not ('GriffinPowerMate.WinTrust' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;

namespace GriffinPowerMate {
    public static class WinTrust {
        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        private struct WINTRUST_FILE_INFO {
            public UInt32 cbStruct;
            public IntPtr pcwszFilePath;
            public IntPtr hFile;
            public IntPtr pgKnownSubject;
        }

        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        private struct WINTRUST_DATA {
            public UInt32 cbStruct;
            public IntPtr pPolicyCallbackData;
            public IntPtr pSIPClientData;
            public UInt32 dwUIChoice;
            public UInt32 fdwRevocationChecks;
            public UInt32 dwUnionChoice;
            public IntPtr pFile;
            public UInt32 dwStateAction;
            public IntPtr hWVTStateData;
            public IntPtr pwszURLReference;
            public UInt32 dwProvFlags;
            public UInt32 dwUIContext;
        }

        [DllImport("wintrust.dll", ExactSpelling = true, PreserveSig = true)]
        private static extern UInt32 WinVerifyTrust(IntPtr hwnd, ref Guid actionId, ref WINTRUST_DATA data);

        public static UInt32 Verify(string path) {
            IntPtr pathPtr = IntPtr.Zero;
            IntPtr filePtr = IntPtr.Zero;
            try {
                pathPtr = Marshal.StringToCoTaskMemUni(path);
                var fileInfo = new WINTRUST_FILE_INFO {
                    cbStruct = (UInt32)Marshal.SizeOf(typeof(WINTRUST_FILE_INFO)),
                    pcwszFilePath = pathPtr,
                    hFile = IntPtr.Zero,
                    pgKnownSubject = IntPtr.Zero
                };
                filePtr = Marshal.AllocHGlobal(Marshal.SizeOf(typeof(WINTRUST_FILE_INFO)));
                Marshal.StructureToPtr(fileInfo, filePtr, false);
                var data = new WINTRUST_DATA {
                    cbStruct = (UInt32)Marshal.SizeOf(typeof(WINTRUST_DATA)),
                    pPolicyCallbackData = IntPtr.Zero,
                    pSIPClientData = IntPtr.Zero,
                    dwUIChoice = 2, // WTD_UI_NONE
                    fdwRevocationChecks = 0,
                    dwUnionChoice = 1, // WTD_CHOICE_FILE
                    pFile = filePtr,
                    dwStateAction = 0, // WTD_STATEACTION_IGNORE
                    hWVTStateData = IntPtr.Zero,
                    pwszURLReference = IntPtr.Zero,
                    dwProvFlags = 0x80, // WTD_REVOCATION_CHECK_CHAIN_EXCLUDE_ROOT
                    dwUIContext = 0
                };
                Guid action = new Guid("00AAC56B-CD44-11d0-8CC2-00C04FC295EE");
                return WinVerifyTrust(IntPtr.Zero, ref action, ref data);
            }
            finally {
                if (filePtr != IntPtr.Zero) Marshal.FreeHGlobal(filePtr);
                if (pathPtr != IntPtr.Zero) Marshal.FreeCoTaskMem(pathPtr);
            }
        }
    }
}
'@
    }
    $trustResult = [GriffinPowerMate.WinTrust]::Verify($zadigPath)
    if ($trustResult -ne 0) {
        throw ('WinVerifyTrust rejected Zadig. HRESULT: 0x{0:X8}' -f $trustResult)
    }
    $certificate = [System.Security.Cryptography.X509Certificates.X509Certificate]::CreateFromSignedFile($zadigPath)
    if ($certificate.Subject -notmatch [regex]::Escape($expectedSigner)) {
        throw "Unexpected signer subject: $($certificate.Subject)"
    }
    $signatureVerified = $true
}

if (-not $signatureVerified) { throw 'Zadig signature could not be verified. Refusing to launch.' }

$version = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($zadigPath).ProductVersion
if ($version -ne $expectedVersion) {
    throw "Unexpected Zadig product version '$version'. Expected '$expectedVersion'."
}

Write-Host 'Verified official Zadig 2.9.788 (Akeo Consulting).'
Write-Host 'In Zadig: Options > List All Devices > Griffin PowerMate (077D:0410) > WinUSB > Replace Driver.'
Write-Host 'Zadig requests elevation itself if Windows requires it.'
Start-Process -FilePath $zadigPath -Wait
