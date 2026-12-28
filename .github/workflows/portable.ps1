$ErrorActionPreference = 'Stop'
foreach ($component in 'client', 'server') {
    $bundle = Get-ChildItem build/installer -File -Recurse -Filter "mumble_${component}-*-x64.exe"
    if (!$bundle) { throw "Missing $component installer" }
}

$dest = New-Item -ItemType Directory -Path build/portable
foreach ($file in 'mumble.exe', 'speexdsp.dll', 'rnnoise.dll', 'mumble-g15-helper.exe', 'licenses') {
    Copy-Item "build/$file" $dest.FullName -Recurse
}
Copy-Item LICENSE $dest.FullName
$plugins = New-Item -ItemType Directory -Path "$dest/plugins"
Copy-Item 'build/plugins/*.dll' $plugins.FullName

# Use the redistributable CRT files from Visual Studio for this static-md build.
$vswhere = "${env:ProgramFiles(x86)}/Microsoft Visual Studio/Installer/vswhere.exe"
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'MSVC installation missing' }
$crt = Get-ChildItem "$vs/VC/Redist/MSVC/*/x64/Microsoft.VC*.CRT" -Directory |
    Sort-Object { [version]$_.Parent.Parent.Name } -Descending | Select-Object -First 1
if (!$crt) { throw 'MSVC redistributable DLLs missing' }
Copy-Item "$($crt.FullName)/*.dll" $dest.FullName

# Create user data on first run only. Extracting an update must preserve it.
@'
@echo off
cd /d "%~dp0" || exit /b 1
if not exist data mkdir data
if not exist data exit /b 1
if not exist data\mumble_settings.json echo {}>data\mumble_settings.json
if not exist data\mumble.sqlite type nul >data\mumble.sqlite
if not exist data\mumble.sqlite exit /b 1
start "" "%~dp0mumble.exe" --config "%~dp0data\mumble_settings.json" --default-certificate-dir "%~dp0data"
'@ | Set-Content "$dest/Start MumblePlus.cmd" -Encoding ascii

# Launch from the staged folder without developer tools or build DLLs on PATH.
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
$process = Start-Process "$dest/mumble.exe" -WorkingDirectory $dest.FullName -ArgumentList '--check-video' -PassThru
if (!$process.WaitForExit(30000)) {
    $process.Kill()
    throw 'Portable client startup timed out'
}
if ($process.ExitCode -ne 0) { throw "Portable startup failed ($($process.ExitCode))" }
