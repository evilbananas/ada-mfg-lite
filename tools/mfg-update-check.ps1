# Runs check.exe on frame generation DLLs that NVIDIA's driver downloads, and shows a
# notification with the result. Each DLL is checked once.
#
#   mfg-update-check.ps1             check new DLLs now
#   mfg-update-check.ps1 -Install    check whenever one is downloaded, from now on
#   mfg-update-check.ps1 -Uninstall  stop doing that
#
# -Install starts mfg-update-check.exe with Windows. Windows tells it when something
# changes in NVIDIA's folder, and it runs this script.
[CmdletBinding()]
param(
  [switch]$Install,
  [switch]$Uninstall,
  [string]$Models = "$env:ProgramData\NVIDIA\NGX\models",
  [string]$Check,
  [string]$Results = "$env:LOCALAPPDATA\ada-mfg-lite"
)

$ErrorActionPreference = 'Stop'
$runKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
$runName = 'Ada MFG Lite update check'
$watcher = "$Results\mfg-update-check.exe"
$app = 'evilbananas.ada-mfg-lite'
$appKey = "HKCU:\Software\Classes\AppUserModelId\$app"

# The notification types only load in Windows PowerShell.
if ($PSVersionTable.PSEdition -eq 'Core') {
  $arguments = @(foreach ($item in $PSBoundParameters.GetEnumerator()) {
    if ($item.Value -isnot [switch]) { "-$($item.Key)"; $item.Value } elseif ($item.Value) { "-$($item.Key)" }
  })
  powershell.exe -NoProfile -ExecutionPolicy Bypass -File $PSCommandPath @arguments
  exit $LASTEXITCODE
}

# Windows PowerShell leaves $PSScriptRoot empty in parameter defaults.
if (-not $Check) { $Check = Join-Path (Split-Path $PSScriptRoot) 'build\Release\check.exe' }

function Show-Notification([string]$Title, [string]$Text, [string]$Open) {
  if (-not (Test-Path $appKey)) { New-Item $appKey -Force | Out-Null }
  Set-ItemProperty $appKey DisplayName 'Ada MFG Lite'
  $null = [Windows.UI.Notifications.ToastNotificationManager, Windows.UI.Notifications, ContentType = WindowsRuntime]
  $null = [Windows.Data.Xml.Dom.XmlDocument, Windows.Data.Xml.Dom, ContentType = WindowsRuntime]
  $escape = { [Security.SecurityElement]::Escape($args[0]) }
  $xml = [Windows.Data.Xml.Dom.XmlDocument]::new()
  $xml.LoadXml("<toast activationType='protocol' launch='$(& $escape ([Uri]$Open).AbsoluteUri)'><visual><binding template='ToastGeneric'>" +
    "<text>$(& $escape $Title)</text><text>$(& $escape $Text)</text></binding></visual></toast>")
  $toast = [Windows.UI.Notifications.ToastNotification]::new($xml)
  [Windows.UI.Notifications.ToastNotificationManager]::CreateToastNotifier($app).Show($toast)
}

if ($Install -or $Uninstall) {
  Get-Process mfg-update-check -ErrorAction SilentlyContinue | Where-Object Path -eq $watcher | ForEach-Object {
    Stop-Process $_
    $_.WaitForExit()
  }
}

if ($Uninstall) {
  Remove-ItemProperty $runKey $runName -ErrorAction SilentlyContinue
  if (Test-Path $appKey) { Remove-Item $appKey }
  if (Test-Path $watcher) { Remove-Item $watcher }
  "Stopped watching. The results are still in $Results."
  return
}

if ($Install) {
  New-Item $Results -ItemType Directory -Force | Out-Null
  # Runs from a copy, so that it doesn't block the next build.
  Copy-Item (Join-Path (Split-Path $Check) 'mfg-update-check.exe') $watcher
  $arguments = "`"$Models`" `"$PSCommandPath`""
  Set-ItemProperty $runKey $runName "`"$watcher`" $arguments"
  Start-Process $watcher $arguments
  "Watching $Models. It starts with Windows from now on."
  return
}

New-Item $Results -ItemType Directory -Force | Out-Null
$checkedFile = "$Results\checked.txt"
$checked = @(if (Test-Path $checkedFile) { Get-Content $checkedFile })

$downloading = $false
foreach ($dll in Get-ChildItem "$Models\dlssg*\versions\*\files\*", "$Models\sl_dlss_g*\versions\*\files\*" -File) {
  $hash = (Get-FileHash $dll.FullName).Hash
  if ($checked -contains $hash) { continue }
  # The signature isn't valid until the whole file is there.
  if ((Get-AuthenticodeSignature $dll.FullName).Status -ne 'Valid') {
    "Skipped, not signed or still downloading: $($dll.FullName)"
    $downloading = $true
    continue
  }
  if (-not (Test-Path $Check)) {
    Show-Notification 'New NVIDIA DLL not checked' "Build check.exe first. It's missing from $Check" $dll.DirectoryName
    throw "$Check doesn't exist"
  }

  $output = & $Check $dll.FullName
  $passed = $LASTEXITCODE -eq 0
  $name = "$($output -match '^  (DLSS Frame Generation|Streamline plugin) ' | Select-Object -First 1)".Trim()
  if (-not $name) { $name = $dll.Name }
  $failures = @($output -match '^\s+FAIL' -replace '^\s+FAIL\s+')
  $text = if ($passed) { 'Passed every check. Try it in a game.' }
    elseif ($failures) { "Failed: $($failures -join '; ')" }
    else { "check.exe stopped early with exit code $LASTEXITCODE" }

  $result = "$Results\$name.txt"
  @("$(Get-Date -Format 'yyyy-MM-dd HH:mm')  $text") + $output | Set-Content $result
  Show-Notification $name $text $result
  Add-Content $checkedFile $hash
  $checked += $hash
  "${name}: $text"
}

# Tells mfg-update-check.exe to try again soon.
if ($downloading) { exit 2 }
