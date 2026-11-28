$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'

$Uri = 'https://github.com/pbatard/libwdi/releases/download/v1.5.1/zadig-2.9.exe'
$ExpectedSha256 = '4ECAA95DF3DA3621486A043AEF8B3050B8BAFE7C901402871E816229EF82039B'
$ExpectedVersion = '2.9.788'
$ExpectedSigner = 'Akeo Consulting'
$Destination = Join-Path (Split-Path -Parent $PSScriptRoot) 'resources\third_party\zadig-2.9.exe'

New-Item -ItemType Directory -Force -Path (Split-Path -Parent $Destination) | Out-Null
if (-not (Test-Path -LiteralPath $Destination)) {
    Write-Host 'Fetching the official Zadig 2.9.788 release asset...'
    Invoke-WebRequest -Uri $Uri -OutFile $Destination -UseBasicParsing
}

$ActualSha256 = (Get-FileHash -LiteralPath $Destination -Algorithm SHA256).Hash.ToUpperInvariant()
if ($ActualSha256 -ne $ExpectedSha256) {
    Remove-Item -LiteralPath $Destination -Force -ErrorAction SilentlyContinue
    throw "Zadig SHA-256 mismatch. Expected $ExpectedSha256, received $ActualSha256."
}

$Version = [System.Diagnostics.FileVersionInfo]::GetVersionInfo($Destination).ProductVersion
if ($Version -ne $ExpectedVersion) { throw "Unexpected Zadig product version '$Version'." }

$SignatureVerified = $false
try {
    Import-Module Microsoft.PowerShell.Security -Force -ErrorAction Stop
    $Signature = Get-AuthenticodeSignature -LiteralPath $Destination
    if ($Signature.Status -ne 'Valid') { throw "Authenticode status is $($Signature.Status)." }
    if (-not $Signature.SignerCertificate -or $Signature.SignerCertificate.Subject -notmatch [regex]::Escape($ExpectedSigner)) {
        throw 'The Authenticode publisher is not Akeo Consulting.'
    }
    $SignatureVerified = $true
}
catch {
    Write-Warning "PowerShell signature cmdlet unavailable or failed: $($_.Exception.Message)"
    if (-not ('GriffinPowerMate.BuildWinTrust' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
namespace GriffinPowerMate {
  public static class BuildWinTrust {
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct FILE_INFO { public UInt32 size; public IntPtr path; public IntPtr file; public IntPtr subject; }
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct TRUST_DATA {
      public UInt32 size; public IntPtr callback; public IntPtr sip; public UInt32 ui; public UInt32 revocation;
      public UInt32 choice; public IntPtr file; public UInt32 state; public IntPtr stateData;
      public IntPtr url; public UInt32 flags; public UInt32 context;
    }
    [DllImport("wintrust.dll", ExactSpelling=true, PreserveSig=true)]
    private static extern UInt32 WinVerifyTrust(IntPtr hwnd, ref Guid action, ref TRUST_DATA data);
    public static UInt32 Verify(string path) {
      IntPtr pathPtr = IntPtr.Zero, filePtr = IntPtr.Zero;
      try {
        pathPtr = Marshal.StringToCoTaskMemUni(path);
        var fi = new FILE_INFO { size=(UInt32)Marshal.SizeOf(typeof(FILE_INFO)), path=pathPtr, file=IntPtr.Zero, subject=IntPtr.Zero };
        filePtr = Marshal.AllocHGlobal(Marshal.SizeOf(typeof(FILE_INFO)));
        Marshal.StructureToPtr(fi, filePtr, false);
        var td = new TRUST_DATA { size=(UInt32)Marshal.SizeOf(typeof(TRUST_DATA)), callback=IntPtr.Zero, sip=IntPtr.Zero,
          ui=2, revocation=0, choice=1, file=filePtr, state=0, stateData=IntPtr.Zero, url=IntPtr.Zero,
          flags=0x80, context=0 };
        Guid action = new Guid("00AAC56B-CD44-11d0-8CC2-00C04FC295EE");
        return WinVerifyTrust(IntPtr.Zero, ref action, ref td);
      } finally { if(filePtr!=IntPtr.Zero) Marshal.FreeHGlobal(filePtr); if(pathPtr!=IntPtr.Zero) Marshal.FreeCoTaskMem(pathPtr); }
    }
  }
}
'@
    }
    if ([GriffinPowerMate.BuildWinTrust]::Verify($Destination) -ne 0) {
        throw 'WinVerifyTrust rejected the Zadig executable.'
    }
    $Certificate = [System.Security.Cryptography.X509Certificates.X509Certificate]::CreateFromSignedFile($Destination)
    if ($Certificate.Subject -notmatch [regex]::Escape($ExpectedSigner)) { throw 'Unexpected Authenticode publisher.' }
    $SignatureVerified = $true
}
if (-not $SignatureVerified) { throw 'Zadig Authenticode signature could not be verified.' }

Write-Host "Verified Zadig $ExpectedVersion, SHA-256 $ActualSha256, publisher $ExpectedSigner."

