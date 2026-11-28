param([Parameter(Mandatory=$true)][ValidatePattern('^[D-Zd-z]$')][string]$DriveLetter)
$ErrorActionPreference = 'Stop'
$DriveLetter = $DriveLetter.ToUpperInvariant()
$partition = @(Get-Partition -DriveLetter $DriveLetter)
if ($partition.Count -ne 1) { throw 'Expected exactly one partition for this drive letter.' }
$disk = Get-Disk -Number $partition[0].DiskNumber
$volume = Get-Volume -DriveLetter $DriveLetter
if ($disk.BusType -ne 'USB' -or $disk.IsBoot -or $disk.IsSystem -or $partition[0].IsBoot -or $partition[0].IsSystem) {
    throw 'Refusing target: must be a USB disk, not a Windows boot/system disk.'
}
if ($volume.FileSystem -ne 'FAT32') {
    throw 'USB must already have a FAT32 volume. This script does not format or repartition disks.'
}
$source = Join-Path $PSScriptRoot 'usb\EFI\BOOT\BOOTX64.EFI'
if (!(Test-Path -LiteralPath $source -PathType Leaf)) { throw 'Missing built EFI file. Run build.ps1 first.' }
$target = Join-Path ($DriveLetter + ':\') 'EFI\BOOT\BOOTX64.EFI'
$hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $source).Hash
if (Test-Path -LiteralPath $target) {
    if ((Get-FileHash -Algorithm SHA256 -LiteralPath $target).Hash -ne $hash) {
        throw 'Existing USB BOOTX64.EFI differs. Refusing to overwrite another bootloader; use a dedicated USB.'
    }
} else {
    New-Item -ItemType Directory -Force (Split-Path $target) | Out-Null
    Copy-Item -LiteralPath $source -Destination $target
}
if ((Get-FileHash -Algorithm SHA256 -LiteralPath $target).Hash -ne $hash) { throw 'USB verification failed.' }
Write-Host "Verified $target on USB disk $($disk.Number): $($disk.FriendlyName)"
Write-Host "SHA256: $hash"
Write-Host 'Eject USB, restart, press F12 (or Enter then F12), and choose the UEFI USB entry.'
Write-Host 'BOOT PASS proves EFI startup. Press T for the SVM test. Q returns to firmware.'
