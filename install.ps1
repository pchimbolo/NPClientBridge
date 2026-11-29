param([switch]$Uninstall)
$ErrorActionPreference = 'Stop'

$TrackIRDir = 'C:\Program Files (x86)\TrackIR5'
$Proxy      = Join-Path $TrackIRDir 'NPClient64.dll'
$Real       = Join-Path $TrackIRDir 'NPClient64_NP.dll'
$Built      = Join-Path $PSScriptRoot 'bin\NPClient64.dll'
$ConfigDir  = 'C:\ProgramData\NPClientBridge'
$ConfigSrc  = Join-Path $PSScriptRoot 'NPClientBridge.ini'

function Is-NaturalPoint($path) {
    # Anything that is not our proxy (version info names NPClientBridge) is the genuine DLL.
    (Test-Path $path) -and ("$((Get-Item $path).VersionInfo.CompanyName)" -notlike '*NPClientBridge*')
}

try {
    if (-not (Test-Path $TrackIRDir)) { throw "TrackIR5 folder not found: $TrackIRDir" }

    if ($Uninstall) {
        if (-not (Test-Path $Real)) { throw "Nothing to uninstall: $Real not found." }
        if (Test-Path $Proxy) { Remove-Item $Proxy -Force }
        Move-Item $Real $Proxy
        Write-Host "Restored the original NaturalPoint NPClient64.dll."
    }
    else {
        if (-not (Test-Path $Built)) { throw "Build output missing: $Built (run build.cmd first)." }

        # Keep the genuine DLL as NPClient64_NP.dll. If a TrackIR update put a
        # fresh genuine DLL back, it replaces the old backup.
        if (Is-NaturalPoint $Proxy) {
            Move-Item $Proxy $Real -Force
            Write-Host "Backed up the original DLL as NPClient64_NP.dll."
        }
        if (-not (Is-NaturalPoint $Real)) { throw "Genuine DLL not found at $Real. Reinstall TrackIR5, then run this again." }

        Copy-Item $Built $Proxy -Force
        Write-Host "Installed the NPClientBridge proxy as NPClient64.dll."

        # Config + log folder, writable by the (non-admin) sim process.
        New-Item -ItemType Directory -Force -Path $ConfigDir | Out-Null
        & icacls $ConfigDir /grant '*S-1-5-32-545:(OI)(CI)M' /T | Out-Null
        $ini = Join-Path $ConfigDir 'NPClientBridge.ini'
        if (-not (Test-Path $ini)) { Copy-Item $ConfigSrc $ini }
        Write-Host "Config and log folder: $ConfigDir"
    }
    $code = 0
}
catch {
    Write-Host "FAILED: $($_.Exception.Message)" -ForegroundColor Red
    Write-Host "If a game or the sim is running, close it and try again."
    $code = 1
}
Read-Host "Press Enter to close"
exit $code
