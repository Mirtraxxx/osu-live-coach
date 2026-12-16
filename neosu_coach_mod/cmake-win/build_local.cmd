@echo off
setlocal
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
if %ERRORLEVEL% neq 0 exit /b %ERRORLEVEL%

set "PATH=%~dp0shader-tools;%~dp0..\.build-venv\Scripts;C:\Users\Mirtrax\AppData\Local\bin\NASM;%PATH%"
cd /d "%~dp0"

set "BUILD_DIR=%cd%\b"
set "INSTALL_PREFIX=%cd%\d"

if not exist "%BUILD_DIR%" mkdir "%BUILD_DIR%"
if not exist "%INSTALL_PREFIX%" mkdir "%INSTALL_PREFIX%"

echo === CONFIGURING NEOMOD SUPERBUILD (NINJA + MSVC) ===
cmake -S . -B "%BUILD_DIR%" -G Ninja ^
    -DCMAKE_INSTALL_PREFIX="%INSTALL_PREFIX%" ^
    -DCMAKE_BUILD_TYPE=Release ^
    -DWITH_LIVEPP=OFF ^
    -DCMAKE_C_COMPILER=cl ^
    -DCMAKE_CXX_COMPILER=cl ^
    -DCMAKE_CXX_FLAGS="/DWIN32 /D_WINDOWS /EHs-c-"
if %ERRORLEVEL% neq 0 exit /b %ERRORLEVEL%

echo === BUILDING SUPERBUILD DEPS + PROJECT ===
cmake --build "%BUILD_DIR%" --parallel 16
if %ERRORLEVEL% neq 0 exit /b %ERRORLEVEL%

echo === BUILDING MAIN NEOMOD TARGET ===
cmake --build "%BUILD_DIR%\neomod" --parallel 16
if %ERRORLEVEL% neq 0 exit /b %ERRORLEVEL%

echo === INSTALLING NEOMOD ===
cmake --install "%BUILD_DIR%\neomod"
if %ERRORLEVEL% neq 0 exit /b %ERRORLEVEL%

echo === BUILD COMPLETE: %INSTALL_PREFIX%\bin\neomod.exe ===
