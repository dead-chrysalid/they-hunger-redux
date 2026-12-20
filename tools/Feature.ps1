<#
.SYNOPSIS
    Feature worktree & runtime manager for They Hunger Redux.

.DESCRIPTION
    Single source of truth for the active dev runtime and component worktrees
    (stored in work/active-feature.json).

    Subcommands:
      status                                         Show active feature, branches, and dirty state
      use    -Name <feat>                            Switch active-feature.json to an existing feature
      new    -Name <feat> [-From <base>]             Branch from active (or -From) feature & create work/<feat> runtime
             [-Components rtgl1,engine,mainui] [-IncludeDirty]
      build  [-Name <feat>] [-Components ...]        Build requested components and deploy to the feature runtime
      deploy [-Name <feat>]                          Copy already-built DLLs and .spv shaders to the feature runtime

.EXAMPLE
    powershell -NoProfile -ExecutionPolicy Bypass -File tools\Feature.ps1 status
    powershell -NoProfile -ExecutionPolicy Bypass -File tools\Feature.ps1 new -Name fog-fix -Components rtgl1,engine
    powershell -NoProfile -ExecutionPolicy Bypass -File tools\Feature.ps1 build -Components rtgl1
#>
param(
    [Parameter(Mandatory, Position = 0)]
    [ValidateSet('status', 'use', 'new', 'build', 'deploy')]
    [string]$Action,

    [string]$Name = '',
    [string]$From = '',
    [string[]]$Components = @('rtgl1', 'engine'),
    [switch]$IncludeDirty
)

$ErrorActionPreference = 'Stop'
$RepoRoot   = Split-Path -Parent $PSScriptRoot
$WorkRoot   = Join-Path $RepoRoot 'work'
$StateFile  = Join-Path $WorkRoot 'active-feature.json'
$MSBuildExe = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\MSBuild\Current\Bin\MSBuild.exe'

function Read-ActiveState {
    if (-not (Test-Path -LiteralPath $StateFile)) {
        throw "Missing $StateFile. Run 'Feature.ps1 use -Name <existing>' to initialize."
    }
    return (Get-Content -LiteralPath $StateFile -Raw | ConvertFrom-Json)
}

function Write-ActiveState($obj) {
    $json = $obj | ConvertTo-Json -Depth 6
    Set-Content -LiteralPath $StateFile -Value $json -Encoding UTF8
}

function Get-RepoForComponent([string]$comp) {
    return (Join-Path $RepoRoot "repos\$comp")
}

function Get-WorktreeStatus([string]$relPath) {
    $abs = Join-Path $RepoRoot $relPath
    if (-not (Test-Path -LiteralPath $abs)) { return @{ exists = $false } }
    $branch = (git -C $abs rev-parse --abbrev-ref HEAD 2>$null)
    $rev    = (git -C $abs rev-parse --short HEAD 2>$null)
    # Ignore submodule dirty indicator on 3rdparty/mainui inside engine worktree
    $dirtyLines = @(git -C $abs status --porcelain --ignore-submodules=all 2>$null | Where-Object { $_ -ne '' })
    return @{
        exists = $true
        path   = $abs
        branch = $branch
        rev    = $rev
        dirty  = $dirtyLines.Count
    }
}

function New-Junction([string]$linkPath, [string]$targetPath) {
    if (Test-Path -LiteralPath $linkPath) { return }
    cmd /c mklink /J "`"$linkPath`"" "`"$targetPath`"" | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "Failed to create junction $linkPath -> $targetPath" }
}

function Resolve-JunctionTarget([string]$path) {
    $item = Get-Item -LiteralPath $path -ErrorAction SilentlyContinue
    if ($item -and $item.LinkType -eq 'Junction' -and $item.Target) {
        if ($item.Target -is [array]) { return $item.Target[0] }
        return $item.Target
    }
    return $path
}

