@echo off
setlocal enabledelayedexpansion

echo ========================================================
echo  SA-MP-MySQL-Plus - Building with MSVC (Visual Studio x86)
echo ========================================================

cd /d "%~dp0"

:: Auto-detect CMake in PATH, WinGet, or Visual Studio
where cmake >nul 2>nul
if errorlevel 1 (
    for /d %%D in ("%LOCALAPPDATA%\Microsoft\WinGet\Packages\Kitware.CMake_*") do (
        for /d %%C in ("%%D\cmake-*\bin") do (
            if exist "%%C\cmake.exe" set "PATH=%%C;!PATH!"
        )
    )
)
where cmake >nul 2>nul
if errorlevel 1 (
    if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" (
        set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;!PATH!"
    ) else if exist "%ProgramFiles%\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" (
        set "PATH=%ProgramFiles%\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;!PATH!"
    ) else if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" (
        set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;!PATH!"
    )
)

where cmake >nul 2>nul
if errorlevel 1 (
    echo [ERROR] CMake could not be found. Please ensure CMake or Visual Studio is installed.
    exit /b 1
)

echo [1/4] Configuring CMake (Win32)...
cmake -B "build" -G "Visual Studio 17 2022" -A Win32 ^
  -DMYSQLPLUS_BUILD_PLUGIN=ON ^
  -DMYSQLPLUS_STATIC_CRT=ON ^
  -DMYSQLPLUS_WARNINGS_AS_ERRORS=ON
if errorlevel 1 (
    echo [ERROR] CMake Win32 configuration failed.
    exit /b %errorlevel%
)

echo [2/4] Compiling Win32 Release binary...
cmake --build "build" --config Release --target mysql --parallel
if errorlevel 1 (
    echo [ERROR] Win32 compilation failed.
    exit /b %errorlevel%
)

echo [3/4] Verifying static CRT linkage, ProductName, and version consistency...
powershell -NoProfile -Command "$ErrorActionPreference='Stop'; $dll=(Resolve-Path 'build\bin\mysql.dll').Path; $bytes=[System.IO.File]::ReadAllBytes($dll); $ascii=[System.Text.Encoding]::ASCII.GetString($bytes); if($ascii -match 'MSVCP\d+\.dll' -or $ascii -match 'VCRUNTIME\d+\.dll'){ throw 'Dynamic MSVC CRT detected in mysql.dll' }; if($ascii -match 'libmariadb\.dll' -or $ascii -match 'libmysql\.dll'){ throw 'Dynamic MariaDB/MySQL DLL reference detected in mysql.dll' }; $pn=[System.Diagnostics.FileVersionInfo]::GetVersionInfo($dll).ProductName; if($pn -ne 'SA-MP-MySQL-Plus'){ throw \"Unexpected ProductName: '$pn'\" }; $cm=Get-Content 'CMakeLists.txt' -Raw; if($cm -notmatch 'project\s*\(\s*SampMySQLPlus\s+VERSION\s+(\d+)\.(\d+)\.(\d+)'){ throw 'Version missing in CMakeLists.txt' }; $v=\"$($Matches[1]).$($Matches[2]).$($Matches[3])\"; $maj=[int]$Matches[1]; $min=[int]$Matches[2]; $pat=[int]$Matches[3]; $inc=Get-Content 'a_mysql.inc' -Raw; if($inc -notmatch \"#define\s+MYSQL_PLUS_VERSION_MAJOR\s+$maj\"){ throw 'MYSQL_PLUS_VERSION_MAJOR mismatch' }; if($inc -notmatch \"#define\s+MYSQL_PLUS_VERSION_MINOR\s+$min\"){ throw 'MYSQL_PLUS_VERSION_MINOR mismatch' }; if($inc -notmatch \"#define\s+MYSQL_PLUS_VERSION_PATCH\s+$pat\"){ throw 'MYSQL_PLUS_VERSION_PATCH mismatch' }; if($inc -notmatch \"#define\s+MYSQL_PLUS_VERSION_STRING\s+\x22$v\x22\"){ throw 'MYSQL_PLUS_VERSION_STRING mismatch' }; $pj=Get-Content 'pawn.json' -Raw | ConvertFrom-Json; if($pj.version -ne $v){ throw 'pawn.json version mismatch' }; Write-Host \"Static CRT, ProductName, and version ($v) verified.\""
if errorlevel 1 (
    echo [ERROR] Verification failed.
    exit /b %errorlevel%
)

echo [4/4] Creating distribution package in dist\...
set "STAGE=package-msvc"
if exist "%STAGE%" rmdir /s /q "%STAGE%"
if not exist "dist" mkdir "dist"

mkdir "%STAGE%\plugins"
mkdir "%STAGE%\components"
mkdir "%STAGE%\pawno\include"
mkdir "%STAGE%\gamemodes"
copy /Y "build\bin\mysql.dll" "%STAGE%\plugins\mysql.dll" >nul
copy /Y "build\bin\mysql.dll" "%STAGE%\components\mysql.dll" >nul
copy /Y "a_mysql.inc" "%STAGE%\pawno\include\a_mysql.inc" >nul
copy /Y "LICENSE" "%STAGE%\LICENSE" >nul
copy /Y "THIRD-PARTY-NOTICES.txt" "%STAGE%\THIRD-PARTY-NOTICES.txt" >nul
copy /Y "Examples.pwn" "%STAGE%\gamemodes\Examples.pwn" >nul

powershell -NoProfile -Command "$ErrorActionPreference='Stop'; $sha=[System.Security.Cryptography.SHA256]::Create(); $h1=[BitConverter]::ToString($sha.ComputeHash([System.IO.File]::ReadAllBytes('%STAGE%\plugins\mysql.dll'))).Replace('-',''); $h2=[BitConverter]::ToString($sha.ComputeHash([System.IO.File]::ReadAllBytes('%STAGE%\components\mysql.dll'))).Replace('-',''); if($h1 -ne $h2){ throw 'plugins/mysql.dll and components/mysql.dll hash mismatch' }; Write-Host ('Packaged binary SHA-256: ' + $h1)"
if errorlevel 1 (
    echo [ERROR] Hash verification failed.
    exit /b %errorlevel%
)

if exist "dist\SA-MP-MySQL-Plus-Windows.zip" del /f /q "dist\SA-MP-MySQL-Plus-Windows.zip"
rem The Windows tar (bsdtar) writes the zip. It is called by its full path: a GNU tar earlier in PATH (Git for
rem Windows, MSYS2, Cygwin) does not write zip files and expands "*" in the wrong folder.
set "WINTAR=%SystemRoot%\System32\tar.exe"
if exist "%WINTAR%" (
    "%WINTAR%" -a -c -f "dist\SA-MP-MySQL-Plus-Windows.zip" -C "%STAGE%" *
) else (
    powershell -NoProfile -Command "Import-Module Microsoft.PowerShell.Archive; Compress-Archive -Path '%STAGE%\*' -DestinationPath 'dist\SA-MP-MySQL-Plus-Windows.zip' -Force"
)
if errorlevel 1 (
    echo [ERROR] Zip archive creation failed.
    exit /b %errorlevel%
)

if exist "%STAGE%" rmdir /s /q "%STAGE%"

echo [SUCCESS] Package created: dist\SA-MP-MySQL-Plus-Windows.zip
echo ========================================================
echo  Build finished successfully.
echo ========================================================
