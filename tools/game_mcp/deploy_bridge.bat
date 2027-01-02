@echo off
setlocal
cd /d "%~dp0"
set "TARGET_MODS=%~1"
if "%TARGET_MODS%"=="" set "TARGET_MODS=%GTA6_MODS_DIR%"
if "%TARGET_MODS%"=="" (
    if exist "%~dp0.env" (
        for /f "usebackq tokens=1,* delims==" %%A in ("%~dp0.env") do (
            if /I "%%A"=="GTA6_MODS_DIR" set "TARGET_MODS=%%B"
        )
    )
)
if "%TARGET_MODS%"=="" (
    echo [ERROR] Pass target mods\ or plugins\ folder or set GTA6_MODS_DIR ^(env or tools\game_mcp\.env^).
    exit /b 1
)
set "SRC=%~dp0GameMCPBridge.asi"
set "DST=%TARGET_MODS%\GameMCPBridge.asi"

if not exist "%SRC%" (
    echo [ERROR] GameMCPBridge.asi not found. Run build_bridge.bat first.
    exit /b 1
)
if not exist "%TARGET_MODS%" mkdir "%TARGET_MODS%"
copy /Y "%SRC%" "%DST%" >nul
if errorlevel 1 (
    echo [ERROR] Failed to copy GameMCPBridge.asi ^(file may be locked by running game process^).
    exit /b 2
)
for %%F in ("%DST%") do echo === DEPLOY SUCCEEDED: %%~fF (%%~zF bytes) ===
exit /b 0
endlocal
