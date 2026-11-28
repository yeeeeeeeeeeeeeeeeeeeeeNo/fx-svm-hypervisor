$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (!(Test-Path -LiteralPath $vswhere)) { throw 'Visual Studio C++ build tools required.' }
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'MSVC x64 tools not installed.' }
$toolset = Get-ChildItem -LiteralPath (Join-Path $vs 'VC\Tools\MSVC') -Directory | Sort-Object Name -Descending | Select-Object -First 1
$bin = Join-Path $toolset.FullName 'bin\Hostx64\x64'
$inc = Join-Path $toolset.FullName 'include'
$obj = Join-Path $root 'build'
$efi = Join-Path $root 'usb\EFI\BOOT\BOOTX64.EFI'
New-Item -ItemType Directory -Force $obj,(Split-Path $efi) | Out-Null
foreach ($name in @('main','svm')) {
    & "$bin\cl.exe" /nologo /c /W4 /WX /GS- /Gs99999999 /Zl /O1 /Oi- /std:c11 /utf-8 "/I$inc" "/I$root\src" "/Fo$obj\$name.obj" "$root\src\$name.c"
    if ($LASTEXITCODE -ne 0) { throw "C compilation failed: $name" }
}
& "$bin\ml64.exe" /nologo /c "/Fo$obj\entry.obj" "$root\src\entry.asm"
if ($LASTEXITCODE -ne 0) { throw 'Assembly failed.' }
& "$bin\link.exe" /nologo /WX "/OUT:$efi" /SUBSYSTEM:EFI_APPLICATION /ENTRY:efi_main /NODEFAULTLIB /MACHINE:X64 /DYNAMICBASE:NO /FIXED:NO "/MAP:$obj\boot.map" "$obj\main.obj" "$obj\svm.obj" "$obj\entry.obj"
if ($LASTEXITCODE -ne 0) { throw 'EFI link failed.' }
& "$bin\dumpbin.exe" /headers $efi | Out-File -Encoding utf8 "$obj\pe-headers.txt"
Get-FileHash -Algorithm SHA256 -LiteralPath $efi | Format-List
Write-Host "Built $efi"

# Build Windows userland companion utility (fx_ctl.exe)
$vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
if (!(Test-Path -LiteralPath $vcvars)) { throw 'vcvars64.bat not found.' }
$ctlExe = Join-Path $obj 'fx_ctl.exe'
$ctlObj = Join-Path $obj 'fx_ctl.obj'
$spoofExe = Join-Path $obj 'fx_spoofer.exe'
$spoofObj = Join-Path $obj 'fx_spoofer.obj'
$cmd = "`"$vcvars`" >nul && cl.exe /nologo /W4 /WX /O2 `"$root\tools\fx_ctl.c`" `"$obj\entry.obj`" /Fo`"$ctlObj`" /Fe:`"$ctlExe`" /link advapi32.lib && cl.exe /nologo /W4 /WX /O2 `"$root\tools\fx_spoofer.c`" `"$obj\entry.obj`" /Fo`"$spoofObj`" /Fe:`"$spoofExe`" /link advapi32.lib"
cmd.exe /c $cmd
if ($LASTEXITCODE -ne 0) { throw 'Companion CLI compilation failed.' }
Write-Host "Built $ctlExe"
Write-Host "Built $spoofExe"
