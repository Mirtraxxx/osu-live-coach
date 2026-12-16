@echo off
cd /d "%~dp0"
echo Starting osu! Live Coach on http://127.0.0.1:8765 ...
start "" "http://127.0.0.1:8765"
py coach_server.py --osu-dir "D:\Games\Osu!" --host 127.0.0.1 --port 8765 --preload 20
pause