function Invoke-Status {
    $st = Read-ActiveState
    Write-Host "Active feature : $($st.name)"
    Write-Host "Runtime        : $($st.runtime) (base: $($st.base))"
    Write-Host "Components:"
    foreach ($prop in $st.components.PSObject.Properties) {
        $c    = $prop.Name
        $info = $prop.Value
        $ws   = Get-WorktreeStatus $info.worktree
        if (-not $ws.exists) {
            Write-Host ("  {0,-8} {1,-24} [MISSING]" -f $c, $info.worktree)
        } else {
            $flag = if ($ws.dirty -gt 0) { "DIRTY ($($ws.dirty) files)" } else { "clean" }
            Write-Host ("  {0,-8} {1,-24} branch={2,-18} @{3}  [{4}]" -f $c, $info.worktree, $ws.branch, $ws.rev, $flag)
        }
    }
}

function Invoke-Use {
    if (-not $Name) { throw "Specify -Name <feature>" }
    $rtRel = "work/$Name"
    $rtAbs = Join-Path $RepoRoot $rtRel
    if (-not (Test-Path -LiteralPath $rtAbs)) { throw "Runtime folder does not exist: $rtAbs" }

    $prev = if (Test-Path -LiteralPath $StateFile) { Read-ActiveState } else { $null }
    $comps = [ordered]@{}
    foreach ($c in @('rtgl1', 'engine', 'mainui', 'sdk')) {
        $cand = "work/$Name-$c"
        if (Test-Path -LiteralPath (Join-Path $RepoRoot $cand)) {
            $ws = Get-WorktreeStatus $cand
            $comps[$c] = [ordered]@{ worktree = $cand; branch = $ws.branch }
        } elseif ($prev -and $prev.components.$c) {
            $comps[$c] = [ordered]@{ worktree = $prev.components.$c.worktree; branch = $prev.components.$c.branch }
        }
    }
    $newState = [ordered]@{
        name       = $Name
        runtime    = $rtRel
        base       = if ($prev) { $prev.name } else { '' }
        components = $comps
    }
    Write-ActiveState $newState
    Write-Host "Switched active feature to '$Name'."
    Invoke-Status
}

