$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'

$base = if ($env:VPX_MCP_BASE) { $env:VPX_MCP_BASE } else { 'https://github.com/jsm174/vpinball/releases/download/mcp-latest' }
$mcpUrl = 'http://127.0.0.1:2114/mcp'
$jsmediaRepo = if ($env:VPX_JSMEDIA_REPO) { $env:VPX_JSMEDIA_REPO } else { 'vpinball/vpx-jsmedia-plugin' }
$partsUrl = if ($env:VPX_PARTS_URL) { $env:VPX_PARTS_URL } else { "$base/pinball-parts-vpz.zip" }
$dest = if ($env:VPX_INSTALL_DIR) { $env:VPX_INSTALL_DIR } else { Join-Path $env:LOCALAPPDATA 'Programs\VPinballX-MCP' }
$exeName = 'VPinballX_BGFX64.exe'
$exe = Join-Path $dest $exeName

function Step($text) {
    Write-Host "`n==> $text" -ForegroundColor Cyan
}

function Test-Zip($file) {
    try {
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $archive = [IO.Compression.ZipFile]::OpenRead($file)
        $archive.Dispose()
        return $true
    }
    catch {
        return $false
    }
}

function Get-Zip($url, $file, $what, $tries = 3) {
    $expected = 0
    try {
        $head = Invoke-WebRequest $url -Method Head -UseBasicParsing
        $expected = [int64](@($head.Headers['Content-Length'])[0])
    }
    catch { }
    $size = 0
    $failure = ''
    for ($try = 1; $try -le $tries; $try++) {
        Remove-Item $file -Force -ErrorAction SilentlyContinue
        $failure = ''
        try {
            if (Get-Command curl.exe -ErrorAction SilentlyContinue) {
                & curl.exe -fL -sS --retry 2 -o $file $url
                if ($LASTEXITCODE -ne 0) {
                    throw "curl exit code $LASTEXITCODE"
                }
            }
            else {
                Invoke-WebRequest $url -OutFile $file -UseBasicParsing
            }
        }
        catch {
            $failure = $_.Exception.Message
        }
        $size = if (Test-Path $file) { (Get-Item $file).Length } else { 0 }
        if (-not $failure -and $size -gt 0 -and ($expected -le 0 -or $size -eq $expected) -and (Test-Zip $file)) {
            return
        }
        if (-not $failure) {
            $failure = 'the file is incomplete or not a zip archive'
        }
        if ($try -lt $tries) {
            Write-Host "The download of $what failed ($failure), trying again." -ForegroundColor Yellow
            Start-Sleep -Seconds 3
        }
    }
    $sizes = if ($expected -gt 0) { "$size of $expected bytes received" } else { "$size bytes received" }
    throw "Could not download ${what}: $failure ($sizes). Check the connection, a proxy or an antivirus that scans downloads, then run the command again."
}

[Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12

$version = 'unknown'
try { $version = (Invoke-RestMethod "$base/version.txt").Trim() } catch { }
$prefVersion = if ($version -match '^(\d+\.\d+)\.') { $Matches[1] } else { '10.9' }
$pref = Join-Path $env:APPDATA "VPinballX\$prefVersion"

$tmp = Join-Path ([IO.Path]::GetTempPath()) ("vpx-mcp-" + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $tmp | Out-Null
try {
    Step "Downloading VPinballX $version"
    $zip = Join-Path $tmp 'vpx.zip'
    Get-Zip "$base/VPinballX_BGFX-mcp-windows-x64.zip" $zip 'VPinballX'
    $stage = Join-Path $tmp 'stage'
    Expand-Archive -Path $zip -DestinationPath $stage
    if (-not (Test-Path (Join-Path $stage $exeName))) {
        throw "The download does not contain $exeName."
    }

    Step 'Closing VPinballX'
    Get-Process -Name 'VPinballX*' -ErrorAction SilentlyContinue | Stop-Process -Force
    Start-Sleep -Seconds 2

    Step "Installing to $dest"
    if (Test-Path $dest) {
        Remove-Item $dest -Recurse -Force
    }
    New-Item -ItemType Directory -Path (Split-Path $dest -Parent) -Force | Out-Null
    Move-Item $stage $dest

    Step 'Installing the JS Media plugin'
    $release = Invoke-RestMethod "https://api.github.com/repos/$jsmediaRepo/releases/latest"
    $asset = @($release.assets | Where-Object { $_.name -like '*-windows-x64.zip' })[0]
    if (-not $asset) {
        throw "No Windows package in the latest release of $jsmediaRepo."
    }
    $pluginZip = Join-Path $tmp 'jsmedia.zip'
    Get-Zip $asset.browser_download_url $pluginZip 'the JS Media plugin'
    $plugins = Join-Path $dest 'plugins'
    if (Test-Path (Join-Path $plugins 'jsmedia')) {
        Remove-Item (Join-Path $plugins 'jsmedia') -Recurse -Force
    }
    Expand-Archive -Path $pluginZip -DestinationPath $plugins
    $ini = Join-Path $pref 'VPinballX.ini'
    if (-not ((Test-Path $ini) -and (Select-String -Path $ini -Pattern '^\[Plugin\.JSMedia\]' -Quiet))) {
        New-Item -ItemType Directory -Path $pref -Force | Out-Null
        [IO.File]::AppendAllText($ini, "`r`n[Plugin.JSMedia]`r`nEnable = 1`r`n")
    }
    else {
        $inside = $false
        $lines = foreach ($line in [IO.File]::ReadAllLines($ini)) {
            if ($line -match '^\[') {
                $inside = $line -match '^\[Plugin\.JSMedia\]'
            }
            if ($inside -and $line -match '^Enable\s*=\s*$') { 'Enable = 1' } else { $line }
        }
        [IO.File]::WriteAllLines($ini, [string[]]$lines)
    }

    Step 'Enabling the MCP server'
    $lines = [Collections.Generic.List[string]]::new()
    $lines.AddRange([string[]][IO.File]::ReadAllLines($ini))
    $section = -1
    $key = -1
    $inside = $false
    for ($i = 0; $i -lt $lines.Count; $i++) {
        if ($lines[$i] -match '^\[') {
            $inside = $lines[$i] -match '^\[MCP\]'
            if ($inside) { $section = $i }
        }
        elseif ($inside -and $key -lt 0 -and $lines[$i] -match '^Enable\s*=') {
            $key = $i
        }
    }
    if ($key -ge 0) {
        $lines[$key] = 'Enable = 1'
    }
    elseif ($section -ge 0) {
        $lines.Insert($section + 1, 'Enable = 1')
    }
    else {
        $lines.Add('')
        $lines.Add('[MCP]')
        $lines.Add('Enable = 1')
    }
    [IO.File]::WriteAllLines($ini, [string[]]$lines)

    Step 'Installing the parts library'
    $partsZip = Join-Path $tmp 'parts.zip'
    $haveParts = $true
    try { Get-Zip $partsUrl $partsZip 'the parts library' 2 } catch { $haveParts = $false; Write-Host $_.Exception.Message -ForegroundColor Yellow }
    if ($haveParts) {
        $library = Join-Path $pref 'library\pinball-parts'
        if (Test-Path $library) {
            Remove-Item $library -Recurse -Force
        }
        New-Item -ItemType Directory -Path $library -Force | Out-Null
        Expand-Archive -Path $partsZip -DestinationPath $library
        $lines = [Collections.Generic.List[string]]::new()
        $lines.AddRange([string[]][IO.File]::ReadAllLines($ini))
        $section = -1
        $key = -1
        $inside = $false
        for ($i = 0; $i -lt $lines.Count; $i++) {
            if ($lines[$i] -match '^\[') {
                $inside = $lines[$i] -match '^\[Editor\]'
                if ($inside) { $section = $i }
            }
            elseif ($inside -and $key -lt 0 -and $lines[$i] -match '^PartLibraryFolders\s*=') {
                $key = $i
            }
        }
        if ($key -ge 0) {
            $value = ($lines[$key] -replace '^PartLibraryFolders\s*=\s*', '').Trim()
            if (($value -split ';') -notcontains $library) {
                $value = if ($value) { "$value;$library" } else { $library }
            }
            $lines[$key] = "PartLibraryFolders = $value"
        }
        elseif ($section -ge 0) {
            $lines.Insert($section + 1, "PartLibraryFolders = $library")
        }
        else {
            $lines.Add('')
            $lines.Add('[Editor]')
            $lines.Add("PartLibraryFolders = $library")
        }
        [IO.File]::WriteAllLines($ini, [string[]]$lines)
    }
    else {
        Write-Host 'The parts library was not installed, continuing without it.' -ForegroundColor Yellow
    }
}
finally {
    Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue
}

$shell = New-Object -ComObject WScript.Shell
$shortcut = $shell.CreateShortcut((Join-Path ([Environment]::GetFolderPath('Desktop')) 'VPinballX Live Editor.lnk'))
$shortcut.TargetPath = $exe
$shortcut.Arguments = '-LiveEdit'
$shortcut.WorkingDirectory = $dest
$shortcut.Save()

Step 'Starting the live editor'
Start-Process $exe -ArgumentList '-LiveEdit' -WorkingDirectory $dest
$ready = $false
for ($i = 0; $i -lt 60 -and -not $ready; $i++) {
    try {
        Invoke-RestMethod 'http://127.0.0.1:2114/health' -TimeoutSec 2 | Out-Null
        $ready = $true
    }
    catch {
        Start-Sleep -Seconds 1
    }
}
if (-not $ready) {
    Write-Host 'VPinballX did not answer on port 2114 yet, continuing anyway.' -ForegroundColor Yellow
}

if ($env:VPX_AGENT -eq 'codex') {
    $localCodex = Join-Path $env:LOCALAPPDATA 'Programs\OpenAI\Codex\bin\codex.exe'
    $codex = $null
    $command = Get-Command codex -ErrorAction SilentlyContinue
    if ($command) {
        $codex = $command.Source
    }
    elseif (Test-Path $localCodex) {
        $codex = $localCodex
    }
    else {
        Step 'Installing Codex'
        powershell -NoProfile -ExecutionPolicy Bypass -Command "irm https://chatgpt.com/codex/install.ps1 | iex"
        $codex = $localCodex
    }

    Step 'Connecting Codex to VPinballX'
    $ErrorActionPreference = 'Continue'
    & $codex mcp remove vpx 2>&1 | Out-Null
    & $codex mcp add vpx --url $mcpUrl
    $ErrorActionPreference = 'Stop'

    Write-Host "`nDone. VPinballX $version is running and Codex is connected. Start a new Codex session to use it." -ForegroundColor Green
    return
}

$localClaude = Join-Path $env:USERPROFILE '.local\bin\claude.exe'
$claude = $null
$command = Get-Command claude -ErrorAction SilentlyContinue
if ($command) {
    $claude = $command.Source
}
elseif (Test-Path $localClaude) {
    $claude = $localClaude
}
else {
    Step 'Installing Claude Code'
    powershell -NoProfile -ExecutionPolicy Bypass -Command "irm https://claude.ai/install.ps1 | iex"
    $claude = $localClaude
}

Step 'Connecting Claude to VPinballX'
$ErrorActionPreference = 'Continue'
& $claude mcp remove --scope user vpx 2>&1 | Out-Null
& $claude mcp add --transport http --scope user vpx $mcpUrl
$ErrorActionPreference = 'Stop'

$desktopApp = Get-StartApps | Where-Object { $_.Name -eq 'Claude' } | Select-Object -First 1
if ($desktopApp) {
    Step 'Restarting Claude'
    Get-Process -Name 'claude' -ErrorAction SilentlyContinue |
        Where-Object { $_.Path -and $_.Path -match 'AnthropicClaude|WindowsApps' } |
        Stop-Process -Force -ErrorAction SilentlyContinue
    Start-Sleep -Seconds 2
    Start-Process "shell:AppsFolder\$($desktopApp.AppID)"
}

Write-Host "`nDone. VPinballX $version is running and Claude is connected." -ForegroundColor Green
