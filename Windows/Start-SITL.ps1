[CmdletBinding()]
param(
    [ValidateSet('VirtualRC', 'Joystick')]
    [string]$Mode = 'VirtualRC',
    [string]$Distro = 'Ubuntu-22.04',
    [string]$WslUser,
    [Parameter(Mandatory = $true)]
    [string]$WslProject,
    [string]$QgcPath = (Join-Path $env:ProgramFiles 'QGroundControl\bin\QGroundControl.exe'),
    [ValidateRange(1, 65535)]
    [int]$UdpPort = 14600,
    [ValidatePattern('^COM[0-9]+$')]
    [string]$ComPort
)

$ErrorActionPreference = 'Stop'
$wslArgs = @('-d', $Distro)
if ($WslUser) { $wslArgs += @('-u', $WslUser) }
$wslArgs += '--'
$launchers = "$($WslProject.TrimEnd('/'))/Tools/virtual_rc"
$bridgeProcess = $null
$result = 0

if (!(Get-Process -Name QGroundControl -ErrorAction SilentlyContinue)) {
    if (!(Test-Path -LiteralPath $QgcPath -PathType Leaf)) {
        throw 'QGroundControl.exe was not found. Supply -QgcPath.'
    }
    Start-Process -FilePath $QgcPath -WorkingDirectory (Split-Path -Parent $QgcPath) -WindowStyle Normal
}

try {
    if ($Mode -eq 'VirtualRC') {
        # Windows PowerShell 5 can treat WSL's stderr notices as terminating errors.
        try {
            $ErrorActionPreference = 'Continue'
            $address = & wsl.exe @wslArgs ip -o -4 addr show dev eth0 scope global 2>$null
            $addressExit = $LASTEXITCODE
        } finally {
            $ErrorActionPreference = 'Stop'
        }
        if ($addressExit -ne 0 -or "$address" -notmatch ' inet ((?:\d{1,3}\.){3}\d{1,3})/') {
            throw "Could not read the IPv4 address of $Distro eth0."
        }
        $wslIp = $Matches[1]
        $bridgeOptions = @{ WslIp = $wslIp; UdpPort = $UdpPort; NewWindow = $true }
        if ($ComPort) { $bridgeOptions.ComPort = $ComPort }
        $bridgeProcess = & (Join-Path $PSScriptRoot 'Start-VirtualRC.ps1') @bridgeOptions
        Write-Host "Virtual RC -> ${wslIp}:$UdpPort. In QGC, select SITL vehicle 4 and open Radio."
        & wsl.exe @wslArgs bash "$launchers/start_virtual_rc.sh" --rc-bind $wslIp --rc-port $UdpPort
    } else {
        Write-Host 'Joystick -> QGC. In QGC, select SITL vehicle 4 and open Joystick.'
        & wsl.exe @wslArgs bash "$launchers/start_normal_sitl.sh"
    }
    $result = $LASTEXITCODE
} finally {
    if ($bridgeProcess -and !$bridgeProcess.HasExited) {
        # The venv launcher may own a separate Python child. Stop this window's process tree.
        & taskkill.exe /PID $bridgeProcess.Id /T /F | Out-Null
    }
}
exit $result
