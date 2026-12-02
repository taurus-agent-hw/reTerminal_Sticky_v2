@echo off
chcp 65001 >nul 2>&1
set "ROOT=%~dp0"
set "PY_CMD="
where py >nul 2>&1 && (
  for %%v in (3.12 3.13 3.11 3.14 3.10) do (
    if not defined PY_CMD py -%%v -c "import sys" >nul 2>&1 && set "PY_CMD=py -%%v"
  )
)
if not defined PY_CMD where python >nul 2>&1 && set "PY_CMD=python"
if not defined PY_CMD (
  echo [ERROR] Python 3.10-3.14 not found. Installing Python 3.12 is recommended:
  echo         winget install -e --id Python.Python.3.12
  pause
  exit /b 1
)
%PY_CMD% -X utf8 "%ROOT%scripts\update_sticky.py" %*
pause
