<#
.SYNOPSIS
  Read-only link quality report for ant_ui (laptop <-> vehicle <-> Wi-Fi AP).

.DESCRIPTION
  Runs the same measurements used for field diagnosis:
    - 32B and 1400B ping to the vehicle at 1 s interval
    - 32B ping to the AP at 1 s interval
    - 32B ping to the vehicle at 100 ms interval (keeps the radio busy)
    - Wi-Fi interface / nearby BSSIDs
    - AC/DC wireless power saving setting
    - Intel adapter advanced properties (MIMO power save / U-APSD)
    - TCP 9100 gateway reachability

  It does NOT change any setting. Everything is printed and written to a
  report file, so the result can be attached to a field ticket.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File .\link_check.ps1
  powershell -ExecutionPolicy Bypass -File .\link_check.ps1 -Target 192.168.1.185 -Ap 192.168.1.1
#>
[CmdletBinding()]
param(
  [string]$Target = '192.168.1.185',
  [string]$Ap = '192.168.1.1',
  [int]$Count = 50,
  [string]$OutFile = 'link_report.txt'
)

$ErrorActionPreference = 'Continue'
$lines = New-Object 'System.Collections.Generic.List[string]'

function Add-Line([string]$Text) {
  Write-Output $Text
  [void]$lines.Add($Text)
}

function Measure-Ping([string]$HostName, [int]$SampleCount, [int]$PayloadBytes, [int]$IntervalMs) {
  $ping = New-Object System.Net.NetworkInformation.Ping
  $rtts = New-Object 'System.Collections.Generic.List[double]'
  $lost = 0
  $timeout = [Math]::Max(800, $IntervalMs + 800)
  $buffer = New-Object byte[] $PayloadBytes

  for ($i = 0; $i -lt $SampleCount; $i++) {
    try {
      $reply = $ping.Send($HostName, $timeout, $buffer)
      if ($null -ne $reply -and $reply.Status -eq [System.Net.NetworkInformation.IPStatus]::Success) {
        [void]$rtts.Add([double]$reply.RoundtripTime)
      }
      else {
        $lost++
      }
    }
    catch {
      $lost++
    }
    if ($IntervalMs -gt 0 -and $i -lt ($SampleCount - 1)) {
      Start-Sleep -Milliseconds $IntervalMs
    }
  }

  $result = [ordered]@{
    Host = $HostName
    Payload = $PayloadBytes
    IntervalMs = $IntervalMs
    Sent = $SampleCount
    Lost = $lost
    Min = $null
    Avg = $null
    P95 = $null
    Max = $null
  }

  if ($rtts.Count -gt 0) {
    $sorted = @($rtts | Sort-Object)
    $sum = 0.0
    foreach ($value in $rtts) { $sum += $value }
    $result.Min = [int]$sorted[0]
    $result.Max = [int]$sorted[$sorted.Count - 1]
    $result.Avg = [Math]::Round($sum / $rtts.Count, 1)
    $index = [int][Math]::Floor(($sorted.Count - 1) * 0.95)
    $result.P95 = [int]$sorted[$index]
  }

  return [pscustomobject]$result
}

