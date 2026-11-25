@echo off
rem Builds the x64 release exes, the package zip and the installer into dist\ (see installer\README.md).
python "%~dp0installer\make_installer.py" %*
exit /b %ERRORLEVEL%
