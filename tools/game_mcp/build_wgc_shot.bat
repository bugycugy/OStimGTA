@echo off
setlocal
where cl >nul 2>&1
if not errorlevel 1 goto :have_cl

set "VCVARS="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" (
    for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
        if exist "%%I\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%%I\VC\Auxiliary\Build\vcvars64.bat"
    )
)
if not defined VCVARS (
    for %%E in (Community Professional Enterprise BuildTools) do (
        if not defined VCVARS if exist "C:\Program Files\Microsoft Visual Studio\2022\%%E\VC\Auxiliary\Build\vcvars64.bat" (
            set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\%%E\VC\Auxiliary\Build\vcvars64.bat"
        )
    )
)
if not defined VCVARS (
    echo [ERROR] Visual Studio C++ x64 build tools ^(vcvars64.bat^) not found.
    exit /b 1
)
call "%VCVARS%" >nul
if errorlevel 1 exit /b 1

:have_cl
cd /d "%~dp0"
echo === Compiling wgc_shot.exe ===
cl /nologo /std:c++17 /await /O2 /EHsc /utf-8 src\wgc_shot.cpp /Fe:wgc_shot.exe /link d3d11.lib dxgi.lib windowsapp.lib user32.lib
if errorlevel 1 exit /b 2
del /Q wgc_shot.obj 2>nul
for %%F in (wgc_shot.exe) do echo === BUILD SUCCEEDED: %%~fF (%%~zF bytes) ===
exit /b 0
endlocal
