#Requires -Version 7.0
param([switch]$SourceArchive)
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    $version = (Select-String '^AppVersion=(.+)$' setup.iss).Matches[0].Groups[1].Value
    $name = "TaskViewX-$version"
    if ($SourceArchive) {
        $changes = git status --porcelain --untracked-files=normal
        if ($LASTEXITCODE -or $changes) { throw 'SourceArchive requires a clean Git checkout.' }
    }
    $vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $crt = Get-ChildItem "$vs/VC/Redist/MSVC/*/x64/Microsoft.VC*.CRT" -Directory | Sort-Object FullName | Select-Object -Last 1
    if (!$crt) { throw 'Visual C++ x64 redistributable files missing' }
    $iscc = "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe"
    if (!(Test-Path $iscc)) { $iscc=(Get-Command ISCC.exe).Source }
    New-Item -ItemType Directory -Force build/crt,dist | Out-Null
    if (!(Test-Path build/generated/winrt/Microsoft.UI.Xaml.h)) { & ./project.ps1 }
    cmake -S . -B build -A x64
    if ($LASTEXITCODE) { throw 'CMake configuration failed' }
    cmake --build build --config Release --parallel 3
    if ($LASTEXITCODE) { throw 'Release compilation failed' }
    ctest --test-dir build -C Release --output-on-failure
    if ($LASTEXITCODE) { throw 'Test failure' }
    Copy-Item "$($crt.FullName)/*.dll" build/crt -Force
    & $iscc /Q setup.iss
    if ($LASTEXITCODE) { throw 'Installer build failed' }
    $files = @("dist/$name-preview-x64.exe")
    if ($SourceArchive) {
        $zip = "dist/$name-source.zip"
        git archive --format=zip "--prefix=$name/" "--output=$zip" HEAD
        if ($LASTEXITCODE) { throw 'Source archive failed' }
        $files += $zip
    }
    Get-FileHash $files -Algorithm SHA256 | ForEach-Object {
        "$($_.Hash.ToLowerInvariant())  $(Split-Path $_.Path -Leaf)"
    } | Set-Content "dist/SHA256-$version.txt" -Encoding ascii
    Get-Content "dist/SHA256-$version.txt"
} finally { Pop-Location }
