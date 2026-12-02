# This Source Code Form is subject to the Mozilla Public License, v. 2.0.
# If a copy was not distributed with this file, see LICENSE.
# hvs.library 3 - m68k build on Windows with bebbo's amiga-gcc (6.5).
# Usage: powershell -File build-m68k.ps1 [-Gcc <amiga-gcc folder>] [-Dev <folder with a host make/gcc, optional>]
# Output: lib\out\hvs.library (+ hvs.map). Same options as the Makefile.
param([string]$Gcc = $env:AMIGA_GCC, [string]$Dev = '')
$ErrorActionPreference = 'Stop'
if (-not $Gcc) { throw 'set -Gcc or AMIGA_GCC to the amiga-gcc folder (the one with bin\m68k-amigaos-gcc.exe)' }
$env:PATH = "$Gcc\bin;$env:PATH"
if ($Dev) { $env:PATH = "$Dev;$env:PATH" }
Set-Location $PSScriptRoot
$F = @('-std=gnu99','-Os','-m68020','-fomit-frame-pointer','-ffreestanding','-fno-builtin','-nostdlib','-nostartfiles',
       '-Wall','-Wextra','-Werror','-Iinclude','-Isrc')
New-Item -ItemType Directory -Force out | Out-Null
$objs = @()
foreach ($u in 'src/library.c','src/h3core.c','src/memory.c','src/end.c') {
    $o = "out/" + [IO.Path]::GetFileNameWithoutExtension($u) + ".o"
    & m68k-amigaos-gcc @F -c $u -o $o
    if ($LASTEXITCODE -ne 0) { throw "compile $u" }
    $objs += $o
}
& m68k-amigaos-gcc @F @objs '-Wl,-e,__start' '-Wl,-Map,out/hvs.map' -lgcc -o out/hvs.library
if ($LASTEXITCODE -ne 0) { throw 'link' }
# Keep the published map reproducible and free of workstation paths.
$mapText = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'out/hvs.map'))
$mapText = $mapText.Replace($Gcc.Replace('\','/'), '<amiga-gcc>').Replace($Gcc, '<amiga-gcc>')
[IO.File]::WriteAllText((Join-Path $PSScriptRoot 'out/hvs.map'), $mapText, [Text.UTF8Encoding]::new($false))
"OK out/hvs.library " + (Get-Item out/hvs.library).Length + " " + (Get-FileHash out/hvs.library).Hash
