<#
.SYNOPSIS
    Builds and runs the XBVaultTests C++20 unit test suite, collects native
    line coverage via Microsoft.CodeCoverage.Console (Cobertura XML), prints a
    per-file coverage report, and enforces the minimum line-coverage gate.
.PARAMETER Configuration
    Debug or Release (default Debug, recommended for accurate line coverage).
.PARAMETER MinCoverage
    Minimum required overall line coverage percentage (default 80).
.PARAMETER Filter
    Optional substring filter forwarded to XBVaultTests.exe.
.PARAMETER NoCoverage
    Run unit tests directly without code coverage instrumentation.
#>
[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug',
    [double]$MinCoverage = 80.0,
    [string]$Filter = '',
    [switch]$NoCoverage
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$proj = Join-Path $root 'tests\XBVaultTests.vcxproj'
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw "vswhere.exe not found: $vswhere" }

$vs = & $vswhere -all -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -format json |
    ConvertFrom-Json | Sort-Object { [version]$_.installationVersion } -Descending | Select-Object -First 1
if (-not $vs) { throw 'No Visual Studio / Build Tools with MSVC x64 found.' }

$msbuild = Join-Path $vs.installationPath 'MSBuild\Current\Bin\amd64\MSBuild.exe'
$vsMajor = ([version]$vs.installationVersion).Major
$toolset = if ($vsMajor -ge 18) { 'v145' } elseif ($vsMajor -eq 17) { 'v143' } else { throw "Unsupported Visual Studio major version: $vsMajor" }

$sdkVersion = '10.0.26100.0'
$sdkIncludeRoot = "${env:ProgramFiles(x86)}\Windows Kits\10\Include"
if ((Test-Path $sdkIncludeRoot) -and -not (Test-Path (Join-Path $sdkIncludeRoot $sdkVersion))) {
    $foundSdk = Get-ChildItem $sdkIncludeRoot -Directory |
        Where-Object { $_.Name -match '^10\.0\.\d+\.0$' } |
        Sort-Object { [version]$_.Name } -Descending |
        Select-Object -First 1
    if ($foundSdk) { $sdkVersion = $foundSdk.Name }
}

Write-Host "Building XBVaultTests ($Configuration, $toolset, SDK $sdkVersion)..."
$env:VisualStudioVersion = $null
& $msbuild $proj /t:Build "/p:Configuration=$Configuration" /p:Platform=x64 `
    "/p:PlatformToolset=$toolset" "/p:WindowsTargetPlatformVersion=$sdkVersion" `
    /m /nologo /verbosity:minimal
if ($LASTEXITCODE -ne 0) { throw "XBVaultTests build failed ($LASTEXITCODE)" }

$exe = Join-Path $root "out\tests\$Configuration\XBVaultTests.exe"
if (-not (Test-Path -LiteralPath $exe)) { throw "Test binary missing: $exe" }

if ($NoCoverage -or $Filter) {
    if ($Filter) { & $exe $Filter } else { & $exe }
    if ($LASTEXITCODE -ne 0) { throw "XBVaultTests failed ($LASTEXITCODE)" }
    return
}

# Locate Microsoft.CodeCoverage.Console.exe across installed Visual Studio instances.
$covExe = $null
$allVs = & $vswhere -all -products * -format json | ConvertFrom-Json |
    Sort-Object { [version]$_.installationVersion } -Descending
foreach ($inst in $allVs) {
    $candidate = Join-Path $inst.installationPath 'Common7\IDE\Extensions\Microsoft\CodeCoverage.Console\Microsoft.CodeCoverage.Console.exe'
    if (Test-Path -LiteralPath $candidate) {
        $covExe = $candidate
        break
    }
    $extRoot = Join-Path $inst.installationPath 'Common7\IDE\Extensions'
    if (Test-Path -LiteralPath $extRoot) {
        $found = Get-ChildItem -LiteralPath $extRoot -Recurse -Filter 'Microsoft.CodeCoverage.Console.exe' -File -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($found) {
            $covExe = $found.FullName
            break
        }
    }
}
if (-not $covExe) {
    $cmd = Get-Command 'Microsoft.CodeCoverage.Console.exe' -ErrorAction SilentlyContinue
    if ($cmd) { $covExe = $cmd.Source }
}
if (-not $covExe) {
    throw 'Microsoft.CodeCoverage.Console.exe not found in Visual Studio installation.'
}

