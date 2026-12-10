<#
.SYNOPSIS
    Installs the bundled Virtual Display Driver and enables one virtual monitor.

.DESCRIPTION
    Run with administrator privileges. The script is started by Sunshine through a
    UAC prompt and writes a small result file that the Web UI polls for status.

    The driver only reads vdd_settings.xml when the device starts, so every bundled
    resolution is merged into the existing configuration and the device is restarted
    when the file changed.
#>
param(
    [Parameter(Mandatory = $true)][string]$VddDir,
    [Parameter(Mandatory = $true)][string]$ResultPath
)

$ErrorActionPreference = 'Stop'
$logPath = "$ResultPath.log"

# Refresh rates that should be available for every configured resolution.
# Keep this list equal to the stock VDD configuration. Every added rate multiplies
# the number of modes, and IDDCx rejects oversized monitor mode lists.
$RefreshRates = @(60, 90, 120, 144, 165, 240)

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

function Get-VddDeviceInstanceId {
    try {
        $device = Get-PnpDevice -PresentOnly -Class Display -ErrorAction Stop |
            Where-Object { $_.HardwareID -contains 'Root\MttVDD' } |
            Select-Object -First 1
        if ($device) {
            return $device.InstanceId
        }
    } catch {
        # Fall back to CIM below.
    }

    $device = Get-CimInstance Win32_PnPEntity -Filter "PNPClass = 'Display'" -ErrorAction SilentlyContinue |
        Where-Object { $_.HardwareID -contains 'Root\MttVDD' } |
        Select-Object -First 1
    if ($device) {
        return $device.PNPDeviceID
    }

    return $null
}

function Restart-VddDevice {
    $instanceId = Get-VddDeviceInstanceId
    if (-not $instanceId) {
        return $false
    }

    Write-Output "Restarting the Virtual Display Driver device ($instanceId)..."
    try {
        Disable-PnpDevice -InstanceId $instanceId -Confirm:$false -ErrorAction Stop
        Start-Sleep -Milliseconds 500
        Enable-PnpDevice -InstanceId $instanceId -Confirm:$false -ErrorAction Stop
        Start-Sleep -Seconds 1
        return $true
    } catch {
        & pnputil.exe /restart-device "$instanceId" 2>&1 | ForEach-Object { Write-Output $_ }
        Start-Sleep -Seconds 2
        return $true
    }
}

function Get-VddModeList([string]$ModesPath) {
    if (-not (Test-Path -LiteralPath $ModesPath)) {
        return @()
    }

    $modes = @()
    foreach ($raw in [IO.File]::ReadAllLines($ModesPath, [Text.Encoding]::UTF8)) {
        $line = $raw.Trim()
        if ($line -eq '' -or $line.StartsWith('#')) {
            continue
        }
        if ($line -match '^(\d+)\s*[xX]\s*(\d+)$') {
            $modes += [pscustomobject]@{
                Width  = [int]$Matches[1]
                Height = [int]$Matches[2]
            }
        }
    }

    return $modes
}

