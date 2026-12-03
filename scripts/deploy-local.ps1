<#
.SYNOPSIS
    Copies the built plugins into the local game installs (paths from local.props): the SKSE
    plugin into Skyrim's Data/SKSE/Plugins (with AhShitRim.ini pointing it at SaPath, where it reads
    San Andreas's fonts and HUD sprites, and keeping its [Input] KeyLayout), Sweetroll FM's tracks
    (music/sweetrollfm/*.xwm and music/CREDITS.md, once scripts/encode-music.ps1 made them) into
    Data/Music/AhShitRim/SweetrollFM, the ASI into San Andreas's scripts folder.
    Run scripts/build.ps1 first. Close both games before deploying. -SkseDll deploys another build of the SKSE plugin
    (scripts/load-test.ps1 -Dll compares builds), with its .pdb when one is beside it.
#>
param(
    [ValidateSet('all', 'skse', 'sa')] [string] $Target = 'all',
    [ValidateSet('Release', 'Debug')] [string] $Configuration = 'Release',
    [string] $SkseDll = ''
)

. "$PSScriptRoot/common.ps1"
$config = Get-LocalConfig

function Copy-Built($source, $destDir) {
    if (-not (Test-Path $source)) { throw "$source not found. Run scripts/build.ps1 first." }
    New-Item -ItemType Directory -Force $destDir | Out-Null
    Copy-Item -Force $source $destDir
    Write-Host "Copied $(Split-Path -Leaf $source) -> $destDir"
}

# Copies a built binary and its .pdb, if there is one.
function Copy-WithPdb($binary, $destDir) {
    Copy-Built $binary $destDir
    $pdb = [IO.Path]::ChangeExtension($binary, '.pdb')
    if (Test-Path $pdb) { Copy-Built $pdb $destDir }
}

if ($Target -in 'all', 'skse') {
    $skyrim = Get-RequiredSetting $config 'SkyrimPath'
    $plugins = Join-Path $skyrim 'Data/SKSE/Plugins'
    if ($SkseDll) {
        if ((Split-Path -Leaf $SkseDll) -ne 'AhShitRim.dll') { throw "-SkseDll names an AhShitRim.dll, got $SkseDll." }
        Remove-Item -ErrorAction SilentlyContinue (Join-Path $plugins 'AhShitRim.pdb')  # the build's own, which wouldn't match
        Copy-WithPdb $SkseDll $plugins
    } else {
        Copy-WithPdb (Join-Path $RepoRoot "skse/build/$($Configuration.ToLower())/AhShitRim.dll") $plugins
    }
    $ini = Join-Path $plugins 'AhShitRim.ini'
    # The key layout, the misc quests' odd jobs, the compass and Skyrim's text are the player's choice, and LookReset the plugin's own
    # record: what the ini already has stays.
    $layout = 'Modern'
    $miscPassed = '1'
    $compass = '0'
    $restyle = '1'
    $lookReset = $null   # the plugin's own record that it moved Skyrim's look sliders to the middle once
    if (Test-Path $ini) {
        $kept = Select-String -Path $ini -Pattern '^\s*KeyLayout\s*=\s*(\S+)' | Select-Object -First 1
        if ($kept) { $layout = $kept.Matches[0].Groups[1].Value }
        $kept = Select-String -Path $ini -Pattern '^\s*MiscPassed\s*=\s*(\S+)' | Select-Object -First 1
        if ($kept) { $miscPassed = $kept.Matches[0].Groups[1].Value }
        $kept = Select-String -Path $ini -Pattern '^\s*Compass\s*=\s*(\S+)' | Select-Object -First 1
        if ($kept) { $compass = $kept.Matches[0].Groups[1].Value }
        $kept = Select-String -Path $ini -Pattern '^\s*RestyleSkyrimText\s*=\s*(\S+)' | Select-Object -First 1
        if ($kept) { $restyle = $kept.Matches[0].Groups[1].Value }
        $kept = Select-String -Path $ini -Pattern '^\s*LookReset\s*=\s*(\S+)' | Select-Object -First 1
        if ($kept) { $lookReset = $kept.Matches[0].Groups[1].Value }
    }
    $lookLines = if ($lookReset) { @('; 1: AhShitRim has moved Skyrim''s Look Sensitivity sliders to their middle once (never again)', "LookReset=$lookReset") } else { @() }
    Set-Content -Path $ini -Encoding ascii -Value (@(
        '[SanAndreas]', "Path=$(Get-RequiredSetting $config 'SaPath')", '',
        '[Input]', '; Modern (Shift sprints, Space jumps) or Classic (San Andreas''s own PC keys: Space sprints, Shift jumps)', "KeyLayout=$layout") + $lookLines + @('',
        '[Missions]', '; 1: a Miscellaneous quest done shows MISSION PASSED! with the jingle, as San Andreas''s odd jobs do; 0: Skyrim''s own', "MiscPassed=$miscPassed", '',
        '[Hud]', '; 1 keeps Skyrim''s compass up beside San Andreas''s radar while CJ has the player', "Compass=$compass",
        '; 1: Skyrim''s subtitles, location names, quest titles and notifications in San Andreas''s style and font while CJ has the player; 0: Skyrim''s own HUD and font, by Skyrim''s own subtitle settings', "RestyleSkyrimText=$restyle"))
    Write-Host "Wrote $ini (KeyLayout=$layout, MiscPassed=$miscPassed, Compass=$compass, RestyleSkyrimText=$restyle)"

    # Sweetroll FM's tracks, the same layout as the release.
    $tracks = @(Get-ChildItem -ErrorAction SilentlyContinue (Join-Path $RepoRoot 'music/sweetrollfm/*.xwm'))
    if ($tracks.Count -gt 0) {
        $station = Join-Path $skyrim 'Data/Music/AhShitRim/SweetrollFM'
        New-Item -ItemType Directory -Force $station | Out-Null
        Copy-Item -Force (@($tracks.FullName) + (Join-Path $RepoRoot 'music/CREDITS.md')) $station
        Write-Host "Copied $($tracks.Count) Sweetroll FM tracks -> $station"
    } else {
        Write-Host 'No Sweetroll FM tracks in music/sweetrollfm (scripts/encode-music.ps1 makes them): it stays silent.'
    }
}

if ($Target -in 'all', 'sa') {
    $sa = Get-RequiredSetting $config 'SaPath'
    if (-not (Test-Path (Join-Path $sa 'gta_sa.exe'))) { throw "gta_sa.exe not found in SaPath ($sa)." }
    Copy-WithPdb (Join-Path $RepoRoot "sa/build/$Configuration/AhShitRim.asi") (Join-Path $sa 'scripts')
}
