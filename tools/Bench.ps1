<#
.SYNOPSIS
    Repeatable renderer benchmark: fixed camera spots, GPU timings and screenshots.

.DESCRIPTION
    Generates a console script for an assembled runtime, launches the game once,
    visits every spot in bench/spots.json with a renderer-side camera override
    (rt_bench_camera), lets temporal effects settle, records GPU timestamps for a
    fixed number of frames and captures the composed frame as PNG.

    Results: <Output>/<Label>/results.csv and <Output>/<Label>/<spot>.png
    Compare two runs with tools/Compare-Bench.py.

.EXAMPLE
    .\tools\Bench.ps1 -Runtime work\dev -Label fsr4-balanced -Set @{ rt_upscale_fsr2 = 2 }
#>
param(
    [Parameter(Mandatory)][string]$Runtime,
    [Parameter(Mandatory)][string]$Label,
    [hashtable]$Set = @{},
    [string]$Spots = (Join-Path $PSScriptRoot '..\bench\spots.json'),
    [string]$Output = (Join-Path $PSScriptRoot '..\bench\results'),
    [string[]]$Only = @(),
    [int]$Width = 3440,
    [int]$Height = 1440,
    [int]$LoadFrames = 400,
    [int]$SettleFrames = 240,
    [int]$MeasureFrames = 600,
    [int]$TimeoutSeconds = 900,
    # "amplitude,period": sweep the camera yaw (degrees, frames) to measure image quality in motion.
    # Captures land mid-sweep at full speed when (SettleFrames + MeasureFrames) is a multiple of the
    # period, e.g. "10,80" with the defaults (0.5 degrees per frame).
    [string]$Pan = '',
    # "amplitude,period": move the camera sideways (units, frames); reflections smear with translation, not rotation.
    [string]$Strafe = ''
)

$ErrorActionPreference = 'Stop'
$Runtime = (Resolve-Path -LiteralPath $Runtime).ProviderPath
$exe = Join-Path $Runtime 'rt_bin\xash3d.exe'
if (-not (Test-Path -LiteralPath $exe)) { throw "No xash3d.exe in $Runtime\rt_bin" }

$resultDir = Join-Path ([IO.Path]::GetFullPath($Output)) $Label
if (Test-Path -LiteralPath $resultDir) { throw "Result folder already exists: $resultDir (choose another -Label)" }
New-Item -ItemType Directory -Path $resultDir | Out-Null

$spotList = @((Get-Content -LiteralPath $Spots -Raw | ConvertFrom-Json).spots)
if ($Only.Count -gt 0) { $spotList = @($spotList | Where-Object { $Only -contains $_.name }) }
if ($spotList.Count -eq 0) { throw 'No spots selected.' }

