@echo off
setlocal
set "client=%~dp0neosu_client\cmake-win\d\bin\neomod.exe"
rem A separate workspace can reuse the installed game, maps and settings.
if exist "%~dp0neosu_client\launcher-path.txt" set /p "client="<"%~dp0neosu_client\launcher-path.txt"
if not exist "%client%" (
    echo Game executable missing: "%client%"
    if /i not "%~1"=="--check" pause
    exit /b 1
)
for %%F in ("%client%") do cd /d "%%~dpF" || exit /b 1
if /i "%~1"=="--check" (
    echo "%client%" -dx11
    echo Working directory "%CD%"
    exit /b 0
)
start "" "%client%" -dx11
