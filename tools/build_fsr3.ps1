# SPDX-License-Identifier: GPL-3.0-or-later
# Builds amd_fidelityfx_vk.dll (AMD FSR 3.1 for Vulkan, milestone S.4) from the MIT-licensed source of AMD's
# FidelityFX SDK 1.1.4 and copies it, with its license, into -Out (the folder of GanglandReborn.exe):
#
#     powershell -ExecutionPolicy Bypass -File tools\build_fsr3.ps1 -Out ..
#
# Needs git, CMake and Visual Studio 2022 or later (C++). Reborn finds the DLL next to the exe at run time; without it
# the FSR 3 choice is simply not offered.
param(
    [Parameter(Mandatory = $true)][string]$Out,
    [string]$Work = '',   # default: build\ffx in the repository (git ignores build*/)
    [string]$Tag = 'v1.1.4'
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
if (-not $Work) { $Work = Join-Path $repo 'build\ffx' }
$Work = [IO.Path]::GetFullPath($Work)
$vulkanInclude = Join-Path $repo 'src\third_party\SDL2\src\video\khronos'   # the Vulkan headers SDL2 ships

# Visual Studio: its developer shell (cl, lib) unless one is already set up; the CMake generator of that version
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$vsVersion = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationVersion
if (-not $vs) { throw 'Visual Studio with C++ was not found' }
$vsMajor = [int](($vsVersion | Select-Object -First 1) -split '\.')[0]
$generator = switch ($vsMajor) { 17 { 'Visual Studio 17 2022' } 18 { 'Visual Studio 18 2026' } default { throw "Visual Studio ${vsMajor}: unknown CMake generator" } }
if (-not (Get-Command lib.exe -ErrorAction SilentlyContinue)) {
    Import-Module (Join-Path $vs 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
    Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
}
if (-not (Get-Command cmake.exe -ErrorAction SilentlyContinue)) {
    $env:PATH = (Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin') + ";$env:PATH"
}

# the SDK at the tag (source and shaders MIT; its shader compiler FidelityFX_SC.exe comes with it)
$sdk = Join-Path $Work 'sdk'
# the shader compiler writes files about 150 characters deep below ffx-api\build; Windows stops at 260
if ((Join-Path $sdk 'ffx-api\build\').Length -gt 100) { throw "the work folder's path is too long for the SDK's build: $Work" }
if (-not (Test-Path (Join-Path $sdk 'ffx-api'))) {
    git clone --depth 1 --branch $Tag https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK.git $sdk
    if ($LASTEXITCODE -ne 0) { throw 'git clone failed' }
}

# an import library for vulkan-1.dll, from the core and window-system functions the Khronos header declares (no Vulkan SDK needed;
# the DLL then uses the loader that comes with every graphics driver)
$lib = Join-Path $Work 'vulkan-lib'
New-Item -ItemType Directory -Force $lib | Out-Null
$names = Select-String -Path (Join-Path $vulkanInclude 'vulkan\vulkan_core.h') -Pattern 'VKAPI_ATTR \w+ VKAPI_CALL (vk\w+)\(' |
    ForEach-Object { $_.Matches[0].Groups[1].Value } |
    Where-Object { $_ -cnotmatch '[A-Z]{2,}$' -or $_ -cmatch '(Surface|Swapchain|AcquireNextImage|QueuePresent).*KHR$' } |
    Sort-Object -Unique
(@('LIBRARY vulkan-1', 'EXPORTS') + $names) | Set-Content -Encoding ascii (Join-Path $lib 'vulkan-1.def')
lib.exe /nologo /def:"$lib\vulkan-1.def" /machine:x64 /out:"$lib\vulkan-1.lib" | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'lib.exe failed' }

# the FidelityFX API DLL with the Vulkan backend
$build = Join-Path $sdk 'ffx-api\build'
cmake -S (Join-Path $sdk 'ffx-api') -B $build -G $generator -A x64 -DFFX_API_BACKEND=VK_X64 `
    "-DVulkan_INCLUDE_DIR=$vulkanInclude" "-DVulkan_LIBRARY=$lib\vulkan-1.lib"
if ($LASTEXITCODE -ne 0) { throw 'cmake configure failed' }
cmake --build $build --config Release --parallel
if ($LASTEXITCODE -ne 0) { throw 'cmake build failed' }

$dll = Join-Path $sdk 'ffx-api\bin\amd_fidelityfx_vk.dll'
if (-not (Test-Path $dll)) { throw "$dll was not built" }
New-Item -ItemType Directory -Force $Out, (Join-Path $Out 'licenses') | Out-Null
Copy-Item $dll $Out
Copy-Item (Join-Path $repo 'src\licenses\fidelityfx-sdk.txt') (Join-Path $Out 'licenses') -ErrorAction SilentlyContinue
Write-Host "amd_fidelityfx_vk.dll ($Tag) -> $Out"
