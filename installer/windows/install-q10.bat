@echo off
rem SPDX-License-Identifier: Apache-2.0
rem Copyright The bb2droid Authors
rem "Install Q10-Droid.bat" at the top of a Q10-Droid zip: double-click on Windows 10 or 11 (fork). It looks for Python and
rem ssh, then runs installer\bb2droid easy on the folder release\ beside it.
setlocal
chcp 65001 >nul
cd /d "%~dp0"
if not exist "installer\bb2droid" goto unzip
if not exist "release\release.json" goto unzip
where ssh >nul 2>nul || goto nossh
set "PY="
py -3 -c "import sys; sys.exit(sys.version_info < (3, 8))" >nul 2>nul && set "PY=py -3"
if not defined PY python -c "import sys; sys.exit(sys.version_info < (3, 8))" >nul 2>nul && set "PY=python"
if not defined PY goto nopython
%PY% -I -B installer\bb2droid easy --release release %*
goto end
:unzip
echo Unzip the whole download first (right-click, Extract All), then open this file in the new folder.
goto end
:nossh
echo Windows' own ssh is missing. Turn on "OpenSSH Client" in Settings, Optional features, then open this again.
goto end
:nopython
echo Python is needed. A page opens now: install Python from it, then open this file again.
start "" "https://www.python.org/downloads/windows/"
:end
echo.
pause
