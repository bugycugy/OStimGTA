@echo off
setlocal
cd /d "%~dp0"
set "VODKA_MODS=%LOCALAPPDATA%\VODKA\mods"
set "SRC=%~dp0VodkaMCPBridge.asi"
set "DST=%VODKA_MODS%\VodkaMCPBridge.asi"

if not exist "%SRC%" (
    echo [ERROR] VodkaMCPBridge.asi not found. Run build_bridge.bat first.
    exit /b 1
)
if not exist "%VODKA_MODS%" mkdir "%VODKA_MODS%"
copy /Y "%SRC%" "%DST%" >nul
if errorlevel 1 (
    echo [ERROR] Failed to copy VodkaMCPBridge.asi ^(file may be locked by vodka.exe^).
    exit /b 2
)
for %%F in ("%DST%") do echo === DEPLOY SUCCEEDED: %%~fF (%%~zF bytes) ===
exit /b 0
endlocal
