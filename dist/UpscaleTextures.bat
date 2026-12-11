@echo off
rem ====================================================================================================
rem  UpscaleTextures.bat - makes the HD texture pack on this PC (milestone M.1)
rem ====================================================================================================
rem  1. downloads Real-ESRGAN (realesrgan-ncnn-vulkan, BSD licence, xinntao/Real-ESRGAN on GitHub) into
rem     tools\realesrgan the first time;
rem  2. GanglandReborn.exe --upscale-textures reads your copy's textures, has Real-ESRGAN upscale them 4x on
rem     your graphics card and writes them to textures\hd (about 1.5 GB).
rem  Stop it any time with Ctrl+C - started again it goes on where it stopped. Delete textures\hd to start over.
rem  The pack is made from your own copy and stays on this PC; in the game: Settings - Graphics - HD textures.
rem ====================================================================================================
setlocal
cd /d "%~dp0"
set "UPSCALER=tools\realesrgan\realesrgan-ncnn-vulkan.exe"
set "URL=https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/realesrgan-ncnn-vulkan-20220424-windows.zip"

if not exist "%UPSCALER%" (
    echo Downloading Real-ESRGAN ^(45 MB^) ...
    if not exist tools mkdir tools
    powershell -NoProfile -ExecutionPolicy Bypass -Command ^
        "$ProgressPreference='SilentlyContinue'; Invoke-WebRequest -Uri '%URL%' -OutFile 'tools\realesrgan.zip'; Expand-Archive -Force 'tools\realesrgan.zip' 'tools\realesrgan'; Remove-Item 'tools\realesrgan.zip'"
)
if not exist "%UPSCALER%" (
    echo.
    echo Real-ESRGAN could not be downloaded. Get realesrgan-ncnn-vulkan-20220424-windows.zip from
    echo %URL%
    echo and unpack it into tools\realesrgan, then start this file again.
    pause
    exit /b 1
)

echo Making the HD textures - this takes a while ^(10 - 30 minutes^) ...
"GanglandReborn.exe" --upscale-textures --upscaler "%UPSCALER%" %*
echo.
pause
