@echo off
setlocal enabledelayedexpansion

echo CookShaders working directory: %CD%

REM === CONFIGURATION ===
set SRC_DIR=%1
set OUT_DIR=%2

REM Vulkan SDK path (uses environment variable)
set GLSLC="%VULKAN_SDK%\Bin\glslc.exe"

REM === CHECKS ===
if not exist %GLSLC% (
    echo ERROR: glslc not found at %GLSLC%
    echo Make sure VULKAN_SDK environment variable is set correctly.
    pause
    exit /b 1
)

if not exist "%SRC_DIR%" (
    echo ERROR: Source directory "%SRC_DIR%" does not exist.
    echo "USAGE: %0 <src_shaders_directory> <dst_shaders_directory>"
    pause
    exit /b 1
)

if not exist "%OUT_DIR%" (
    echo ERROR: Output directory "%OUT_DIR%" does not exist.
    echo "USAGE: %0 <src_shaders_directory> <dst_shaders_directory>"
    pause
    exit /b 1
)

echo Compiling shaders...

REM === VERTEX SHADERS ===
for %%f in ("%SRC_DIR%\*.vert") do (
    echo Compiling %%~nxf
    %GLSLC% "%%f" -o "%OUT_DIR%\%%~nxf.spirv"
)

REM === FRAGMENT SHADERS ===
for %%f in ("%SRC_DIR%\*.frag") do (
    echo Compiling %%~nxf
    %GLSLC% "%%f" -o "%OUT_DIR%\%%~nxf.spirv"
)

REM === COMPUTE SHADERS ===
for %%f in ("%SRC_DIR%\*.compute") do (
    echo Compiling %%~nxf
    %GLSLC% "%%f" -o "%OUT_DIR%\%%~nxf.spirv"
)

echo.
echo Shader compilation complete.
exit /b 0
