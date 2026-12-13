@echo off
chcp 65001 >nul
echo Installing Daemon dependencies...
pip install -r requirements.txt
echo.
echo Starting ClawdIO control panel...
python cli.py
pause
