<#
.SYNOPSIS
  Windows Tri-Boot Isolated Build & High-Speed Flash Script for Seeed reTerminal Sticky (32MB DIO/80MHz).
.DESCRIPTION
  Compiles ota_0 (PlatformIO Arduino), ota_1 (ESPHome IDF), and ota_2 (CrossPoint hybrid Arduino+IDF)
  using short isolated toolchain directories (default D:\stk\{pio0,pio1,pio2,idf}) to avoid Windows
  260-char MAX_PATH failures and ota_0/ota_2 framework conflicts.
.EXAMPLE
  .\scripts\build_and_flash.ps1 -Slot all
  .\scripts\build_and_flash.ps1 -Slot all -Flash
  .\scripts\build_and_flash.ps1 -Slot 0 -Flash -Port COM5
  .\scripts\build_and_flash.ps1 -FlashOnly -Slot all -Port COM5
  .\scripts\build_and_flash.ps1 -Slot 1 -FlashOnly -Wifi 192.168.1.50
#>
[CmdletBinding()]
param(
  [string]$Slot = "all",
  [switch]$Flash,
  [switch]$FlashOnly,
  [switch]$VerifyOnly,
  [string]$Port = "",
  [int]$Baud = 2000000,
  [switch]$Boot,
  [switch]$AppOnly,
  [string]$Wifi = "",
  [int]$Jobs = 8,
  [switch]$AllowPlaceholderSecrets
)

$ErrorActionPreference = "Stop"

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$Root = if ($env:STICKY_HOME_DIR) { $env:STICKY_HOME_DIR } else { (Resolve-Path (Join-Path $ScriptDir "..")).Path }
$CrossPointDir = if ($env:STICKY_CROSSPOINT_DIR) { $env:STICKY_CROSSPOINT_DIR } else { Join-Path $Root "repos\crosspoint-reader" }

$PioExe = Join-Path $Root ".pio-venv\Scripts\pio.exe"
$PyExe = Join-Path $Root ".venv\Scripts\python.exe"
$EspHomeExe = Join-Path $Root ".venv\Scripts\esphome.exe"
$EspToolExe = Join-Path $Root ".venv\Scripts\esptool.exe"

$PioDirOta0 = if ($env:STICKY_OTA0_PIO_DIR) { $env:STICKY_OTA0_PIO_DIR } else { "D:\stk\pio0" }
$PioDirOta1 = if ($env:STICKY_OTA1_PIO_DIR) { $env:STICKY_OTA1_PIO_DIR } else { "D:\stk\pio1" }
$PioDirOta2 = if ($env:STICKY_OTA2_PIO_DIR) { $env:STICKY_OTA2_PIO_DIR } else { "D:\stk\pio2" }
$IdfDirOta1 = if ($env:STICKY_ESPHOME_IDF_DIR) { $env:STICKY_ESPHOME_IDF_DIR } else { "D:\stk\idf" }

function Test-WantsSlot([string]$Target) {
  return ($Slot -eq "all") -or (("," + $Slot + ",") -like "*,$Target,*")
}

