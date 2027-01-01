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
if errorlevel 1 (
    echo [ERROR] Failed to initialize Visual Studio x64 environment.
    exit /b 1
)

:have_cl
set "ROOT=%~dp0..\.."
cd /d "%~dp0"

if not exist "%ROOT%\sdk\ViceHook.lib" (
    echo === Building sdk\ViceHook.lib ===
    lib /nologo /machine:x64 /def:"%ROOT%\sdk\ViceHook.def" /out:"%ROOT%\sdk\ViceHook.lib"
    if errorlevel 1 exit /b 2
)

echo === Compiling VodkaMCPBridge.asi ===
cl /nologo /std:c++20 /O2 /MT /EHa /utf-8 /W4 /WX- /I"%ROOT%\src" /I"%ROOT%\sdk" /LD src\VodkaMCPBridge.cpp /Fe:VodkaMCPBridge.asi /link "%ROOT%\sdk\ViceHook.lib" user32.lib kernel32.lib
if errorlevel 1 (
    echo [ERROR] Compilation or linking failed.
    exit /b 3
)

del /Q VodkaMCPBridge.obj VodkaMCPBridge.exp VodkaMCPBridge.lib 2>nul
for %%F in (VodkaMCPBridge.asi) do echo === BUILD SUCCEEDED: %%~fF (%%~zF bytes) ===
exit /b 0
endlocal
