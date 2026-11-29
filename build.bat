@echo off
setlocal
set "CONFIG=%~1"
if "%CONFIG%"=="" set "CONFIG=Release"
cd /d "%~dp0"

where cmake >nul 2>&1
if errorlevel 1 (
    for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath 2^>nul`) do (
        if exist "%%i\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" (
            set "PATH=%%i\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%PATH%"
        )
    )
)

where cmake >nul 2>&1
if errorlevel 1 (
    echo Error: cmake was not found. Please install CMake or Visual Studio C++ workload.
    exit /b 1
)

cmake --preset default
if errorlevel 1 exit /b %errorlevel%
cmake --build build\intermediate --config %CONFIG% --parallel
if errorlevel 1 exit /b %errorlevel%
echo.
echo Built: %~dp0build\bin\%CONFIG%\Wallstreat.exe


