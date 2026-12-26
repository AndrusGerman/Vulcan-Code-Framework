@echo off
setlocal
set "PY=C:\Users\ASUS\.cache\codex-runtimes\codex-primary-runtime\dependencies\python\python.exe"
if not exist "%PY%" set "PY=python"
"%PY%" "%~dp0convertir.py" %*
exit /b %ERRORLEVEL%