function Invoke-New {
    if (-not $Name) { throw "Specify -Name <feature>" }
    $baseState = Read-ActiveState
    $baseName  = if ($From) { $From } else { $baseState.name }
    $baseRt    = Join-Path $WorkRoot $baseName
    if (-not (Test-Path -LiteralPath $baseRt)) { throw "Base runtime not found: $baseRt" }

    $newRtRel = "work/$Name"
    $newRtAbs = Join-Path $RepoRoot $newRtRel
    if (Test-Path -LiteralPath $newRtAbs) { throw "Runtime already exists: $newRtAbs" }

    # Check base worktrees for uncommitted changes before branching
    foreach ($c in $Components) {
        $baseComp = $baseState.components.$c
        if ($baseComp) {
            $ws = Get-WorktreeStatus $baseComp.worktree
            if ($ws.exists -and $ws.dirty -gt 0 -and -not $IncludeDirty) {
                throw "Base worktree '$($baseComp.worktree)' has $($ws.dirty) uncommitted files. Commit them first or pass -IncludeDirty to carry them over."
            }
        }
    }

    # Create component worktrees branched from base feature HEAD
    $newComps = [ordered]@{}
    foreach ($c in @('rtgl1', 'engine', 'mainui', 'sdk')) {
        $baseComp = $baseState.components.$c
        if ($Components -contains $c) {
            $wtRel  = "work/$Name-$c"
            $wtAbs  = Join-Path $RepoRoot $wtRel
            $repo   = Get-RepoForComponent $c
            $startRef = 'HEAD'
            if ($baseComp) {
                $ws = Get-WorktreeStatus $baseComp.worktree
                if ($ws.exists) { $startRef = $ws.rev }
            }
            if (Test-Path -LiteralPath $wtAbs) { throw "Worktree already exists: $wtAbs" }

            Write-Host "Creating worktree $wtRel on branch '$Name' from $startRef..."
            $branchExists = (git -C $repo rev-parse --verify "refs/heads/$Name" 2>$null)
            if ($branchExists) {
                git -C $repo worktree add $wtAbs $Name
            } else {
                git -C $repo worktree add -b $Name $wtAbs $startRef
            }
            if ($LASTEXITCODE -ne 0) { throw "git worktree add failed for $c" }

            if ($IncludeDirty -and $baseComp) {
                $baseAbs = Join-Path $RepoRoot $baseComp.worktree
                $patchFile = Join-Path $env:TEMP "feature-$Name-$c.patch"
                git -C $baseAbs diff --ignore-submodules=all --output="$patchFile"
                if ((Test-Path -LiteralPath $patchFile) -and (Get-Item $patchFile).Length -gt 0) {
                    Write-Host "Applying uncommitted diff from $($baseComp.worktree) to $wtRel..."
                    git -C $wtAbs apply "$patchFile"
                }
            }
            $newComps[$c] = [ordered]@{ worktree = $wtRel; branch = $Name }
        } elseif ($baseComp) {
            $newComps[$c] = [ordered]@{ worktree = $baseComp.worktree; branch = $baseComp.branch }
        }
    }

    # Wire mainui junction inside new engine worktree if both exist
    if (($Components -contains 'engine') -and $newComps.Contains('mainui')) {
        $engMainUi = Join-Path $RepoRoot "$($newComps['engine'].worktree)\3rdparty\mainui"
        $targetUi  = Join-Path $RepoRoot $newComps['mainui'].worktree
        if (Test-Path -LiteralPath $engMainUi) { Remove-Item -LiteralPath $engMainUi -Recurse -Force }
        New-Junction $engMainUi $targetUi

        $miniutlDst = Join-Path $targetUi 'miniutl'
        $miniutlSrc = Join-Path $WorkRoot 'inventory-mainui\miniutl'
        if (-not (Test-Path -LiteralPath $miniutlDst) -and (Test-Path -LiteralPath $miniutlSrc)) {
            New-Junction $miniutlDst $miniutlSrc
        }
    }

    # Assemble new runtime directory (junction content, copy binaries/shaders)
    Write-Host "Assembling runtime $newRtRel from $baseName..."
    New-Item -ItemType Directory -Path $newRtAbs | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $newRtAbs 'rt') | Out-Null

    foreach ($topDir in @('HungerRedux', 'valve')) {
        $src = Join-Path $baseRt $topDir
        if (Test-Path -LiteralPath $src) {
            New-Junction (Join-Path $newRtAbs $topDir) (Resolve-JunctionTarget $src)
        }
    }
    foreach ($rtDir in @('data', 'mat', 'scenes', 'editor-backups')) {
        $src = Join-Path $baseRt "rt\$rtDir"
        if (Test-Path -LiteralPath $src) {
            New-Junction (Join-Path $newRtAbs "rt\$rtDir") (Resolve-JunctionTarget $src)
        }
    }

    Copy-Item -Path (Join-Path $baseRt 'rt_bin') -Destination (Join-Path $newRtAbs 'rt_bin') -Recurse -Force
    Copy-Item -Path (Join-Path $baseRt 'rt\shaders') -Destination (Join-Path $newRtAbs 'rt\shaders') -Recurse -Force
    Get-ChildItem -LiteralPath $baseRt -File | Where-Object { $_.Name -ne 'engine.log' } | ForEach-Object {
        Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $newRtAbs $_.Name) -Force
    }
    Get-ChildItem -LiteralPath (Join-Path $baseRt 'rt') -File | ForEach-Object {
        Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $newRtAbs "rt\$($_.Name)") -Force
    }

    $newState = [ordered]@{
        name       = $Name
        runtime    = $newRtRel
        base       = $baseName
        components = $newComps
    }
    Write-ActiveState $newState
    Write-Host "Created and activated feature '$Name'."
    Invoke-Status
}

