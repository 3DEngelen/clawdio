@echo off
chcp 65001 >nul
echo Starting ClawdIO (GUI)...
uv run python gui\app_gui.py
if errorlevel 1 (
    echo.
    echo ClawdIO exited with an error.
    pause
)
