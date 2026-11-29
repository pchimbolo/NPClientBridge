@echo off
rem Builds the proxy DLL, then the Inno Setup installer into dist\.
setlocal
cd /d "%~dp0"
call "%~dp0build.cmd" || exit /b 1
"C:\Program Files\Inno Setup 7\ISCC.exe" /Q installer\NPClientBridge.iss || exit /b 1
echo Built installer in dist\
