[CmdletBinding()]
param(
    [string]$InstallPath = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools",
    [string]$BootstrapperUrl = "https://aka.ms/vs/17/release/vs_BuildTools.exe",
    [switch]$SkipDownload
)

$ErrorActionPreference = "Stop"

function Test-IsAdministrator {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = New-Object Security.Principal.WindowsPrincipal($identity)
    return $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

if (-not (Test-IsAdministrator)) {
    throw "Execute este script em um PowerShell elevado (Run as Administrator)."
}

$bootstrapperPath = Join-Path $env:TEMP "vs_BuildTools.exe"

if (-not $SkipDownload) {
    Write-Host "Downloading Visual Studio Build Tools bootstrapper..."
    Invoke-WebRequest -Uri $BootstrapperUrl -OutFile $bootstrapperPath
} elseif (-not (Test-Path -LiteralPath $bootstrapperPath)) {
    throw "SkipDownload foi usado, mas o bootstrapper nao existe em $bootstrapperPath"
}

$arguments = @(
    "--quiet"
    "--wait"
    "--norestart"
    "--nocache"
    "--installPath", $InstallPath
    "--add", "Microsoft.VisualStudio.Workload.VCTools"
    "--add", "Microsoft.VisualStudio.Component.Windows10SDK.19041"
    "--includeRecommended"
)

Write-Host "Installing Microsoft C++ Build Tools and Windows SDK..."
$process = Start-Process -FilePath $bootstrapperPath -ArgumentList $arguments -Wait -PassThru

if (($process.ExitCode -ne 0) -and ($process.ExitCode -ne 3010)) {
    throw "Build Tools installer failed with exit code $($process.ExitCode)."
}

$vsDevCmd = Join-Path $InstallPath "Common7\Tools\VsDevCmd.bat"

Write-Host ""
Write-Host "Installation finished."
if ($process.ExitCode -eq 3010) {
    Write-Host "A reboot is recommended before building because the installer requested it."
}
Write-Host "Next steps:"
Write-Host "1. Open a Developer Command Prompt with:"
Write-Host "   cmd /k `"$vsDevCmd`""
Write-Host "2. Change to the project directory:"
Write-Host "   cd /d <path-to-ruawds>"
Write-Host "3. Build the project:"
Write-Host "   nmake /f Makefile"