$covDir = Join-Path $root 'out\coverage'
New-Item -ItemType Directory -Path $covDir -Force | Out-Null
$covXml = Join-Path $covDir 'cobertura.xml'
$settings = Join-Path $root 'tests\coverage.runsettings'
if (Test-Path -LiteralPath $covXml) { Remove-Item -LiteralPath $covXml -Force }

Write-Host "Collecting coverage with: $covExe"
& $covExe collect --nologo -s $settings -f cobertura -o $covXml $exe
if ($LASTEXITCODE -ne 0) { throw "Tests or code coverage collection failed ($LASTEXITCODE)" }
if (-not (Test-Path -LiteralPath $covXml)) { throw "Coverage XML was not generated: $covXml" }

[xml]$xml = Get-Content -LiteralPath $covXml -Raw
$srcPrefix = (Join-Path $root 'src\XBVault\').ToLowerInvariant().Replace('/', '\')

# Aggregate unique line coverage per source file under src\XBVault\
$fileLines = @{}
foreach ($cls in $xml.SelectNodes('//class')) {
    $fn = [string]$cls.filename
    if (-not $fn) { continue }
    $norm = $fn.Replace('/', '\')
    if (-not $norm.ToLowerInvariant().StartsWith($srcPrefix)) { continue }
    $rel = $norm.Substring($srcPrefix.Length)
    if (-not $fileLines.ContainsKey($rel)) { $fileLines[$rel] = @{} }
    foreach ($ln in $cls.SelectNodes('.//line')) {
        $num = [int]$ln.number
        $hits = [int]$ln.hits
        if (-not $fileLines[$rel].ContainsKey($num) -or $hits -gt $fileLines[$rel][$num]) {
            $fileLines[$rel][$num] = $hits
        }
    }
}

if ($fileLines.Count -eq 0) {
    throw "No coverage entries found under $srcPrefix in $covXml"
}

$inv = [System.Globalization.CultureInfo]::InvariantCulture
$rows = @()
$totalCovered = 0
$totalValid = 0
foreach ($rel in ($fileLines.Keys | Sort-Object)) {
    $map = $fileLines[$rel]
    $valid = $map.Count
    $covered = @($map.Values | Where-Object { $_ -gt 0 }).Count
    $pct = if ($valid -gt 0) { [math]::Round(($covered * 100.0) / $valid, 2) } else { 100.0 }
    $totalCovered += $covered
    $totalValid += $valid
    $rows += [pscustomobject]@{
        File     = $rel
        Covered  = $covered
        Total    = $valid
        Coverage = ($pct.ToString('F2', $inv) + '%')
    }
}

$overallPct = [math]::Round(($totalCovered * 100.0) / $totalValid, 2)
$overallStr = $overallPct.ToString('F2', $inv)
$minStr = $MinCoverage.ToString('F2', $inv)
Write-Host ''
$rows | Format-Table -AutoSize | Out-String | Write-Host
Write-Host "Coverage scope: instrumented source files linked into XBVaultTests, not the entire application."
Write-Host "Total line coverage: ${overallStr}% ($totalCovered/$totalValid lines) — threshold: ${minStr}%" `
    -ForegroundColor $(if ($overallPct -ge $MinCoverage) { 'Green' } else { 'Red' })
Write-Host "Cobertura report: $covXml"

if ($env:GITHUB_STEP_SUMMARY) {
    $md = @(
        '### Unit Test Code Coverage',
        '',
        '| File | Covered | Total | Line Coverage |',
        '| --- | ---: | ---: | ---: |'
    )
    foreach ($r in $rows) {
        $md += "| ``$($r.File)`` | $($r.Covered) | $($r.Total) | $($r.Coverage) |"
    }
    $md += "| **Total** | **$totalCovered** | **$totalValid** | **${overallStr}%** (min ${minStr}%) |"
    $md -join "`n" | Out-File -FilePath $env:GITHUB_STEP_SUMMARY -Append -Encoding utf8
}

if ($overallPct -lt $MinCoverage) {
    throw "Line coverage ${overallStr}% is below required minimum ${minStr}%"
}
