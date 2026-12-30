@echo off
setlocal
"%~dp0bin\asset-pipeline.exe" %*
exit /b %errorlevel%