function Import-EnvBuildFlags {
  $envFile = Join-Path $Root "pi_services\.env"
  if (-not (Test-Path $envFile)) { return "" }
  $flags = if ($env:PLATFORMIO_BUILD_FLAGS) { $env:PLATFORMIO_BUILD_FLAGS } else { "" }
  foreach ($rawLine in Get-Content $envFile -Encoding UTF8) {
    $line = $rawLine.Trim()
    if ([string]::IsNullOrWhiteSpace($line) -or $line.StartsWith("#") -or ($line -notmatch "^([^=]+)=(.*)$")) { continue }
    $key = $Matches[1].Trim()
    $val = $Matches[2].Trim()
    if (($val.StartsWith('"') -and $val.EndsWith('"')) -or ($val.StartsWith("'") -and $val.EndsWith("'"))) {
      if ($val.Length -ge 2) { $val = $val.Substring(1, $val.Length - 2) }
    }
    if ([string]::IsNullOrEmpty($val) -or $val.Contains('${')) { continue }
    switch ($key) {
      { $_ -in @("STICKY_POWER_PROFILE", "STICKY_AP_SSID", "STICKY_AP_PASSWORD") } {
        $esc = $val.Replace('\', '\\').Replace('"', '\"')
        $flags += " -D$key=\`"$esc\`""
      }
      "STICKY_AP_HIDDEN" {
        $b = if ($val -in @("1", "true", "True")) { "1" } else { "0" }
        $flags += " -DSTICKY_AP_HIDDEN=$b"
      }
      "STICKY_VAD_AUTO_STOP" {
        $b = if ($val -in @("1", "true", "True")) { "1" } else { "0" }
        $flags += " -DSTICKY_VAD_AUTO_STOP=$b"
      }
      { $_ -in @("STICKY_LAT", "STICKY_LON") } {
        if ($val -match "^-?[0-9]+(\.[0-9]+)?$") {
          $flags += " -D$key=${val}f"
        }
      }
    }
  }
  return $flags.Trim()
}

function Sync-Ota2Overlay {
  $customDir = Join-Path $Root "firmware\ota_2_crosspoint_custom"
  if (-not (Test-Path $CrossPointDir)) {
    throw "Missing CrossPoint directory: $CrossPointDir"
  }
  Copy-Item (Join-Path $customDir "platformio.local.ini") (Join-Path $CrossPointDir "platformio.local.ini") -Force
  Copy-Item (Join-Path $customDir "StickySystemMenuActivity.h") (Join-Path $CrossPointDir "src\activities\util\StickySystemMenuActivity.h") -Force
  Copy-Item (Join-Path $customDir "StickySystemMenuActivity.cpp") (Join-Path $CrossPointDir "src\activities\util\StickySystemMenuActivity.cpp") -Force
  Copy-Item (Join-Path $customDir "StickyVoiceNote.h") (Join-Path $CrossPointDir "src\util\StickyVoiceNote.h") -Force
  Copy-Item (Join-Path $customDir "StickyVoiceNote.cpp") (Join-Path $CrossPointDir "src\util\StickyVoiceNote.cpp") -Force
  Copy-Item (Join-Path $customDir "traditional-chinese.yaml") (Join-Path $CrossPointDir "lib\I18n\translations\traditional-chinese.yaml") -Force
}

function Assert-RealSecretsForFlash {
  if ($AllowPlaceholderSecrets) { return }
  $warnings = @()
  if (Test-WantsSlot "1") {
    $secYaml = Join-Path $Root "firmware\ota_1_voice\secrets.yaml"
    if (-not (Test-Path $secYaml)) {
      $warnings += "Missing $secYaml"
    } else {
      $txt = Get-Content $secYaml -Raw -Encoding UTF8
      if ($txt -match "YOUR_24G_WIFI_SSID|CHANGE_ME_OTA_PASSWORD|UkVQTEFDRV9CRUZPUkVfRkxBU0hfVEVTVF9LRVlfMzI=|GENERATE_32_BYTE") {
        $warnings += "firmware\ota_1_voice\secrets.yaml still contains placeholder Wi-Fi / HA key values!"
      }
    }
  }
  if ((Test-WantsSlot "0") -or (Test-WantsSlot "2")) {
    $wifiH = Join-Path $Root "firmware\ota_2_config\sticky_wifi_secrets.h"
    if (-not (Test-Path $wifiH)) {
      $warnings += "Missing $wifiH"
    } else {
      $txt = Get-Content $wifiH -Raw -Encoding UTF8
      if ($txt -match '#define\s+STICKY_WIFI_SSID_1\s+""') {
        Write-Warning "firmware\ota_2_config\sticky_wifi_secrets.h has empty STICKY_WIFI_SSID_1 (offline / BLE-only mode)."
      }
    }
  }
  if ($warnings.Count -gt 0) {
    Write-Host ""
    Write-Host "[BLOCKED] Placeholder credentials detected before flashing:" -ForegroundColor Red
    foreach ($w in $warnings) { Write-Host "  - $w" -ForegroundColor Yellow }
    Write-Host "Fill real credentials first (then recompile without -FlashOnly), or pass -AllowPlaceholderSecrets to override." -ForegroundColor Yellow
    exit 2
  }
}

function Find-StickyComPort {
  if (-not [string]::IsNullOrWhiteSpace($Port)) { return $Port }
  $pnp = Get-CimInstance Win32_PnPEntity -ErrorAction SilentlyContinue | Where-Object {
    $_.Name -match '\(COM\d+\)' -and ($_.PNPDeviceID -match 'VID_1A86&PID_55D3' -or $_.Name -match 'CH343|USB-Enhanced-SERIAL')
  } | Select-Object -First 1
  if ($pnp -and ($pnp.Name -match '\((COM\d+)\)')) {
    Write-Host "[AUTO-PORT] Detected reTerminal Sticky CH343P on $($Matches[1]) ($($pnp.Name))" -ForegroundColor Cyan
    return $Matches[1]
  }
  $allCom = Get-CimInstance Win32_PnPEntity -ErrorAction SilentlyContinue | Where-Object { $_.Name -match '\(COM\d+\)' }
  if ($allCom) {
    Write-Host "Available COM ports:" -ForegroundColor Yellow
    $allCom | ForEach-Object { Write-Host "  - $($_.Name)" }
  }
  throw "Could not auto-detect CH343P (1A86:55D3). Plug in reTerminal Sticky via USB-C or specify -Port COMx."
}

function Assert-BinSize([string]$Path, [long]$MaxBytes, [string]$Label) {
  if (-not (Test-Path $Path)) { throw "Missing binary for ${Label}: $Path" }
  $sz = (Get-Item $Path).Length
  $pct = ($sz * 100.0) / $MaxBytes
  if ($sz -gt $MaxBytes) {
    throw "$Label exceeds partition limit: $sz > $MaxBytes bytes"
  }
  Write-Host ("[OK] {0}: {1:N0} / {2:N0} bytes ({3:F1}%)" -f $Label, $sz, $MaxBytes, $pct) -ForegroundColor Green
}

# --- 1. Compile Phase ---
if (-not ($FlashOnly -or $VerifyOnly)) {
  $envFlags = Import-EnvBuildFlags
  if ($envFlags) {
    $env:PLATFORMIO_BUILD_FLAGS = $envFlags
    Write-Host "[ENV] Injected PLATFORMIO_BUILD_FLAGS from pi_services\.env"
  }

  if (Test-WantsSlot "0") {
    New-Item -ItemType Directory -Force -Path $PioDirOta0 | Out-Null
    Write-Host "`n=== [BUILD] ota_0 (BLE Board + USB Display, CORE_DIR=$PioDirOta0) ===" -ForegroundColor Cyan
    $env:PLATFORMIO_CORE_DIR = $PioDirOta0
    & $PioExe run -d (Join-Path $Root "firmware\ota_0_ble_board") -e sticky -j $Jobs
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
  }

  if (Test-WantsSlot "2") {
    New-Item -ItemType Directory -Force -Path $PioDirOta2 | Out-Null
    Sync-Ota2Overlay
    Write-Host "`n=== [BUILD] ota_2 (CrossPoint + Voice Notes, CORE_DIR=$PioDirOta2) ===" -ForegroundColor Cyan
    $env:PLATFORMIO_CORE_DIR = $PioDirOta2
    & $PioExe run -d $CrossPointDir -e sticky -j $Jobs
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
  }

  if (Test-WantsSlot "1") {
    New-Item -ItemType Directory -Force -Path $PioDirOta1, $IdfDirOta1 | Out-Null
    Write-Host "`n=== [BUILD] ota_1 (ESPHome Voice + Home Control, IDF=$IdfDirOta1) ===" -ForegroundColor Cyan
    $env:ESPHOME_ESP_IDF_PREFIX = $IdfDirOta1
    $env:PLATFORMIO_CORE_DIR = $PioDirOta1
    & $EspHomeExe compile (Join-Path $Root "firmware\ota_1_voice\ota_1_voice.yaml")
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
  }
}

# --- 2. Verify Built Binaries ---
$Bootloader = Join-Path $Root "firmware\ota_1_voice\.esphome\build\reterminal-sticky\build\bootloader\bootloader.bin"
if (-not (Test-Path $Bootloader)) {
  $altBoot = Join-Path $Root "firmware\ota_0_ble_board\.pio\build\sticky\bootloader.bin"
  if (Test-Path $altBoot) { $Bootloader = $altBoot }
}
$Partitions = Join-Path $Root "firmware\partitions.bin"
$OtaData = Join-Path $Root "firmware\otadata_ota0.bin"
if (-not (Test-Path $OtaData)) {
  & $PyExe (Join-Path $ScriptDir "gen_otadata.py")
}
$Ota0Bin = Join-Path $Root "firmware\ota_0_ble_board\.pio\build\sticky\firmware.bin"
$Ota1Bin = Join-Path $Root "firmware\ota_1_voice\.esphome\build\reterminal-sticky\build\reterminal-sticky.bin"
$Ota2Bin = Join-Path $CrossPointDir ".pio\build\sticky\firmware.bin"

Write-Host "`n=== [VERIFY] Partition Size Limits & Bootloader Header ===" -ForegroundColor Cyan
$WithBoot = if ($Boot) { $true } elseif ($AppOnly) { $false } else { $Slot -eq "all" }

$FlashArgs = @()
if ($WithBoot) {
  foreach ($f in @($Bootloader, $Partitions, $OtaData)) {
    if (-not (Test-Path $f)) { throw "Missing boot artifact: $f" }
  }
  $hdr = [System.IO.File]::ReadAllBytes($Bootloader)
  if ($hdr.Length -lt 4 -or $hdr[0] -ne 0xE9 -or $hdr[2] -ne 0x02) {
    throw ("Bootloader {0} is NOT DIO mode (magic=0x{1:X2}, spi_mode=0x{2:X2})!" -f $Bootloader, $hdr[0], $hdr[2])
  }
  Write-Host ("[OK] Bootloader DIO (0x02): {0:N0} bytes" -f $hdr.Length) -ForegroundColor Green
  $FlashArgs += @("0x0", $Bootloader, "0x8000", $Partitions, "0xf000", $OtaData)
}

if (Test-WantsSlot "0") {
  Assert-BinSize $Ota0Bin 0x400000 "ota_0 (4.00MB @ 0x020000)"
  $FlashArgs += @("0x20000", $Ota0Bin)
}
if (Test-WantsSlot "1") {
  Assert-BinSize $Ota1Bin 0x4D0000 "ota_1 (4.81MB @ 0x420000)"
  $FlashArgs += @("0x420000", $Ota1Bin)
}
if (Test-WantsSlot "2") {
  Assert-BinSize $Ota2Bin 0x700000 "ota_2 (7.00MB @ 0x8F0000)"
  $FlashArgs += @("0x8f0000", $Ota2Bin)
}

# --- 3. Flash Phase (Optional) ---
if ($VerifyOnly -or (-not ($Flash -or $FlashOnly))) {
  Write-Host "`nBuild & verification complete (no -Flash flag given)." -ForegroundColor Green
  exit 0
}

Assert-RealSecretsForFlash

if (-not [string]::IsNullOrWhiteSpace($Wifi)) {
  if ($Slot -ne "1") { throw "-Wifi OTA only supports -Slot 1 (ota_1 ESPHome)." }
  Write-Host "[OTA-WIFI] Uploading ota_1 to $Wifi..." -ForegroundColor Cyan
  & $EspHomeExe upload (Join-Path $Root "firmware\ota_1_voice\ota_1_voice.yaml") --device $Wifi
  exit $LASTEXITCODE
}

$TargetPort = Find-StickyComPort
Write-Host "`n=== [FLASH] Port=$TargetPort Slots=$Slot Boot=$WithBoot Baud=$Baud ===" -ForegroundColor Cyan

function Invoke-EspFlash([int]$UseBaud) {
  & $EspToolExe --chip esp32s3 --port $TargetPort --baud $UseBaud --before default-reset --after hard-reset `
    write-flash -z --flash-mode dio --flash-freq 80m --flash-size 32MB @FlashArgs | Out-Host
  return $LASTEXITCODE
}

$rc = Invoke-EspFlash $Baud
if ($rc -ne 0 -and $Baud -ne 921600) {
  Write-Warning "Flash at $Baud baud failed (exit=$rc); retrying cleanly at 921600..."
  $rc = Invoke-EspFlash 921600
}
if ($rc -ne 0) { exit $rc }
Write-Host "`n=== [FLASH COMPLETE] reTerminal Sticky flashed successfully! ===" -ForegroundColor Green