$fwd = { param($p) $p.Replace('\', '/') }
$csv = & $fwd (Join-Path $resultDir 'results.csv')
$config = ($Set.GetEnumerator() | Sort-Object Name | ForEach-Object { "$($_.Name)=$($_.Value)" }) -join ';'
if ($Pan) { $config = (@($config, "pan=$($Pan.Replace(',', 'x'))") | Where-Object { $_ }) -join ';' }
if ($Strafe) { $config = (@($config, "strafe=$($Strafe.Replace(',', 'x'))") | Where-Object { $_ }) -join ';' }
if (-not $config) { $config = 'default' }

$lines = [Collections.Generic.List[string]]::new()
$lines.Add('sv_cheats 1')
$lines.Add('rt_vsync 0')
# settings persist in rt.cfg: pin everything a run may toggle, -Set overrides below
$lines.Add('rt_framegen 0')
$lines.Add('rt_denoiser 1')
$lines.Add('rt_sharc 0')
$lines.Add('rt_retro 1')
$lines.Add('rt_retro_texel_light 0')
$lines.Add('rt_retro_roughness 0.68')
$lines.Add('rt_light_direct_mult 1')
$lines.Add('rt_light_indirect_mult 1')
$lines.Add('rt_debug_show 0')
$lines.Add('rt_light_poly_spot 2')
$lines.Add('rt_retro_texel_normal 4')
$lines.Add('rt_ao 1')
$lines.Add('rt_ao_radius 10')
$lines.Add('rt_retro_texel_shade 0.3')
$lines.Add('rt_volume_lights 2')
$lines.Add('rt_volume_noise 0.5')
$lines.Add('rt_volume_noise_scale 0.01')
$lines.Add('rt_volume_noise_speed 0.05')
$lines.Add('rt_volume_type 1')
$lines.Add('rt_volume_scatter 1')
$lines.Add('rt_volume_ambient 0.5')
$lines.Add('rt_volume_lintensity 1')
$lines.Add('rt_volume_lassymetry 0.75')
$lines.Add('rt_volume_far 1000')
$lines.Add('rt_volume_illumgrid 0')
$lines.Add('rt_volume_history 8')
$lines.Add('rt_look 0')
$lines.Add('rt_light_radius 0.02')
$lines.Add('rt_light_s 1000')
$lines.Add('rt_tnmp_ev100_min 0')
$lines.Add('rt_tnmp_ev100_max 7.7')
$lines.Add('fps_max 1000')
$lines.Add('hud_draw 0')
$lines.Add('crosshair 0')
$lines.Add('r_drawviewmodel 0')
# the camera is moved, not the player: send every entity, not only those visible from the player
$lines.Add('sv_novis 1')
foreach ($entry in $Set.GetEnumerator()) { $lines.Add("$($entry.Name) `"$($entry.Value)`"") }

# '@wait N' / '@waitmap X' are executed by the renderer (rt_bench_run) and count
# only frames rendered inside a loaded, connected map.
$currentMap = $null
foreach ($spot in $spotList) {
    if ($spot.map -ne $currentMap) {
        $lines.Add("map $($spot.map)")
        $lines.Add("@waitmap $($spot.map)")
        $lines.Add("@wait $LoadFrames")
        $lines.Add('god')
        $lines.Add('notarget')
        $currentMap = $spot.map
    }
    $c = $spot.camera
    $lines.Add("rt_bench_camera $($c[0]) $($c[1]) $($c[2]) $($c[3]) $($c[4]) $($c[5])")
    if ($Pan) { $lines.Add("rt_bench_pan $($Pan.Replace(',', ' '))") }
    if ($Strafe) { $lines.Add("rt_bench_strafe $($Strafe.Replace(',', ' '))") }
    $lines.Add("@wait $SettleFrames")
    $lines.Add("rt_bench_begin $($spot.name)")
    $lines.Add("@wait $MeasureFrames")
    $lines.Add("rt_bench_end `"$csv`" `"$config`"")
    $lines.Add("rt_bench_capture `"$(& $fwd (Join-Path $resultDir "$($spot.name).png"))`"")
    $lines.Add('@wait 10')
    if ($Pan) { $lines.Add('rt_bench_pan 0 0') }
    if ($Strafe) { $lines.Add('rt_bench_strafe 0 0') }
}
$lines.Add('rt_bench_upscaler')
$lines.Add('rt_bench_camera off')
$lines.Add('@wait 5')
$lines.Add('quit')

$scriptPath = Join-Path $resultDir 'script.txt'
[IO.File]::WriteAllLines($scriptPath, $lines)
$cfgName = 'bench_auto.cfg'
[IO.File]::WriteAllLines((Join-Path $Runtime "HungerRedux\$cfgName"), @("rt_bench_run `"$(& $fwd $scriptPath)`""))

$logFile = Join-Path $Runtime 'engine.log'
if (Test-Path -LiteralPath $logFile) { Remove-Item -LiteralPath $logFile }

$arguments = @('-game', 'HungerRedux', '-windowed', '-width', $Width, '-height', $Height, '-console', '-log', '+exec', $cfgName)
# the engine saves cvars to rt.cfg on quit: restore the user's settings afterwards
$rtCfg = Join-Path $Runtime 'HungerRedux\rt.cfg'
$rtCfgBackup = if (Test-Path -LiteralPath $rtCfg) { [IO.File]::ReadAllBytes($rtCfg) } else { $null }
$process = Start-Process -FilePath $exe -WorkingDirectory $Runtime -ArgumentList $arguments -PassThru
try {
    if (-not $process.WaitForExit($TimeoutSeconds * 1000)) {
        Stop-Process -Id $process.Id -Force
        throw "Benchmark timed out after $TimeoutSeconds s"
    }
}
finally {
    if ($null -ne $rtCfgBackup) { $process.WaitForExit(10000) | Out-Null; [IO.File]::WriteAllBytes($rtCfg, $rtCfgBackup) }
    if (Test-Path -LiteralPath $logFile) { Copy-Item -LiteralPath $logFile -Destination (Join-Path $resultDir 'engine.log') }
}

if (-not (Test-Path -LiteralPath $csv)) { throw "No results written; see $resultDir\engine.log" }
$rows = @(Import-Csv -LiteralPath $csv)
$upscaler = (Select-String -LiteralPath (Join-Path $resultDir 'engine.log') -Pattern '^.*upscaler: (.*)$' | Select-Object -Last 1).Matches.Groups[1].Value
[ordered]@{
    label    = $Label
    config   = $config
    upscaler = $upscaler
    spots    = $rows.Count
    exitCode = $process.ExitCode
    results  = $resultDir
} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $resultDir 'run.json')
$rows | Format-Table label, map, frames, gpu_avg_ms, gpu_p99_ms, lighting_avg_ms, upscale_avg_ms, post_avg_ms -AutoSize | Out-String
"upscaler: $upscaler"
