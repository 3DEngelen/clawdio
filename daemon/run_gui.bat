@echo off
chcp 65001 >nul
echo Installing Daemon dependencies...
pip install -r requirements.txt
echo.
echo Starting ClawdIO (GUI)...
python gui\app_gui.py
if errorlevel 1 (
    echo.
    echo ClawdIO exited with an error.
    pause
)
