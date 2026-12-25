<#
.SYNOPSIS
    Packs the release archive: build\InkMap-<version>.zip, laid out as Data:
        SKSE\Plugins\InkMap.dll, SKSE\Plugins\InkMap.ini
        Interface\InkMap\InkMap.swf
    plus LICENSE.txt and README.txt (GPL-3.0). Build first: build.cmd and build-swf.cmd.
#>
param([ValidateSet("release", "debug")] [string]$Preset = "release")
$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
Set-Location $RepoRoot

$version = (Select-String -Path CMakeLists.txt -Pattern 'project\(InkMap VERSION ([0-9.]+)').Matches[0].Groups[1].Value
$dll = "build\$Preset\InkMap.dll"
$swf = "dist\Interface\InkMap\InkMap.swf"
if (-not (Test-Path $dll)) { throw "$dll not found - run build.cmd first." }
if (-not (Test-Path $swf)) { throw "$swf not found - run build-swf.cmd first." }

$stage = "build\package"
if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
New-Item -ItemType Directory -Force -Path "$stage\SKSE\Plugins" | Out-Null
Get-ChildItem "dist" -Recurse -File | Where-Object { $_.Name -ne ".keep" -and $_.Extension -ne ".esp" } | ForEach-Object {  # no .esp: the note is made by Dynamic Book Framework
    $target = Join-Path $stage ($_.FullName.Substring((Resolve-Path "dist").Path.Length + 1))
    New-Item -ItemType Directory -Path (Split-Path $target) -Force | Out-Null
    Copy-Item $_.FullName $target
}
Copy-Item $dll "$stage\SKSE\Plugins"

# GPL-3.0: the license and where the source is, at the root of the archive
Copy-Item "LICENSE" "$stage\LICENSE.txt"
@"
InkMap $version
Copyright (C) 2026 DEFAU7LT

Source code: https://github.com/DEFAU-LT/InkMap

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
GNU General Public License for more details.

The full license text is in LICENSE.txt (also at <https://www.gnu.org/licenses/gpl-3.0.txt>).

Built with CommonLibSSE-NG (https://github.com/alandtse/CommonLibSSE-NG),
GPL-3.0-or-later with its Modding Exception and GPL-3.0 Linking Exception.
"@ | Set-Content "$stage\README.txt" -Encoding UTF8

$zip = "build\InkMap-$version.zip"
if (Test-Path $zip) { Remove-Item $zip -Force }
Compress-Archive -Path "$stage\*" -DestinationPath $zip
Write-Host "Packed $((Resolve-Path $zip).Path)" -ForegroundColor Green
