@echo off
setlocal
chcp 65001 >nul 2>&1
set "ROOT=%~dp0"
if not exist "%ROOT%scripts\usb_stock_sync.py" (
  echo [ERROR] Required script not found: %ROOT%scripts\usb_stock_sync.py
  echo         Please extract the entire ZIP archive before double-clicking this file.
  pause
  exit /b 1
)
set "PY_EXE="
set "PY_VER="
call :find_python
if not defined PY_EXE (
  echo [ERROR] Python 3.10-3.14 was not found on this PC.
  echo         Install Python 3.12 via: winget install -e --id Python.Python.3.12
  echo         Or download from: https://www.python.org/downloads/
  pause
  exit /b 1
)
if defined PY_VER (
  "%PY_EXE%" %PY_VER% -X utf8 "%ROOT%scripts\usb_stock_sync.py" --interactive --interval 60 %*
) else (
  "%PY_EXE%" -X utf8 "%ROOT%scripts\usb_stock_sync.py" --interactive --interval 60 %*
)
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" echo.
if not "%RC%"=="0" echo [EXIT CODE %RC%] If a Python module is missing, run: pip install -r requirements.txt
pause
exit /b %RC%

:find_python
if exist "%ROOT%.venv\Scripts\python.exe" (
  "%ROOT%.venv\Scripts\python.exe" -c "import sys" >nul 2>&1
  if not errorlevel 1 (set "PY_EXE=%ROOT%.venv\Scripts\python.exe" & goto :eof)
)
where py >nul 2>&1
if not errorlevel 1 (
  for %%v in (-3.12 -3.13 -3.11 -3.14 -3.10) do (
    if not defined PY_EXE (
      py %%v -c "import sys" >nul 2>&1
      if not errorlevel 1 (set "PY_EXE=py" & set "PY_VER=%%v")
    )
  )
  if defined PY_EXE goto :eof
)
python -c "import sys; assert sys.version_info >= (3, 10)" >nul 2>&1
if not errorlevel 1 (set "PY_EXE=python" & goto :eof)
python3 -c "import sys; assert sys.version_info >= (3, 10)" >nul 2>&1
if not errorlevel 1 (set "PY_EXE=python3" & goto :eof)
goto :eof