function Invoke-Build {
    $st = Read-ActiveState
    if ($Name -and $Name -ne $st.name) {
        throw "Active feature is '$($st.name)', not '$Name'. Run 'Feature.ps1 use -Name $Name' first."
    }

    $rtglPath   = Join-Path $RepoRoot $st.components.rtgl1.worktree
    $enginePath = Join-Path $RepoRoot $st.components.engine.worktree

    if ($Components -contains 'rtgl1') {
        $buildDir = Join-Path $rtglPath 'Build\x64-Release'
        if (-not (Test-Path -LiteralPath (Join-Path $buildDir 'CMakeCache.txt'))) {
            Write-Host "Configuring RTGL1 in $buildDir..."
            $deps = Join-Path $RepoRoot 'dependencies'
            & cmake -S $rtglPath -B $buildDir -G 'Visual Studio 17 2022' -A x64 `
                '-DCMAKE_POLICY_VERSION_MINIMUM=3.5' `
                '-DRG_WITH_SURFACE_WIN32=ON' `
                '-DRG_WITH_AMD_FSR=ON' `
                "-DRG_FFX_SDK_PATH=$($deps -replace '\\','/')/FidelityFX-SDK-v2.4.0" `
                '-DRG_WITH_NVIDIA_NRD=ON' `
                "-DRG_NRD_SDK_PATH=$($deps -replace '\\','/')/NRD-v4.18.0" `
                '-DRG_WITH_NVIDIA_SHARC=ON' `
                "-DRG_SHARC_SDK_PATH=$($deps -replace '\\','/')/SHARC-v1.6.5.0" `
                '-DRG_WITH_SHADERS=ON' `
                '-DRG_WITH_IMGUI=ON' `
                '-DRG_WITH_EXPORTS=ON'
            if ($LASTEXITCODE -ne 0) { throw 'RTGL1 CMake configure failed' }
        }
        Write-Host "Building RayTracedGL1 + Shaders..."
        & cmake --build $buildDir --config Release --target RayTracedGL1
        if ($LASTEXITCODE -ne 0) { throw 'RTGL1 build failed' }
        Copy-Item (Join-Path $buildDir 'Release\RayTracedGL1.dll'), (Join-Path $buildDir 'Release\RayTracedGL1.lib') $buildDir -Force
    }

    if ($Components -contains 'engine') {
        Write-Host "Building ref_gl..."
        & $MSBuildExe (Join-Path $enginePath 'ref\gl\ref_gl.vcxproj') /p:Configuration=Release /p:Platform=x64 "/p:RTGL1_SDK_PATH=$rtglPath" /m /nologo /v:m
        if ($LASTEXITCODE -ne 0) { throw 'ref_gl build failed' }
    }

    if ($Components -contains 'mainui') {
        Write-Host "Building menu.dll..."
        & $MSBuildExe (Join-Path $enginePath '3rdparty\mainui\menu.vcxproj') /p:Configuration=Release /p:Platform=x64 /m /nologo /v:m
        if ($LASTEXITCODE -ne 0) { throw 'menu.dll build failed' }
    }

    Invoke-Deploy
}

function Invoke-Deploy {
    $st    = Read-ActiveState
    $rtAbs = Join-Path $RepoRoot $st.runtime
    $rtBin = Join-Path $rtAbs 'rt_bin'
    $rtShd = Join-Path $rtAbs 'rt\shaders'

    if (Get-Process xash3d -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$rtAbs\*" }) {
        throw "xash3d.exe is currently running from $rtAbs. Close it before deploying."
    }

    $rtglPath   = Join-Path $RepoRoot $st.components.rtgl1.worktree
    $enginePath = Join-Path $RepoRoot $st.components.engine.worktree

    $rtglDll = Join-Path $rtglPath 'Build\x64-Release\Release\RayTracedGL1.dll'
    if (Test-Path -LiteralPath $rtglDll) { Copy-Item $rtglDll $rtBin -Force }

    $shdDir = Join-Path $rtglPath 'Build\x64-Release\shaders'
    if (Test-Path -LiteralPath $shdDir) { Copy-Item (Join-Path $shdDir '*.spv') $rtShd -Force }

    foreach ($cand in @((Join-Path $enginePath 'ref\gl\x64\Release\ref_gl.dll'), (Join-Path $enginePath 'x64\Release\ref_gl.dll'))) {
        if (Test-Path -LiteralPath $cand) { Copy-Item $cand $rtBin -Force; break }
    }
    foreach ($cand in @((Join-Path $enginePath 'x64\Release\menu.dll'), (Join-Path $enginePath '3rdparty\mainui\x64\Release\menu.dll'))) {
        if (Test-Path -LiteralPath $cand) { Copy-Item $cand $rtBin -Force; break }
    }

    Write-Host "Deployed binaries and shaders to $($st.runtime)."
}

switch ($Action) {
    'status' { Invoke-Status }
    'use'    { Invoke-Use }
    'new'    { Invoke-New }
    'build'  { Invoke-Build }
    'deploy' { Invoke-Deploy }
}
