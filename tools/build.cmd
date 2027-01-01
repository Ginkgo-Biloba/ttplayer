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

powershell -NoProfile -Command "$dir = [System.IO.Path]::GetFullPath('%INSTALL_DIR%'); $procs = Get-CimInstance Win32_Process | Where-Object { $_.ExecutablePath -and $_.ExecutablePath.StartsWith($dir, [System.StringComparison]::OrdinalIgnoreCase) }; foreach ($p in $procs) { $np = Get-Process -Id $p.ProcessId -ErrorAction SilentlyContinue; if ($np) { $null = $np.CloseMainWindow(); if (-not $np.WaitForExit(1500)) { Stop-Process -Id $np.Id -Force -ErrorAction SilentlyContinue } } }" >nul 2>&1
"%CMAKE_EXE%" --install "%BUILD_DIR%" > nul
if errorlevel 1 exit /b 1

exit /b 0
