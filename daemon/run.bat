@echo off
echo Installing Daemon dependencies...
pip install -r requirements.txt
echo.
echo Starting ClawdIO Daemon...
python daemon.py
pause
