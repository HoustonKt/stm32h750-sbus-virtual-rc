[CmdletBinding()]
param(
    [string]$WslIp,
    [string]$Distro = 'Ubuntu-22.04',
    [ValidateRange(1,65535)]
    [int]$UdpPort = 14600,
    [string]$ComPort,
    [string]$SerialNumber,
    [string]$Python,
    [switch]$NoMonitor,
    [switch]$NewWindow
)

$ErrorActionPreference = 'Stop'
if (!$WslIp) {
    try {
        $ErrorActionPreference = 'Continue'
        $interface = & wsl.exe -d $Distro -- ip -o -4 addr show dev eth0 scope global 2>$null
        $addressExit = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = 'Stop'
    }
    if ($addressExit -ne 0 -or "$interface" -notmatch ' inet ((?:\d{1,3}\.){3}\d{1,3})/') {
        throw 'Could not read the WSL2 IPv4 address. Supply -WslIp explicitly.'
    }
    $WslIp = $Matches[1]
}
$interpreterArgs = @()
if (!$Python) {
    $localPython = Join-Path $PSScriptRoot '..\.venv\Scripts\python.exe'
    if (Test-Path -LiteralPath $localPython) {
        $Python = (Resolve-Path -LiteralPath $localPython).Path
    } elseif (Get-Command py.exe -ErrorAction SilentlyContinue) {
        $Python = 'py.exe'
        $interpreterArgs = @('-3')
    } elseif (Get-Command python.exe -ErrorAction SilentlyContinue) {
        $Python = 'python.exe'
    } else {
        throw 'Python 3.9 or newer is required. Supply -Python if it is outside PATH.'
    }
}
$bridge = Join-Path $PSScriptRoot 'vrc_bridge.py'
$bridgeArgs = @('--host', $WslIp, '--port', "$UdpPort")
if ($ComPort) { $bridgeArgs += @('--com', $ComPort) }
if ($SerialNumber) { $bridgeArgs += @('--serial-number', $SerialNumber) }
if (!$NoMonitor) { $bridgeArgs += '--monitor' }
if ($NewWindow) {
    $arguments = $interpreterArgs + @('vrc_bridge.py') + $bridgeArgs
    return Start-Process -FilePath $Python -ArgumentList $arguments -WorkingDirectory $PSScriptRoot -PassThru
}
& $Python @interpreterArgs $bridge @bridgeArgs
exit $LASTEXITCODE
