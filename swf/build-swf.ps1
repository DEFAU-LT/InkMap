<#
.SYNOPSIS
    Builds Interface\InkMap\InkMap.swf and InkMapCursor.swf from swf\src with MTASC
    (the same compiler as Dynamic Book Framework's book.swf). Double-click build-swf.cmd in the repo root.
    Log: build-swf.log. The swf is made from scratch (everything is drawn in code): no base swf needed.
.PARAMETER MTASC
    Path to mtasc.exe if it is not found automatically (also looked for in ..\NewMod\swf\tools\mtasc).
#>
param([string]$MTASC)
$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $PSScriptRoot
$Log = Join-Path $Root "build-swf.log"
Start-Transcript -Path $Log -Force | Out-Null
trap { Write-Host "ERROR: $_" -ForegroundColor Red; Stop-Transcript | Out-Null; exit 1 }

$SrcDir = Join-Path $Root "swf\src"
$OutDir = Join-Path $Root "dist\Interface\InkMap"

if (-not $MTASC) {
    $candidates = @(
        (Join-Path $Root "swf\tools\mtasc\mtasc.exe"),
        (Join-Path (Split-Path -Parent $Root) "NewMod\swf\tools\mtasc\mtasc.exe"),
        (Join-Path (Split-Path -Parent (Split-Path -Parent $Root)) "Tools")  # <...>\skyrim modding\Tools
    )
    foreach ($c in $candidates) {
        if (Test-Path $c -PathType Leaf) { $MTASC = $c; break }
        if (Test-Path $c -PathType Container) {
            $found = Get-ChildItem $c -Filter mtasc.exe -Recurse -Depth 2 -ErrorAction SilentlyContinue | Select-Object -First 1
            if ($found) { $MTASC = $found.FullName; break }
        }
    }
    if (-not $MTASC) {
        $cmd = Get-Command mtasc -ErrorAction SilentlyContinue
        if ($cmd) { $MTASC = $cmd.Source }
    }
}
if (-not $MTASC) { throw "mtasc.exe not found. Pass -MTASC <path>, or put it in swf\tools\mtasc\ or <skyrim modding>\Tools\." }
Write-Host "MTASC: $MTASC"

New-Item -ItemType Directory -Force $OutDir | Out-Null
$Built = @()
# InkMap.swf: loaded into the HUD: the map. InkMapCursor.swf: the (empty) movie of the cursor menu
foreach ($pair in @(@("InkMap.as", "InkMap.swf"), @("InkMapCursor.as", "InkMapCursor.swf"))) {
    $Out = Join-Path $OutDir $pair[1]
    if (Test-Path $Out) { Remove-Item $Out -Force }
    Write-Host "`nCompiling swf\src\$($pair[0]) ..."
    $ErrorActionPreference = "Continue"
    & $MTASC -swf $Out -header 1920:1080:30 -main -version 8 -cp $SrcDir $pair[0] 2>&1 | ForEach-Object { "$_" } | Out-Host
    $mtascExit = $LASTEXITCODE
    $ErrorActionPreference = "Stop"
    if ($mtascExit -ne 0 -or -not (Test-Path $Out)) { throw "MTASC failed on $($pair[0]) (exit $mtascExit) - see the compiler message above." }
    Write-Host ("Built {0} ({1} bytes)" -f $Out, (Get-Item $Out).Length) -ForegroundColor Green
    $Built += $Out
}

# InkRibbons.swf: the painted ribbons, prebuilt (tools/ribbons/make_ribbons.py from art/ribbons.png)
$Ribbons = Join-Path $OutDir "InkRibbons.swf"
if (Test-Path $Ribbons) { $Built += $Ribbons } else { Write-Host "dist\Interface\InkMap\InkRibbons.swf missing: no ribbons" -ForegroundColor Yellow }
# InkCover.swf: the blank note's cover (the blot, the title, the writing), prebuilt by tools/cover/make_cover.py
$Cover = Join-Path $OutDir "InkCover.swf"
if (Test-Path $Cover) { $Built += $Cover } else { Write-Host "dist\Interface\InkMap\InkCover.swf missing: a plain cover" -ForegroundColor Yellow }

if ($env:SKYRIM_MODS_FOLDER) {
    $Deploy = Join-Path $env:SKYRIM_MODS_FOLDER "InkMap\Interface\InkMap"
    New-Item -ItemType Directory -Force $Deploy | Out-Null
    foreach ($f in $Built) { Copy-Item $f $Deploy -Force }
    Write-Host "Deployed to $Deploy" -ForegroundColor Green
} else {
    Write-Host "SKYRIM_MODS_FOLDER not set: copy dist\Interface\InkMap\*.swf to <MO2>\mods\InkMap\Interface\InkMap\ yourself." -ForegroundColor Yellow
}
Stop-Transcript | Out-Null
