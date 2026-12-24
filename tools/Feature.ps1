<#
.SYNOPSIS
    Features of They Hunger Redux: one git worktree with all the code, one runnable game.

.DESCRIPTION
    A feature <name> is the branch <name>, checked out in work/<name>-src, and the
    game in work/<name>. work/active-feature.json says which one is active.

    Subcommands:
      status                                  Show the active feature and what is uncommitted
      use    -Name <feat>                     Make an existing feature the active one
      new    -Name <feat> [-IncludeDirty]     Branch from the active feature and set up its game
      build  [-Components rtgl1,engine,mainui,sdk] [-NoDeploy] [-Source work\<other>-src]
                                              Build (default: everything) and deploy into the active game
      deploy                                  Copy what is already built into the active game

.EXAMPLE
    powershell -NoProfile -ExecutionPolicy Bypass -File tools\Feature.ps1 status
    powershell -NoProfile -ExecutionPolicy Bypass -File tools\Feature.ps1 new -Name fog-fix
    powershell -NoProfile -ExecutionPolicy Bypass -File tools\Feature.ps1 build -Components sdk
#>
param(
    [Parameter(Mandatory, Position = 0)]
    [ValidateSet('status', 'use', 'new', 'build', 'deploy')]
    [string]$Action,

    [string]$Name = '',
    [string[]]$Components = @('rtgl1', 'engine', 'mainui', 'sdk'),
    [switch]$IncludeDirty,
    [switch]$NoDeploy,
    [switch]$Rebuild,
    # build another worktree than that of the active feature. Never deploys
    [string]$Source = ''
)

$ErrorActionPreference = 'Stop'
# several people build at the same time beside tests and somebody who plays: whatever else runs goes first
(Get-Process -Id $PID).PriorityClass = 'Idle'
# the main checkout holds work/, dependencies/ and repos/content, also when this runs from a worktree
$RepoRoot   = Split-Path -Parent (git -C $PSScriptRoot rev-parse --path-format=absolute --git-common-dir)
$RepoRoot   = [IO.Path]::GetFullPath($RepoRoot)
$WorkRoot   = Join-Path $RepoRoot 'work'
$StateFile  = Join-Path $WorkRoot 'active-feature.json'
$MSBuildExe = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\MSBuild\Current\Bin\MSBuild.exe'
$VcVarsBat  = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat'

# PowerShell -File passes "-Components a,b,c" as a single string; split and validate strictly.
$ValidComponents = @('rtgl1', 'engine', 'mainui', 'sdk')
$Components = @($Components | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim().ToLowerInvariant() } | Where-Object { $_ -ne '' } | Select-Object -Unique)
foreach ($c in $Components) {
    if ($ValidComponents -notcontains $c) {
        throw "Unknown component '$c'. Valid components: $($ValidComponents -join ', ')"
    }
}

function Invoke-MsBuild([string]$ProjectPath, [string[]]$ExtraArgs = @(), [switch]$UseMP) {
    $argStr = ($ExtraArgs -join ' ')
    $mpPrefix = if ($UseMP) { 'set CL=/MP && ' } else { '' }
    $cmd = "call `"$VcVarsBat`" >nul && ${mpPrefix}msbuild `"$ProjectPath`" /p:Configuration=Release /p:Platform=x64 /nr:false /nologo /v:m $argStr"
    & cmd /c $cmd
    if ($LASTEXITCODE -ne 0) {
        throw "MSBuild failed for $ProjectPath (exit $LASTEXITCODE)"
    }
}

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

function Get-SourceRoot($state) {
    $abs = Join-Path $RepoRoot $state.source
    if (-not (Test-Path -LiteralPath (Join-Path $abs 'engine'))) { throw "No code in $abs" }
    return $abs
}

