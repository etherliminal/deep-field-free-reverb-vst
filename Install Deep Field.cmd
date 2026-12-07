@echo off
:: Installs Deep Field (EtherLiminal) into the VST3 folder FL Studio scans.
:: Needs admin rights because that folder is under Program Files; Windows will ask once.
:: Works while FL Studio has Deep Field loaded: a loaded plugin file can't be overwritten, but it can be renamed,
:: so the old one is moved aside. Restart FL Studio afterwards to use the new version.

net session >nul 2>&1
if errorlevel 1 (
    powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b
)

set "SRC=%~dp0"
set "VST3DIR=%CommonProgramFiles%\VST3"
set "BINDIR=%VST3DIR%\DeepField.vst3\Contents\x86_64-win"
set "BIN=%BINDIR%\DeepField.vst3"
set "INUSE="

if not exist "%VST3DIR%" mkdir "%VST3DIR%"

:: leftovers from an earlier install that ran while FL was open (still-loaded ones stay until next time)
if exist "%BINDIR%\*.old" del /q "%BINDIR%\*.old" >nul 2>&1

if exist "%BIN%" del /q "%BIN%" >nul 2>&1
if exist "%BIN%" (
    ren "%BIN%" "DeepField.vst3.%RANDOM%%RANDOM%.old"
    set "INUSE=1"
)

robocopy "%SRC%DeepField.vst3" "%VST3DIR%\DeepField.vst3" /E /NFL /NDL /NJH /NJS /NP >nul
if errorlevel 8 (
    echo Copy failed. Close FL Studio and run this again.
    pause
    exit /b 1
)

echo.
echo   Deep Field 1.3.0 installed to:
echo   %VST3DIR%\DeepField.vst3
echo.
if defined INUSE echo   FL Studio still has the old version loaded. Save your project and restart FL Studio.
if defined INUSE echo.
echo   First install? In FL Studio: Options ^> Manage plugins ^> Find installed plugins,
echo   then add "Deep Field" (EtherLiminal) to a mixer track.
echo.
pause
