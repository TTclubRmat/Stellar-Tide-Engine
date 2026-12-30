# SPDX-License-Identifier: AGPL-3.0-only
#Requires -Version 7.0
[CmdletBinding()]
param()
$ErrorActionPreference='Stop'
Push-Location $PSScriptRoot
try {
    $weights = foreach ($line in Get-Content weights/SHA256SUMS) {
        if ($line -notmatch '^([a-f0-9]{64})  (v5_[45]_001/cpu/[a-zA-Z0-9.]+)$') {
            throw "Invalid weight manifest entry: $line"
        }
        $name=$Matches[2]
        if ((Get-FileHash "weights/$name").Hash -ne $Matches[1]) { throw "Unexpected weight: $name" }
        $name
    }
    if ($weights.Count -ne 46) { throw 'Incomplete weight manifest' }
    & .\compile.cmd
    if ($LASTEXITCODE) { throw 'Engine compilation failed' }
    foreach ($minor in 5,4) {
        $id="v5_$($minor)_001"
        $dir="out/Engines/5.$minor"
        New-Item -ItemType Directory -Force "$dir/Models/$id/cpu","$dir/licenses" | Out-Null
        Copy-Item "build/Stellar Tide Engine 5.$minor.exe",build/slide4.db,README.md,README.en.md,NOTICE.md -Destination $dir -Force
        Copy-Item LICENSE "$dir/licenses/AGPL-3.0-only.txt" -Force
        Copy-Item weights/LICENSE "$dir/licenses/Apache-2.0.txt" -Force
        Copy-Item src/vendor/LICENSE.MIT "$dir/licenses/nlohmann-json-MIT.txt" -Force
        foreach ($name in $weights) {
            if ($name.StartsWith("$id/")) { Copy-Item "weights/$name" "$dir/Models/$name" -Force }
        }
        Write-Output "Built $dir"
    }
} finally { Pop-Location }
