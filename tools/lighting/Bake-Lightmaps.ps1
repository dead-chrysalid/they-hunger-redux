<#
.SYNOPSIS
    Rebakes the hybrid renderer's lightmaps (rt/scenes/<map>/<map>.lightmap) of a runtime, unattended.

.DESCRIPTION
    Launches the game once, loads every map, runs the in-engine bake (rt_lightmap_bake) to the
    requested sample count and moves on. The user's rt.cfg is restored afterwards. Reports, per map,
    whether the engine log says the bake was saved.

.EXAMPLE
    .\tools\lighting\Bake-Lightmaps.ps1 -Runtime work\lighting -Maps they4,they17
#>
param(
    [Parameter(Mandatory)][string]$Runtime,
    [Parameter(Mandatory)][string[]]$Maps,
    [int]$Samples = 512,
    [int]$TimeoutSeconds = 1800
)

$ErrorActionPreference = 'Stop'
$Runtime = (Resolve-Path -LiteralPath $Runtime).ProviderPath
$exe = Join-Path $Runtime 'rt_bin\xash3d.exe'
if (Get-Process xash3d -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $exe }) { throw "The game is running in $Runtime" }
$Maps = @($Maps | ForEach-Object { $_ -split ',' } | Where-Object { $_ })

$lines = [Collections.Generic.List[string]]::new()
foreach ($l in 'sv_cheats 1', 'rt_vsync 0', 'fps_max 1000', 'rt_hybrid 1', 'rt_hybrid_indirect 2',
                'rt_lightmap_bake 0', "rt_lightmap_samples $Samples", 'hud_draw 0',
                # every brush entity in the scene, not only those the player sees: otherwise bake
                # rays leak through missing walls and roofs and pick up sky light
                'sv_novis 1') { $lines.Add($l) }
foreach ($m in $Maps) {
    $lines.Add("map $m")
    $lines.Add("@waitmap $m")
    $lines.Add('@wait 120')
    $lines.Add('god')
    $lines.Add('notarget')
    $lines.Add('rt_lightmap_bake 1')
    $lines.Add("@wait $($Samples + 60)")
    $lines.Add('rt_lightmap_bake 0')
    $lines.Add('@wait 5')
}
$lines.Add('sv_novis 0')
$lines.Add('quit')

$script = Join-Path $Runtime 'HungerRedux\bake_script.txt'
[IO.File]::WriteAllLines($script, $lines)
[IO.File]::WriteAllLines((Join-Path $Runtime 'HungerRedux\bake_auto.cfg'), @("rt_bench_run `"$($script.Replace('\', '/'))`""))

$logFile = Join-Path $Runtime 'engine.log'
if (Test-Path -LiteralPath $logFile) { Remove-Item -LiteralPath $logFile }
$rtCfg = Join-Path $Runtime 'HungerRedux\rt.cfg'
$cfgBackup = if (Test-Path -LiteralPath $rtCfg) { [IO.File]::ReadAllBytes($rtCfg) } else { $null }
$args = @('-game', 'HungerRedux', '-windowed', '-width', 1280, '-height', 720, '-console', '-log', '+exec', 'bake_auto.cfg')
$process = Start-Process -FilePath $exe -WorkingDirectory $Runtime -ArgumentList $args -PassThru
try {
    if (-not $process.WaitForExit($TimeoutSeconds * 1000)) { Stop-Process -Id $process.Id -Force; throw "Bake timed out after $TimeoutSeconds s" }
}
finally {
    if ($null -ne $cfgBackup) { $process.WaitForExit(10000) | Out-Null; [IO.File]::WriteAllBytes($rtCfg, $cfgBackup) }
}

$log = if (Test-Path -LiteralPath $logFile) { Get-Content -LiteralPath $logFile } else { @() }
foreach ($m in $Maps) {
    $saved = $log | Select-String -SimpleMatch "saved to" | Where-Object { $_.Line -match "[\\/]$m\.lightmap" }
    if ($saved) { "{0,-8} baked" -f $m } else { "{0,-8} NOT SAVED (see $logFile)" -f $m }
}
