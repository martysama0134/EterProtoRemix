@echo off
rem Interactive cmd shell with the VS toolchain: tools\dev.bat [x64^|x86]. Scripts use tools\build.py instead.
setlocal
set "ARCH=%~1"
if "%ARCH%"=="" set "ARCH=x64"
if /i "%ARCH%"=="x86" (set "VCARCH=x64_x86") else (set "VCARCH=x64")
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (
  echo no Visual Studio with the C++ tools found
  exit /b 1
)
endlocal & set "VS=%VS%" & set "VCARCH=%VCARCH%"
rem vcvarsall runs vswhere from PATH.
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
call "%VS%\VC\Auxiliary\Build\vcvarsall.bat" %VCARCH% >nul
rem A VS install without the CMake component: borrow CMake + Ninja from another one.
where cmake >nul 2>nul && goto :done
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -all -prerelease -products * -property installationPath`) do (
  if exist "%%i\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" (
    set "PATH=%%i\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%%i\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
    goto :done
  )
)
:done
set VS=
set VCARCH=
if not defined VCPKG_ROOT echo warning: set VCPKG_ROOT to your vcpkg clone
