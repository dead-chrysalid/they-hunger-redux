# Iterative build of the hybrid branches (work/hybrid-rtgl1, work/hybrid-engine) and copy into runtimes under work/.
# Usage: .\tools\Build-Hybrid.ps1 [-NoRtgl] [-NoEngine] [-Deploy hybrid,hybrid-bench]
param([switch]$NoRtgl, [switch]$NoEngine, [string[]]$Deploy = @('hybrid-bench'))
$ErrorActionPreference = 'Stop'
$R = Split-Path -Parent $PSScriptRoot
$Log = $env:TEMP
if (-not $NoRtgl) {
  cmake --build "$R\work\hybrid-rtgl1\Build\x64-Release" --config Release --target RayTracedGL1 '--' '/m' '/v:minimal' > "$Log\hybrid-rtgl1-build.log" 2>&1
  if ($LASTEXITCODE) { Select-String -Path "$Log\hybrid-rtgl1-build.log" -Pattern 'error' | Select-Object -First 10; throw 'rtgl1 build failed' }
  Copy-Item "$R\work\hybrid-rtgl1\Build\x64-Release\Release\RayTracedGL1.dll","$R\work\hybrid-rtgl1\Build\x64-Release\Release\RayTracedGL1.lib" "$R\work\hybrid-rtgl1\Build\x64-Release\" -Force
}
if (-not $NoEngine) {
  & 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\MSBuild\Current\Bin\MSBuild.exe' "$R\work\hybrid-engine\xash3d-fwgs.sln" /t:ref_gl /p:Configuration=Release /p:Platform=x64 "/p:RTGL1_SDK_PATH=$R\work\hybrid-rtgl1" "/p:XashRtSdl2SdkPath=$R\dependencies\SDL2_VC" /p:XashRtDeployEnabled=false /m /v:minimal > "$Log\hybrid-refgl-build.log" 2>&1
  if ($LASTEXITCODE) { Select-String -Path "$Log\hybrid-refgl-build.log" -Pattern 'error' | Select-Object -First 10; throw 'ref_gl build failed' }
}
foreach ($d in $Deploy) {
  $rt = "$R\work\$d"
  if ($d -eq 'hybrid' -and (Get-Process xash3d -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$rt\*" })) { Write-Warning "game running in $d, skipped"; continue }
  Copy-Item "$R\work\hybrid-rtgl1\Build\x64-Release\Release\RayTracedGL1.dll" "$rt\rt_bin\" -Force
  Copy-Item "$R\work\hybrid-engine\x64\Release\ref_gl.dll" "$rt\rt_bin\" -Force -ErrorAction SilentlyContinue
  Copy-Item "$R\work\hybrid-rtgl1\Build\x64-Release\shaders\*.spv" "$rt\rt\shaders\" -Force
  "deployed $d"
}
