<#
.SYNOPSIS
    Installs the bundled Virtual Display Driver and enables one virtual monitor.

.DESCRIPTION
    Run with administrator privileges. The script is started by Sunshine through a
    UAC prompt and writes a small result file that the Web UI polls for status.
#>
param(
    [Parameter(Mandatory = $true)][string]$VddDir,
    [Parameter(Mandatory = $true)][string]$ResultPath
)

$ErrorActionPreference = 'Stop'
$logPath = "$ResultPath.log"

function Write-Result([bool]$ok, [string]$message) {
    $text = if ($ok) { "OK`n$message" } else { "FAIL`n$message" }
    [IO.File]::WriteAllText($ResultPath, $text, (New-Object Text.UTF8Encoding($false)))
}

function Test-IsAdministrator {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = New-Object Security.Principal.WindowsPrincipal($identity)
    return $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

function Test-DriverInstalled {
    try {
        $devices = Get-PnpDevice -PresentOnly -Class Display -ErrorAction Stop
        foreach ($device in $devices) {
            if ($device.HardwareID -contains 'Root\MttVDD') {
                return $true
            }
        }
        return $false
    } catch {
        $devices = Get-CimInstance Win32_PnPEntity -Filter "PNPClass = 'Display'" -ErrorAction SilentlyContinue
        foreach ($device in $devices) {
            if ($device.HardwareID -contains 'Root\MttVDD') {
                return $true
            }
        }
        return $false
    }
}

function Set-VirtualDisplayCount {
    [CmdletBinding(SupportsShouldProcess = $true)]
    [OutputType([bool])]
    param()

    if (-not $PSCmdlet.ShouldProcess('Virtual Display Driver', 'Set display count to 1')) {
        return $false
    }

    $pipe = $null
    try {
        $pipe = New-Object System.IO.Pipes.NamedPipeClientStream(
            '.',
            'MTTVirtualDisplayPipe',
            [System.IO.Pipes.PipeDirection]::InOut,
            [System.IO.Pipes.PipeOptions]::Asynchronous,
            [System.Security.Principal.TokenImpersonationLevel]::Identification)
        $pipe.Connect(5000)
        $bytes = [Text.Encoding]::Unicode.GetBytes('SETDISPLAYCOUNT 1')
        $pipe.Write($bytes, 0, $bytes.Length)
        $pipe.Flush()
        return $true
    } catch {
        return $false
    } finally {
        if ($pipe) { $pipe.Dispose() }
    }
}

try {
    Start-Transcript -Path $logPath -Force | Out-Null
} catch {
    # A transcript is useful for troubleshooting but is not required.
    Write-Verbose "Could not start the installer transcript: $($_.Exception.Message)"
}

try {
    if (-not (Test-IsAdministrator)) {
        throw 'Administrator privileges are required to install a display driver.'
    }

    $driverDir = Join-Path $VddDir 'driver'
    $infPath = Join-Path $driverDir 'MttVDD.inf'
    $nefconPath = Join-Path $VddDir 'nefconc.exe'

    foreach ($required in @($infPath, (Join-Path $driverDir 'MttVDD.dll'), (Join-Path $driverDir 'MttVDD.cat'), $nefconPath)) {
        if (-not (Test-Path -LiteralPath $required)) {
            throw "The bundled driver package is incomplete: $required"
        }
    }

    # The driver reads its configuration from a fixed directory. Keep an existing
    # user configuration intact, but install the bundled defaults on a fresh system.
    $configDir = 'C:\VirtualDisplayDriver'
    $settingsSource = Join-Path $driverDir 'vdd_settings.xml'
    $settingsDestination = Join-Path $configDir 'vdd_settings.xml'
    New-Item -ItemType Directory -Force -Path $configDir | Out-Null
    if ((Test-Path -LiteralPath $settingsSource) -and -not (Test-Path -LiteralPath $settingsDestination)) {
        Copy-Item -LiteralPath $settingsSource -Destination $settingsDestination -Force
    }

    if (-not (Test-DriverInstalled)) {
        Write-Output 'Installing the Virtual Display Driver...'
        Push-Location $driverDir
        try {
            & $nefconPath install $infPath 'Root\MttVDD' --no-duplicates --remove-duplicates 2>&1 | ForEach-Object { Write-Output $_ }
            if ($LASTEXITCODE -ne 0) {
                Write-Output "nefcon install returned $LASTEXITCODE; creating the device node explicitly..."
                & $nefconPath --create-device-node --hardware-id 'Root\MttVDD' --class-name 'Display' --class-guid '4D36E968-E325-11CE-BFC1-08002BE10318' 2>&1 | ForEach-Object { Write-Output $_ }
                & $nefconPath --install-driver --inf-path $infPath 2>&1 | ForEach-Object { Write-Output $_ }
            }
        } finally {
            Pop-Location
        }

        if (-not (Test-DriverInstalled)) {
            throw 'The Virtual Display Driver was not detected after installation.'
        }
    } else {
        Write-Output 'The Virtual Display Driver is already installed.'
    }

    # Give the driver a moment to publish its control pipe, then enable one monitor.
    $enabled = $false
    for ($attempt = 0; $attempt -lt 20 -and -not $enabled; $attempt++) {
        $enabled = Set-VirtualDisplayCount
        if (-not $enabled) {
            Start-Sleep -Milliseconds 500
        }
    }

    if ($enabled) {
        Write-Result $true 'Virtual Display Driver installed. One virtual display is enabled.'
    } else {
        Write-Result $true 'Virtual Display Driver installed. If no virtual display appears, set the display count to at least 1 in Virtual Driver Control.'
    }
} catch {
    Write-Result $false $_.Exception.Message
    Write-Output $_.Exception.Message
    exit 1
} finally {
    try {
        Stop-Transcript | Out-Null
    } catch {
        Write-Verbose "Could not stop the installer transcript: $($_.Exception.Message)"
    }
}
