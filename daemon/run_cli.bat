@echo off
chcp 65001 >nul
echo Starting ClawdIO control panel...
uv run python cli.py
pause
