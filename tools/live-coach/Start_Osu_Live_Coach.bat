@echo off
setlocal
set "data=%LOCALAPPDATA%\OsuLiveCoach"
if not exist "%data%" mkdir "%data%"
cd /d "%data%" || exit /b 1
echo Starting osu! Live Coach on http://127.0.0.1:8765 ...
start "" "http://127.0.0.1:8765"
py "%~dp0coach_server.py" --upload-dir "%data%\coach_uploaded_replays" --host 127.0.0.1 --port 8765 --preload 20
pause