function Format-Ping($Result) {
  if ($null -eq $Result.Avg) {
    return ('{0,-16} payload={1,4}B interval={2,4}ms sent={3,3} lost={4,3}  NO REPLY' -f `
      $Result.Host, $Result.Payload, $Result.IntervalMs, $Result.Sent, $Result.Lost)
  }
  return ('{0,-16} payload={1,4}B interval={2,4}ms sent={3,3} lost={4,3}  min={5,4} avg={6,6} p95={7,4} max={8,4} ms' -f `
    $Result.Host, $Result.Payload, $Result.IntervalMs, $Result.Sent, $Result.Lost, `
    $Result.Min, $Result.Avg, $Result.P95, $Result.Max)
}

Add-Line ('=== ant_ui link report ({0}) ===' -f (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'))
Add-Line ('Target={0}  AP={1}  Count={2}' -f $Target, $Ap, $Count)
Add-Line ''

Add-Line '=== Wi-Fi interface ==='
$wifi = @(netsh wlan show interfaces 2>&1)
foreach ($line in $wifi) { Add-Line $line }
Add-Line ''

Add-Line '=== Nearby BSSIDs (channel / band / signal) ==='
$networks = @(netsh wlan show networks mode=bssid 2>&1)
$interesting = @($networks | Where-Object { $_ -match 'SSID|BSSID|Signal|Channel|Band|Radio type' })
if ($interesting.Count -gt 0) {
  foreach ($line in ($interesting | Select-Object -First 60)) { Add-Line $line }
}
else {
  Add-Line '(no BSSID details; adapter may be disconnected)'
}
Add-Line ''

Add-Line '=== Wireless power saving (AC / DC) ==='
$power = @(powercfg /query SCHEME_CURRENT 19cbb8fa-5279-450e-9fac-8a3d5fedd0c1 12bbebe6-58d6-4636-95bb-3217ef867c1a 2>&1)
foreach ($line in ($power | Select-Object -First 20)) { Add-Line $line }
Add-Line ''

Add-Line '=== Battery / AC state ==='
$battery = Get-CimInstance -ClassName BatteryStatus -Namespace root\wmi -ErrorAction SilentlyContinue | Select-Object -First 1
if ($null -ne $battery) {
  Add-Line ('PowerOnline={0}  Charging={1}  DischargeRate={2}' -f `
    $battery.PowerOnline, $battery.Charging, $battery.DischargeRate)
}
else {
  Add-Line '(battery status unavailable)'
}
Add-Line ''

Add-Line '=== Adapter advanced properties ==='
try {
  $props = @(Get-NetAdapterAdvancedProperty -Name 'WLAN' -ErrorAction Stop |
    Where-Object { $_.RegistryKeyword -in @('MIMOPowerSaveMode', 'uAPSDSupport', 'RoamAggressiveness', '*PacketCoalescing', 'ChannelWidth24', 'ChannelWidth52') })
  foreach ($prop in $props) {
    Add-Line ('{0} = {1} ({2})' -f $prop.DisplayName, $prop.DisplayValue, $prop.RegistryKeyword)
  }
}
catch {
  Add-Line ('Get-NetAdapterAdvancedProperty failed: {0}' -f $_.Exception.Message)
}
Add-Line ''

Add-Line '=== Gateway TCP 9100 ==='
try {
  $tcpOk = Test-NetConnection -ComputerName $Target -Port 9100 -InformationLevel Quiet -WarningAction SilentlyContinue
  Add-Line ('TCP 9100 reachable = {0}' -f $tcpOk)
}
catch {
  Add-Line ('TCP 9100 check failed: {0}' -f $_.Exception.Message)
}
Add-Line ''

Add-Line '=== Ping measurements ==='
$vehicle1s = Measure-Ping $Target $Count 32 1000
Add-Line (Format-Ping $vehicle1s)
$vehicleBig = Measure-Ping $Target $Count 1400 1000
Add-Line (Format-Ping $vehicleBig)
$ap1s = $null
if (-not [string]::IsNullOrWhiteSpace($Ap)) {
  $ap1s = Measure-Ping $Ap $Count 32 1000
  Add-Line (Format-Ping $ap1s)
}
$fastCount = [Math]::Max(50, $Count)
$vehicleFast = Measure-Ping $Target $fastCount 32 100
Add-Line (Format-Ping $vehicleFast)
Add-Line ''

Add-Line '=== Verdict ==='
$apSlow = ($null -ne $ap1s -and $null -ne $ap1s.P95 -and $ap1s.P95 -gt 10)
$vehicleSlow = ($null -ne $vehicle1s.P95 -and $vehicle1s.P95 -gt 50)
if ($vehicle1s.Lost -gt 0) {
  Add-Line 'WARN: packet loss on the vehicle link; fix the link before blaming the app.'
}
if ($apSlow) {
  Add-Line 'WARN: laptop -> AP p95 > 10 ms. Check Wi-Fi power saving (AC/DC), 2.4GHz interference, AP load.'
}
if ($vehicleSlow) {
  Add-Line 'WARN: laptop -> vehicle p95 > 50 ms. Prefer 5GHz or wired; check AP relay and vehicle Wi-Fi power saving.'
}
if (-not $apSlow -and -not $vehicleSlow -and $vehicleSlow -eq $false -and $vehicle1s.Lost -eq 0) {
  Add-Line 'OK: laptop -> AP and laptop -> vehicle look good (p95 <= 10 / 50 ms, no loss).'
}
Add-Line 'If latency is bimodal (2-10 ms baseline plus 100-600 ms spikes), disable Wi-Fi power save first.'
Add-Line 'Field runbook: docs/high-latency-runbook.md (see the repository docs directory).'
Add-Line ''

$lines | Set-Content -LiteralPath $OutFile -Encoding UTF8
Write-Output ('Report written to {0}' -f (Join-Path (Get-Location) $OutFile))
