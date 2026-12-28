@echo off
cd /d "%~dp0.."

set "ROOT=%CD%"
set "COMPILER=%ROOT%\host\vendor\Compiler\Ahk2Exe.exe"
set "BASE=%ROOT%\host\vendor\AutoHotkey64.exe"
set "SRC=%ROOT%\host\SnapKit.ahk"
set "ICON=%ROOT%\host\snapkit.ico"
set "OUT=%ROOT%\SnapKit.exe"

if not exist "%COMPILER%" (
    echo [ERROR] Missing host\vendor\Compiler\Ahk2Exe.exe
    pause
    exit /b 1
)

echo Building SnapKit.exe ...
taskkill /F /IM SnapKit.exe >nul 2>&1

"%COMPILER%" /in "%SRC%" /out "%OUT%" /icon "%ICON%" /base "%BASE%" /silent verbose
if errorlevel 1 (
    echo [ERROR] Build failed!
    pause
    exit /b 1
)

echo [OK] SnapKit.exe created successfully!
pause
