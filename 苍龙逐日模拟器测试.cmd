@echo off
where py >nul 2>&1
if errorlevel 1 (
  python "%~dp0tools\run_clzr_test.py" %*
) else (
  py -3 "%~dp0tools\run_clzr_test.py" %*
)
if errorlevel 1 (
  pause
  exit /b 1
)
