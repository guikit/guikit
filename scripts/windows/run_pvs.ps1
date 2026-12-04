param(
    [string]$Analyzer = 'GA:1,2',
    [switch]$IncludeTests,
    [switch]$Html,
    [switch]$Clean
)

$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8

$RepoRoot  = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$RepoName  = [System.IO.Path]::GetFileName($RepoRoot)
$BuildDir  = Join-Path $RepoRoot 'build-pvs'
$ReportDir = Join-Path $BuildDir 'report'

# Locate PVS-Studio CLI tools
$PvsDirCandidates = @(
    $env:PVS_STUDIO_DIR,
    'C:\Program Files (x86)\PVS-Studio',
    'C:\Program Files\PVS-Studio'
) | Where-Object { $_ -and (Test-Path $_) }

$PvsCmd = $null
$PlogConv = $null
foreach ($dir in $PvsDirCandidates) {
    $c1 = Join-Path $dir 'PVS-Studio_Cmd.exe'
    $c2 = Join-Path $dir 'PlogConverter.exe'
    if ((Test-Path $c1) -and (Test-Path $c2)) {
        $PvsCmd   = $c1
        $PlogConv = $c2
        break
    }
}
if (-not $PvsCmd) {
    $cmdObj  = Get-Command PVS-Studio_Cmd.exe -ErrorAction SilentlyContinue
    $convObj = Get-Command PlogConverter.exe  -ErrorAction SilentlyContinue
    if ($cmdObj -and $convObj) {
        $PvsCmd   = $cmdObj.Source
        $PlogConv = $convObj.Source
    }
}
if (-not $PvsCmd) {
    throw 'PVS-Studio CLI (PVS-Studio_Cmd.exe / PlogConverter.exe) not found. Install PVS-Studio or set PVS_STUDIO_DIR.'
}

if ($Clean -and (Test-Path $BuildDir)) {
    Remove-Item -Recurse -Force $BuildDir
}
New-Item -ItemType Directory -Force -Path $BuildDir  | Out-Null
New-Item -ItemType Directory -Force -Path $ReportDir | Out-Null

# 1. Configure & build repository targets (build ensures custom rules/headers are ready)
Write-Host ("==> [{0}] Configuring CMake solution in build-pvs..." -f $RepoName) -ForegroundColor Cyan
$CmakeCfgArgs = @('-S', $RepoRoot, '-B', $BuildDir, '-DCMAKE_BUILD_TYPE=Release')
$LocalHwy = Join-Path $RepoRoot 'build\_deps\highway-src\CMakeLists.txt'
if (Test-Path $LocalHwy) {
    $CmakeCfgArgs += ('-DFETCHCONTENT_SOURCE_DIR_HIGHWAY=' + (Split-Path -Parent $LocalHwy))
}
cmake @CmakeCfgArgs
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed for $RepoName" }

$SlnFile = Get-ChildItem -Path $BuildDir -Filter '*.sln' | Select-Object -First 1
if (-not $SlnFile) {
    throw "No .sln file found in $BuildDir (Visual Studio MSBuild generator required on Windows)"
}

# Collect only this repository's own C++ targets (skip _deps/*, CMake meta-projects, and stl guards)
$SkipNames = @(
    'ALL_BUILD', 'ZERO_CHECK', 'INSTALL', 'PACKAGE', 'RUN_TESTS',
    'Experimental', 'Nightly', 'Continuous', 'NightlyMemoryCheck'
)
$OwnProjects = Get-ChildItem -Path $BuildDir -Filter '*.vcxproj' | Where-Object {
    $stem = [System.IO.Path]::GetFileNameWithoutExtension($_.Name)
    ($SkipNames -notcontains $stem) -and ($stem -notlike '*_os_stl_guard*') -and ($stem -notlike '*_keel_guidelines')
} | ForEach-Object { $_.Name }

if (-not $OwnProjects -or $OwnProjects.Count -eq 0) {
    throw "No analyzable .vcxproj targets found in $BuildDir"
}

Write-Host ("==> [{0}] Building targets ({1})..." -f $RepoName, ($OwnProjects -join ', ')) -ForegroundColor Cyan
cmake --build $BuildDir --config Release -j
if ($LASTEXITCODE -ne 0) { throw "CMake build failed for $RepoName" }

# 2. Run PVS-Studio analysis
$RawReport = Join-Path $ReportDir 'pvs-raw.json'
if (Test-Path $RawReport) { Remove-Item -Force $RawReport }

