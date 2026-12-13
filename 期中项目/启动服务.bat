@echo off
chcp 65001 >nul
title Karen Server
cd /d "%~dp0"
echo ============================================
echo   Karen server
echo.
echo   Press ENTER to use apikey.txt (recommended)
echo   Or paste your API key and press Enter
echo ============================================
echo.
set LLM_API_KEY=
set /p LLM_API_KEY=API key: 
set WHISPER_MODEL=small
set HF_ENDPOINT=https://hf-mirror.com
set HF_HUB_OFFLINE=1
set SAPI_RATE=-10%
echo.
echo Starting server, keep this window open...
echo.
python app.py
echo.
echo Server stopped. Press any key to close.
pause >nul
