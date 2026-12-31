# Builds HDRI Orb and, when Inno Setup 6 is available, its installer (dist\).
#   .\build.ps1            build everything
#   .\build.ps1 -Iscc PATH use a specific ISCC.exe
param([string]$Iscc)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = if (Test-Path $vswhere) {
    & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
}
if (-not $vs) { throw 'Visual Studio 2019 or later (or its Build Tools) with the C++ workload is required.' }

$cmake = "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin"
$cmd = @"
@echo off
call "$vs\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
set "PATH=%PATH%;$cmake"
cmake -S "$root" -B "$root\build" -A x64 || exit /b 1
cmake --build "$root\build" --config Release --parallel --target HdriOrb HdriOrbShell -- /nologo /v:minimal || exit /b 1
"@
New-Item -ItemType Directory -Force "$root\build" | Out-Null
$bat = "$root\build\_build.cmd"
Set-Content $bat $cmd -Encoding ascii
& cmd.exe /c "`"$bat`""
if ($LASTEXITCODE) { throw "Build failed ($LASTEXITCODE)" }

# Third-party notices are assembled from the exact sources that were compiled in.
$deps = "$root\build\_deps"
$notices = foreach ($d in @('OpenEXR', 'openexr-src\LICENSE.md'), @('Imath', 'imath-src\LICENSE.md'), @('libdeflate', 'deflate-src\COPYING')) {
    "==== $($d[0]) ====", '', [IO.File]::ReadAllText("$deps\$($d[1])").Trim(), ''
}
[IO.File]::WriteAllText("$root\build\THIRD-PARTY-NOTICES.txt", (("HDRI Orb includes the following open source components.", '') + $notices) -join "`r`n")

if (-not $Iscc) {
    $Iscc = @("${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe", "$env:ProgramFiles\Inno Setup 6\ISCC.exe",
              "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $Iscc) {
    Write-Warning 'Inno Setup 6 not found: skipping the installer (winget install JRSoftware.InnoSetup).'
    return
}
$version = [regex]::Match([IO.File]::ReadAllText("$root\CMakeLists.txt"), 'project\(HdriOrb VERSION ([\d.]+)').Groups[1].Value
& $Iscc /Qp "/DAppVersion=$version" "$root\installer\HdriOrb.iss"
if ($LASTEXITCODE) { throw "Installer failed ($LASTEXITCODE)" }
Get-ChildItem "$root\dist\*$version*.exe" | ForEach-Object {
    "{0}  SHA256 {1}" -f $_.Name, (Get-FileHash $_.FullName -Algorithm SHA256).Hash
}
