<#
Rebuild view models from the roster and copy them into a runtime.

  .\tools\viewmodels\Update-Weapon.ps1 v_fireaxe            # build + copy to work\inventory
  .\tools\viewmodels\Update-Weapon.ps1 v_fireaxe -Blend     # also regenerate the Blender alignment scene

The Blender scenes (repos\content\.workspace\modelsrc\viewmodels\align\<name>.blend) save hand-set
arm bones into the roster ("arm_overrides"); this bakes them into the model.
#>
param(
    [Parameter(Mandatory)][string[]]$Weapon,
    [string]$Runtime = "work\inventory",
    [switch]$Blend
)
$ErrorActionPreference = "Stop"
$repo = Resolve-Path "$PSScriptRoot\..\.."
$src = Join-Path $repo "repos\content\.workspace\modelsrc\viewmodels"
$roster = Join-Path $src "roster.json"
$blender = "D:\Modding\theyhunger\Blender 5.2.2\blender.exe"
$names = $Weapon | ForEach-Object { if ($_ -like "*.mdl") { $_ } else { "$_.mdl" } }

python (Join-Path $PSScriptRoot "build.py") $roster --only @names
if ($LASTEXITCODE) { throw "build failed" }
$dest = Join-Path $repo "$Runtime\HungerRedux\models\weapons\view"
foreach ($n in $names) {
    Copy-Item (Join-Path $repo "repos\content\HungerRedux\models\weapons\view\$n") $dest -Force
    Write-Host "copied $n to $dest"
    if ($Blend) {
        $out = Join-Path $src ("align\" + [IO.Path]::ChangeExtension($n, ".blend"))
        $ErrorActionPreference = "Continue"  # Blender prints add-on noise on stderr
        & $blender -b -P (Join-Path $PSScriptRoot "blend_baked.py") -- $roster $n $out 2>&1 |
            Select-String "^wrote" | ForEach-Object { $_.Line }
    }
}