function Get-DirtyFiles([string]$abs, [string]$folder = '.') {
    return @(git -C $abs status --porcelain -- $folder 2>$null | Where-Object { $_ -ne '' })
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

# MSBuild tracks headers, but not reliably when they are reached through another project's folder
function Test-NewerDirtyHeaders([string[]]$folders, [string]$outputDll) {
    if (-not (Test-Path -LiteralPath $outputDll)) { return $false }
    $dllTime = (Get-Item -LiteralPath $outputDll).LastWriteTime
    foreach ($folder in $folders) {
        foreach ($line in (Get-DirtyFiles $folder)) {
            $full = Join-Path $SourceRoot $line.Substring(3).Trim('"')
            if ($full -match '\.(h|hpp|inl)$' -and (Test-Path -LiteralPath $full) -and
                (Get-Item -LiteralPath $full).LastWriteTime -gt $dllTime) { return $true }
        }
    }
    return $false
}

function Invoke-Status {
    $st  = Read-ActiveState
    $src = Get-SourceRoot $st
    Write-Host "Active feature : $($st.name)"
    Write-Host "Game           : $($st.runtime) (from: $($st.base))"
    Write-Host "Code           : $($st.source)  branch=$(git -C $src rev-parse --abbrev-ref HEAD) @$(git -C $src rev-parse --short HEAD)"
    $dirty = Get-DirtyFiles $src
    if ($dirty.Count -eq 0) { Write-Host 'Uncommitted    : nothing' }
    else {
        Write-Host "Uncommitted    : $($dirty.Count) files"
        $dirty | ForEach-Object { $_.Substring(3).Trim('"').Split('/')[0] } | Group-Object | ForEach-Object {
            Write-Host ("  {0,-10} {1}" -f $_.Name, $_.Count)
        }
    }
    $others = Get-ChildItem -LiteralPath $WorkRoot -Directory | Where-Object {
        (Test-Path -LiteralPath (Join-Path $_.FullName '.git')) -and $_.FullName -ne [IO.Path]::GetFullPath($src)
    }
    foreach ($o in $others) {
        $n = @(git -C $o.FullName status --porcelain --ignore-submodules=all 2>$null | Where-Object { $_ -ne '' }).Count
        if ($n -gt 0) { Write-Host "  ! work/$($o.Name) has $n uncommitted files" -ForegroundColor Yellow }
    }
}

function Invoke-Use {
    if (-not $Name) { throw 'Specify -Name <feature>' }
    if (-not (Test-Path -LiteralPath (Join-Path $WorkRoot $Name))) { throw "No game in work/$Name" }
    $source = "work/$Name-src"
    if (-not (Test-Path -LiteralPath (Join-Path $RepoRoot $source))) {
        throw "No code in $source. Features from before the repositories were joined have none; see docs/monorepo.md."
    }
    $prev = if (Test-Path -LiteralPath $StateFile) { (Read-ActiveState).name } else { '' }
    Write-ActiveState ([ordered]@{ name = $Name; runtime = "work/$Name"; base = $prev; source = $source })
    Invoke-Status
}

function Invoke-New {
    if (-not $Name) { throw 'Specify -Name <feature>' }
    $baseState = Read-ActiveState
    $baseName  = $baseState.name
    $baseRt    = Join-Path $RepoRoot $baseState.runtime
    $baseSrc   = Get-SourceRoot $baseState

    $newRtRel = "work/$Name"
    $newRtAbs = Join-Path $RepoRoot $newRtRel
    $newSrcRel = "work/$Name-src"
    $newSrcAbs = Join-Path $RepoRoot $newSrcRel
    foreach ($p in $newRtAbs, $newSrcAbs) { if (Test-Path -LiteralPath $p) { throw "Already exists: $p" } }

    $dirty = Get-DirtyFiles $baseSrc
    if ($dirty.Count -gt 0 -and -not $IncludeDirty) {
        throw "$($baseState.source) has $($dirty.Count) uncommitted files. Commit them first, or pass -IncludeDirty to carry them over."
    }

    git -C $baseSrc worktree add -b $Name $newSrcAbs HEAD
    if ($LASTEXITCODE -ne 0) { throw 'git worktree add failed' }
    if ($dirty.Count -gt 0) {
        $patchFile = Join-Path $env:TEMP "feature-$Name.patch"
        git -C $baseSrc diff HEAD --binary --output="$patchFile"
        if ((Get-Item -LiteralPath $patchFile).Length -gt 0) {
            git -C $newSrcAbs apply "$patchFile"
            if ($LASTEXITCODE -ne 0) { throw "Could not carry over the uncommitted changes; they are in $patchFile" }
        }
        foreach ($f in (git -C $baseSrc -c core.quotepath=off ls-files --others --exclude-standard)) {
            $to = Join-Path $newSrcAbs $f
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $to) | Out-Null
            Copy-Item -LiteralPath (Join-Path $baseSrc $f) -Destination $to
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
        name    = $Name
        runtime = $newRtRel
        base    = $baseName
        source  = $newSrcRel
    }
    Write-ActiveState $newState
    Write-Host "Created and activated feature '$Name'."
    Invoke-Status
}

function Invoke-Build {
    # a fresh clone has no features yet: build the clone itself
    if (-not (Test-Path -LiteralPath $StateFile)) {
        $st = [pscustomobject]@{ name = ''; source = '.' }
        $NoDeploy = $true
    } elseif ($Source) {
        $st = [pscustomobject]@{ name = ''; source = $Source }
        $NoDeploy = $true
    } else { $st = Read-ActiveState }
    if ($Name -and $Name -ne $st.name) {
        throw "Active feature is '$($st.name)', not '$Name'. Run 'Feature.ps1 use -Name $Name' first."
    }

    if ($Components.Count -eq 0) {
        throw "No components specified to build. Pass -Components rtgl1,engine,mainui,sdk"
    }

    $script:SourceRoot = Get-SourceRoot $st
    $rtglPath   = Join-Path $SourceRoot 'rtgl1'
    $enginePath = Join-Path $SourceRoot 'engine'
    $mainuiPath = Join-Path $SourceRoot 'mainui'
    $sdkPath    = Join-Path $SourceRoot 'sdk'
    $sharedPath = Join-Path $SourceRoot 'shared'
    $builtAny   = $false
    $buildStart = (Get-Date).AddSeconds(-2)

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
                '-DRG_WITH_EXAMPLES=OFF' `
                '-DRG_WITH_EXPORTS=ON'
            if ($LASTEXITCODE -ne 0) { throw 'RTGL1 CMake configure failed' }
        }
        Write-Host "Building RTGL1 Shaders..."
        Invoke-MsBuild (Join-Path $buildDir 'Shaders.vcxproj') @('/p:BuildProjectReferences=false')
        # the libraries it links; project references are off below, so that the shaders are not built twice
        foreach ($lib in 'Source\glfw\src\glfw.vcxproj', 'ImGui.vcxproj') {
            Invoke-MsBuild (Join-Path $buildDir $lib) @('/p:BuildProjectReferences=false')
        }
        $rtglOut   = Join-Path $buildDir 'Release\RayTracedGL1.dll'
        $rtglExtra = @('/p:BuildProjectReferences=false')
        if ($Rebuild -or (Test-NewerDirtyHeaders @($rtglPath) $rtglOut)) {
            Write-Host "Building RayTracedGL1.dll (clean rebuild: headers modified)..."
            $rtglExtra += '/t:Rebuild'
        } else {
            Write-Host "Building RayTracedGL1.dll..."
        }
        Invoke-MsBuild (Join-Path $buildDir 'RayTracedGL1.vcxproj') $rtglExtra -UseMP
        Copy-Item (Join-Path $buildDir 'Release\RayTracedGL1.dll'), (Join-Path $buildDir 'Release\RayTracedGL1.lib') $buildDir -Force
        $builtAny = $true
    }

    if ($Components -contains 'engine') {
        $engOut   = Join-Path $enginePath 'ref\gl\x64\Release\ref_gl.dll'
        $engExtra = @("`"/p:RTGL1_SDK_PATH=$rtglPath`"")
        if ($Rebuild -or (Test-NewerDirtyHeaders @($enginePath, $rtglPath, $sharedPath) $engOut)) {
            Write-Host "Building ref_gl.dll (clean rebuild: headers modified)..."
            $engExtra += '/t:Rebuild'
        } else {
            Write-Host "Building ref_gl.dll..."
        }
        Invoke-MsBuild (Join-Path $enginePath 'ref\gl\ref_gl.vcxproj') $engExtra

        $xashOut   = Join-Path $enginePath 'engine\x64\Release\xash.dll'
        $xashExtra = @("`"/p:XashRtSdl2SdkPath=$(Join-Path $RepoRoot 'dependencies\SDL2_VC')`"")
        if ($Rebuild -or (Test-NewerDirtyHeaders @($enginePath, $sharedPath) $xashOut)) {
            Write-Host "Building xash.dll (clean rebuild: headers modified)..."
            $xashExtra += '/t:Rebuild'
        } else {
            Write-Host "Building xash.dll..."
        }
        Invoke-MsBuild (Join-Path $enginePath 'engine\xash.vcxproj') $xashExtra -UseMP
        $builtAny = $true
    }

    if ($Components -contains 'mainui') {
        $uiOut   = Join-Path $mainuiPath 'x64\Release\menu.dll'
        $uiExtra = @()
        if ($Rebuild -or (Test-NewerDirtyHeaders @($mainuiPath, $enginePath) $uiOut)) {
            Write-Host "Building menu.dll (clean rebuild: headers modified)..."
            $uiExtra += '/t:Rebuild'
        } else {
            Write-Host "Building menu.dll..."
        }
        Invoke-MsBuild (Join-Path $mainuiPath 'menu.vcxproj') $uiExtra
        $builtAny = $true
    }

    if ($Components -contains 'sdk') {
        $sdkBuild = Join-Path $sdkPath 'build'
        if (-not (Test-Path -LiteralPath (Join-Path $sdkBuild 'CMakeCache.txt'))) {
            Write-Host "Configuring SDK in $sdkBuild..."
            & cmake -S $sdkPath -B $sdkBuild -G 'Visual Studio 17 2022' -A x64 -D64BIT=ON
            if ($LASTEXITCODE -ne 0) { throw 'SDK CMake configure failed' }
        }
        # both DLLs link this small library, and project references are off below
        Invoke-MsBuild (Join-Path $sdkBuild 'game_shared\vcs_info.vcxproj')
        $clOut = Join-Path $sdkBuild 'cl_dll\Release\client_amd64.dll'
        $svOut = Join-Path $sdkBuild 'dlls\Release\einar_amd64.dll'
        $clExtra = @('/p:BuildProjectReferences=false')
        $svExtra = @('/p:BuildProjectReferences=false')
        if ($Rebuild -or (Test-NewerDirtyHeaders @($sdkPath, $sharedPath) $clOut)) {
            Write-Host "Building client_amd64.dll (clean rebuild: headers modified)..."
            $clExtra += '/t:Rebuild'
        } else {
            Write-Host "Building client_amd64.dll..."
        }
        Invoke-MsBuild (Join-Path $sdkBuild 'cl_dll\client.vcxproj') $clExtra
        if ($Rebuild -or (Test-NewerDirtyHeaders @($sdkPath, $sharedPath) $svOut)) {
            Write-Host "Building einar_amd64.dll (clean rebuild: headers modified)..."
            $svExtra += '/t:Rebuild'
        } else {
            Write-Host "Building einar_amd64.dll..."
        }
        Invoke-MsBuild (Join-Path $sdkBuild 'dlls\server.vcxproj') $svExtra
        $builtAny = $true
    }

    if (-not $builtAny) {
        throw "No components were built."
    }

    if ($NoDeploy) { return }
    Invoke-Deploy

    # Verify every requested component actually produced a fresh deployed binary
    $rtAbs = Join-Path $RepoRoot $st.runtime
    $expected = @{
        rtgl1  = @((Join-Path $rtAbs 'rt_bin\RayTracedGL1.dll'))
        engine = @((Join-Path $rtAbs 'rt_bin\ref_gl.dll'), (Join-Path $rtAbs 'rt_bin\xash.dll'))
        mainui = @((Join-Path $rtAbs 'rt_bin\menu.dll'))
        sdk    = @((Join-Path $rtAbs 'HungerRedux\cl_dlls\client_amd64.dll'), (Join-Path $rtAbs 'HungerRedux\dlls\einar_amd64.dll'))
    }
    foreach ($c in $Components) {
        foreach ($bin in $expected[$c]) {
            if (-not (Test-Path -LiteralPath $bin)) { throw "Expected deployed binary missing after build: $bin" }
            $ts = (Get-Item -LiteralPath $bin).LastWriteTime
            if ($ts -lt $buildStart) {
                Write-Host "WARNING: $bin timestamp ($ts) is older than build start ($buildStart) -- no changes or skipped link." -ForegroundColor Yellow
            }
        }
    }
}

function Invoke-Deploy {
    $st    = Read-ActiveState
    $rtAbs = Join-Path $RepoRoot $st.runtime
    $rtBin = Join-Path $rtAbs 'rt_bin'
    $rtShd = Join-Path $rtAbs 'rt\shaders'

    if (Get-Process xash3d -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$rtAbs\*" }) {
        throw "xash3d.exe is currently running from $rtAbs. Close it before deploying."
    }

    $script:SourceRoot = Get-SourceRoot $st
    $rtglPath   = Join-Path $SourceRoot 'rtgl1'
    $enginePath = Join-Path $SourceRoot 'engine'
    $mainuiPath = Join-Path $SourceRoot 'mainui'
    $sdkPath    = Join-Path $SourceRoot 'sdk'
    $sharedPath = Join-Path $SourceRoot 'shared'
    $deployed   = @()

    $rtglDll = Join-Path $rtglPath 'Build\x64-Release\Release\RayTracedGL1.dll'
    if (Test-Path -LiteralPath $rtglDll) {
        Copy-Item $rtglDll $rtBin -Force
        $deployed += (Join-Path $rtBin 'RayTracedGL1.dll')
    }

    $shdDir = Join-Path $rtglPath 'Build\x64-Release\shaders'
    if (Test-Path -LiteralPath $shdDir) { Copy-Item (Join-Path $shdDir '*.spv') $rtShd -Force }

    foreach ($cand in @((Join-Path $enginePath 'ref\gl\x64\Release\ref_gl.dll'), (Join-Path $enginePath 'x64\Release\ref_gl.dll'))) {
        if (Test-Path -LiteralPath $cand) {
            Copy-Item $cand $rtBin -Force
            $deployed += (Join-Path $rtBin 'ref_gl.dll')
            break
        }
    }
    $xashDll = Join-Path $enginePath 'engine\x64\Release\xash.dll'
    if (Test-Path -LiteralPath $xashDll) {
        Copy-Item $xashDll $rtBin -Force
        $deployed += (Join-Path $rtBin 'xash.dll')
    }
    foreach ($cand in @((Join-Path $mainuiPath 'x64\Release\menu.dll'), (Join-Path $enginePath 'x64\Release\menu.dll'))) {
        if (Test-Path -LiteralPath $cand) {
            Copy-Item $cand $rtBin -Force
            $deployed += (Join-Path $rtBin 'menu.dll')
            break
        }
    }
    if ($sdkPath) {
        $clDll = Join-Path $sdkPath 'build\cl_dll\Release\client_amd64.dll'
        $svDll = Join-Path $sdkPath 'build\dlls\Release\einar_amd64.dll'
        if (Test-Path -LiteralPath $clDll) {
            $dst = Join-Path $rtAbs 'HungerRedux\cl_dlls\client_amd64.dll'
            Copy-Item $clDll $dst -Force
            $deployed += $dst
        }
        if (Test-Path -LiteralPath $svDll) {
            $dst = Join-Path $rtAbs 'HungerRedux\dlls\einar_amd64.dll'
            Copy-Item $svDll $dst -Force
            $deployed += $dst
        }
    }

    Write-Host "Deployed binaries and shaders to $($st.runtime):"
    foreach ($f in $deployed) {
        $item = Get-Item -LiteralPath $f
        Write-Host ("  {0,-20} {1}  ({2:N0} bytes)" -f $item.Name, $item.LastWriteTime.ToString('yyyy-MM-dd HH:mm:ss'), $item.Length)
    }
}

switch ($Action) {
    'status' { Invoke-Status }
    'use'    { Invoke-Use }
    'new'    { Invoke-New }
    'build'  { Invoke-Build }
    'deploy' { Invoke-Deploy }
}