$PvsArgs = @(
    '-t', $SlnFile.FullName,
    '-c', 'Release',
    '-p', 'x64',
    '-j', '0',
    '-e', $RepoRoot,
    '-S', ($OwnProjects -join ';'),
    '-o', $RawReport,
    '-h'
)
$RulesCfg = Join-Path $RepoRoot '.pvsconfig'
if (Test-Path $RulesCfg) {
    $PvsArgs += @('-C', $RulesCfg)
}

Write-Host ("==> [{0}] Running PVS-Studio ({1})..." -f $RepoName, $Analyzer) -ForegroundColor Cyan
& $PvsCmd @PvsArgs
$PvsExit = $LASTEXITCODE

# Bit 256 = issues found, bit 1024 = license expiring soon; any other bit is a fatal tool error
$FatalMask = $PvsExit -band (-bnot (256 -bor 1024))
if ($FatalMask -ne 0) {
    throw ("PVS-Studio_Cmd failed with exit code {0} (fatal mask {1})" -f $PvsExit, $FatalMask)
}
if (-not (Test-Path $RawReport)) {
    throw "PVS-Studio did not produce report file: $RawReport"
}

# 3. Filter warnings strictly to this repository's own include/ and src/ (plus tests/ if -IncludeTests)
$IncludeMasks = @()
foreach ($sub in @('include', 'src')) {
    $p = Join-Path $RepoRoot $sub
    if (Test-Path $p) { $IncludeMasks += (Join-Path $p '*') }
}
if ($IncludeTests) {
    $pt = Join-Path $RepoRoot 'tests'
    if (Test-Path $pt) { $IncludeMasks += (Join-Path $pt '*') }
}

$OutBase = 'pvs-report'
foreach ($old in @('pvs-report.txt', 'pvs-report_totals.txt', 'pvs-report.tasks', 'pvs-report.plog')) {
    $f = Join-Path $ReportDir $old
    if (Test-Path $f) { Remove-Item -Force $f }
}

$Renders = if ($Html) { 'Txt,Totals,Tasklist,Plog,FullHtml' } else { 'Txt,Totals,Tasklist,Plog' }
$HtmlDir = Join-Path $ReportDir 'fullhtml'
if ($Html -and (Test-Path $HtmlDir)) { Remove-Item -Recurse -Force $HtmlDir }

$ConvArgs = @(
    '-o', $ReportDir,
    '-n', $OutBase,
    '-a', $Analyzer,
    '-r', $RepoRoot,
    '-t', $Renders,
    '--noHelpMessages',
    '-w'
)
if ($IncludeMasks.Count -gt 0) {
    $ConvArgs += @('-i', ($IncludeMasks -join ';'))
}
if (Test-Path $RulesCfg) {
    $ConvArgs += @('-s', $RulesCfg)
}
$ConvArgs += $RawReport

& $PlogConv @ConvArgs | Out-Null
$ConvExit = $LASTEXITCODE
if (($ConvExit -ne 0) -and ($ConvExit -ne 2)) {
    throw "PlogConverter failed with exit code $ConvExit"
}

# 4. Print clean summary & exit non-zero if warnings remain
$TotalsFile = Join-Path $ReportDir 'pvs-report_totals.txt'
$TasksFile  = Join-Path $ReportDir 'pvs-report.tasks'

if (Test-Path $TotalsFile) {
    Write-Host ''
    Get-Content -Path $TotalsFile | ForEach-Object { Write-Host $_ }
}

if ($ConvExit -eq 2) {
    Write-Host ("`n==> [{0}] PVS-Studio found warnings ({1}):" -f $RepoName, $Analyzer) -ForegroundColor Yellow
    $Prefix = $RepoRoot.TrimEnd('\', '/') + '\'
    if (Test-Path $TasksFile) {
        Get-Content -Path $TasksFile | ForEach-Object {
            $cols = $_ -split "`t"
            if ($cols.Count -ge 4) {
                $relFile = $cols[0]
                if ($relFile.StartsWith($Prefix, [System.StringComparison]::OrdinalIgnoreCase)) {
                    $relFile = $relFile.Substring($Prefix.Length)
                }
                $relFile = $relFile -replace '\\', '/'
                Write-Host ("  [{0}] {1}:{2}: {3}" -f $cols[2].ToUpper(), $relFile, $cols[1], $cols[3])
            } else {
                Write-Host ("  " + $_)
            }
        }
    }
    Write-Host ("`nReport files: {0}" -f $ReportDir) -ForegroundColor Yellow
    exit 2
} else {
    Write-Host ("==> [{0}] PVS-Studio PASSED (0 warnings for {1})" -f $RepoName, $Analyzer) -ForegroundColor Green
    exit 0
}
