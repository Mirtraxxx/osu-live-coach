@echo off
setlocal
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
if %ERRORLEVEL% neq 0 exit /b %ERRORLEVEL%

set "PATH=%~dp0shader-tools;%~dp0..\.build-venv\Scripts;C:\Users\Mirtrax\AppData\Local\bin\NASM;%PATH%"
cd /d "%~dp0"

cmake --build "%cd%\b\neomod" --parallel 16
if %ERRORLEVEL% neq 0 exit /b %ERRORLEVEL%

cmake --install "%cd%\b\neomod"
if %ERRORLEVEL% neq 0 exit /b %ERRORLEVEL%

echo === FAST REBUILD COMPLETE: %cd%\d\bin\neomod.exe ===
