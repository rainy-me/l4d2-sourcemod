@echo off
chcp 65001 >nul
setlocal
set "PLUGINS="
rem Steam 레지스트리 + libraryfolders.vdf 에서 L4D2 설치 폴더를 찾는다 (reinstall.py와 같은 방식)
for /f "tokens=2*" %%a in ('reg query "HKLM\SOFTWARE\WOW6432Node\Valve\Steam" /v InstallPath 2^>nul ^| find "REG_SZ"') do set "STEAM=%%b"
if defined STEAM for /f "usebackq tokens=1*" %%a in ("%STEAM%\steamapps\libraryfolders.vdf") do if "%%~a"=="path" if exist "%%~b\steamapps\common\Left 4 Dead 2\left4dead2.exe" set "PLUGINS=%%~b\steamapps\common\Left 4 Dead 2\left4dead2\addons\sourcemod\plugins"
if not defined PLUGINS (
    echo Left 4 Dead 2 설치 폴더를 찾지 못했습니다.
    if "%~1"=="" pause
    exit /b 1
)
if not exist "%PLUGINS%\nextmap.smx" (
    echo plugins 폴더에 nextmap.smx가 없습니다. 이미 비활성화된 상태입니다.
) else (
    move /y "%PLUGINS%\nextmap.smx" "%PLUGINS%\disabled\" >nul && echo nextmap.smx를 disabled 폴더로 옮겼습니다.
)
rem reinstall.cmd가 인자를 넘겨 부를 때는 멈추지 않는다
if "%~1"=="" pause
