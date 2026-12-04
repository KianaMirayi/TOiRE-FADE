@echo off
setlocal
set "DST=%USERPROFILE%\Documents\Steinberg\Cubase\MIDI Remote\Driver Scripts\Local\livtra\toire_fade"
if not exist "%DST%" mkdir "%DST%"
copy /Y "%~dp0livtra_toire_fade.js" "%DST%\livtra_toire_fade.js" >nul
if %errorlevel% neq 0 (
    echo [ERROR] Failed to install script.
    pause
    exit /b 1
)
echo [OK] Installed TOiRE-FADE Cubase MIDI Remote script to:
echo      %DST%\livtra_toire_fade.js
echo.
echo Next steps in Cubase:
echo   1. Remove Resona Box from Studio -^> Studio Setup -^> Mackie Control (if present).
echo   2. Open Studio -^> MIDI Remote Manager -^> Scripts -^> Reload Scripts.
echo.
pause
