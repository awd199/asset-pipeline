@echo off
setlocal
node "%~dp0pipeline.cjs" %*
exit /b %errorlevel%