function Update-VddSettings {
    [CmdletBinding(SupportsShouldProcess = $true)]
    param(
        [Parameter(Mandatory = $true)][string]$SettingsPath,
        [Parameter(Mandatory = $true)][string]$ModesPath,
        [Parameter(Mandatory = $true)][int[]]$RefreshRates
    )

    $text = [IO.File]::ReadAllText($SettingsPath, [Text.Encoding]::UTF8)
    $changed = $false

    # The driver repeats every resolution for each global refresh rate.
    $globalMatch = [regex]::Match($text, '(?s)<global>(?<body>.*?)</global>')
    $missingRates = @()
    foreach ($rate in $RefreshRates) {
        $pattern = '<g_refresh_rate>\s*' + $rate + '\s*</g_refresh_rate>'
        if ($globalMatch.Success -and $globalMatch.Groups['body'].Value -match $pattern) {
            continue
        }
        $missingRates += $rate
    }

    if ($missingRates.Count -gt 0) {
        $rateXml = ($missingRates | ForEach-Object { "        <g_refresh_rate>$_</g_refresh_rate>" }) -join "`r`n"
        if ($globalMatch.Success) {
            # Keep the existing contents (including comments) and append the new rates.
            $prefix = $text.Substring($globalMatch.Index, $globalMatch.Length - '</global>'.Length).TrimEnd()
            $replacement = $prefix + "`r`n" + $rateXml + "`r`n    </global>"
            $text = $text.Remove($globalMatch.Index, $globalMatch.Length).Insert($globalMatch.Index, $replacement)
        } else {
            $globalXml = "    <global>`r`n$rateXml`r`n    </global>`r`n`r`n"
            $insertAt = $text.IndexOf('<resolutions>')
            if ($insertAt -lt 0) {
                $insertAt = $text.IndexOf('</vdd_settings>')
            }
            if ($insertAt -lt 0) {
                throw 'The Virtual Display Driver settings file has an unexpected format.'
            }
            $text = $text.Insert($insertAt, $globalXml)
        }
        $changed = $true
    }

    $existing = @{}
    foreach ($match in [regex]::Matches($text, '(?s)<resolution>\s*<width>\s*(?<w>\d+)\s*</width>\s*<height>\s*(?<h>\d+)\s*</height>')) {
        $existing['{0}x{1}' -f $match.Groups['w'].Value, $match.Groups['h'].Value] = $true
    }

    $added = @()
    $blocks = @()
    foreach ($mode in (Get-VddModeList -ModesPath $ModesPath)) {
        $key = '{0}x{1}' -f $mode.Width, $mode.Height
        if ($existing.ContainsKey($key)) {
            continue
        }
        $blocks += "        <resolution>`r`n            <width>$($mode.Width)</width>`r`n            <height>$($mode.Height)</height>`r`n            <refresh_rate>60</refresh_rate>`r`n        </resolution>"
        $existing[$key] = $true
        $added += $key
    }

    if ($blocks.Count -gt 0) {
        $closeIndex = $text.IndexOf('</resolutions>')
        if ($closeIndex -lt 0) {
            throw 'The Virtual Display Driver settings file has no resolution list.'
        }

        $before = $text.Substring(0, $closeIndex).TrimEnd()
        $after = $text.Substring($closeIndex + '</resolutions>'.Length)
        $text = $before + "`r`n" + ($blocks -join "`r`n") + "`r`n    </resolutions>" + $after
        $changed = $true
    }

    if ($changed -and $PSCmdlet.ShouldProcess($SettingsPath, 'Write bundled virtual display modes')) {
        Copy-Item -LiteralPath $SettingsPath -Destination "$SettingsPath.bak" -Force
        [IO.File]::WriteAllText($SettingsPath, $text, (New-Object Text.UTF8Encoding($false)))
    }

    return $added
}

function Get-VddModeCount([string]$SettingsPath) {
    $text = [IO.File]::ReadAllText($SettingsPath, [Text.Encoding]::UTF8)
    $resolutions = [regex]::Matches($text, '(?s)<resolution>').Count
    $globalRates = [regex]::Matches($text, '<g_refresh_rate>').Count
    $explicitRates = [regex]::Matches($text, '<refresh_rate>').Count

    # The driver adds one mode per resolution and global refresh rate, plus the
    # explicitly listed refresh rate of every resolution.
    return ($resolutions * $globalRates) + $explicitRates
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
    $modesPath = Join-Path $VddDir 'vdd_modes.txt'
    New-Item -ItemType Directory -Force -Path $configDir | Out-Null
    if ((Test-Path -LiteralPath $settingsSource) -and -not (Test-Path -LiteralPath $settingsDestination)) {
        Copy-Item -LiteralPath $settingsSource -Destination $settingsDestination -Force
    }

    $alreadyInstalled = Test-DriverInstalled

    $addedModes = @()
    if (Test-Path -LiteralPath $settingsDestination) {
        $addedModes = @(Update-VddSettings -SettingsPath $settingsDestination -ModesPath $modesPath -RefreshRates $RefreshRates)
    }

    if (-not $alreadyInstalled) {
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
        # The driver only reads vdd_settings.xml when the device starts. Always
        # restart the device so the bundled mode list is applied, even when the
        # settings file itself did not need any changes.
        Restart-VddDevice | Out-Null
    }

    # Give the driver a moment to publish its control pipe, then enable one monitor.
    $enabled = $false
    for ($attempt = 0; $attempt -lt 40 -and -not $enabled; $attempt++) {
        $enabled = Set-VirtualDisplayCount
        if (-not $enabled) {
            Start-Sleep -Milliseconds 500
        }
    }

    $message = 'Virtual Display Driver installed.'
    if ($addedModes.Count -gt 0) {
        $message += " Added virtual display modes: $($addedModes -join ', ')."
    }
    if (Test-Path -LiteralPath $settingsDestination) {
        $modeCount = Get-VddModeCount $settingsDestination
        $message += " Total virtual display modes: $modeCount."
        if ($modeCount -gt 64) {
            $message += ' Windows may refuse to create the virtual monitor with this many modes; remove some resolutions from vdd_settings.xml.'
        }
    }

    if ($enabled) {
        Write-Result $true "$message One virtual display is enabled."
    } else {
        Write-Result $true "$message If no virtual display appears, set the display count to at least 1 in Virtual Driver Control."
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
