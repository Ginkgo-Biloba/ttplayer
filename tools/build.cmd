@echo off
setlocal enabledelayedexpansion
call "%~dp0setup.cmd"

set "CFG=%~1"
if "%CFG%"=="" set "CFG=Debug"

set "ROOT_DIR=%~dp0.."
set "BUILD_DIR=%ROOT_DIR%\build\%CFG%"
set "INSTALL_DIR=%ROOT_DIR%\install\%CFG%"

if not exist "%BUILD_DIR%\CMakeCache.txt" (
  "%CMAKE_EXE%" -S "%ROOT_DIR%" -B "%BUILD_DIR%" -G Ninja ^
    -DCMAKE_BUILD_TYPE=%CFG% ^
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON ^
    -DCMAKE_INSTALL_PREFIX="%INSTALL_DIR%"
  if errorlevel 1 exit /b 1
)

"%CMAKE_EXE%" --build "%BUILD_DIR%"
if errorlevel 1 exit /b 1

"%CTEST_EXE%" --test-dir "%BUILD_DIR%" --output-on-failure
if errorlevel 1 exit /b 1

taskkill /F /IM TTPlayer.exe >nul 2>&1
taskkill /F /IM SkinViewer.exe >nul 2>&1
taskkill /F /IM AudioTest.exe >nul 2>&1
"%CMAKE_EXE%" --install "%BUILD_DIR%"
if errorlevel 1 exit /b 1

exit /b 0
