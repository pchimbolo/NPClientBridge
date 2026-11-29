@echo off
setlocal
cd /d "%~dp0"
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist bin mkdir bin
if not exist obj mkdir obj
rc /nologo /fo obj\NPClientBridge.res src\NPClientBridge.rc || exit /b 1
cl /nologo /O2 /MT /W4 /EHsc /LD /Foobj\ src\NPClientBridge.cpp obj\NPClientBridge.res ^
   /link /DEF:src\NPClientBridge.def /OUT:bin\NPClient64.dll /IMPLIB:obj\NPClient64.lib user32.lib || exit /b 1
echo Built bin\NPClient64.dll
rc /nologo /fo obj\Reapply.res src\Reapply.rc || exit /b 1
cl /nologo /O2 /MT /W4 /EHsc /DUNICODE /D_UNICODE /Foobj\ src\Reapply.cpp obj\Reapply.res ^
   /link /OUT:bin\NPClientBridge-Reapply.exe /SUBSYSTEM:WINDOWS ^
   /MANIFEST:EMBED /MANIFESTUAC:"level='requireAdministrator'" user32.lib version.lib || exit /b 1
echo Built bin\NPClientBridge-Reapply.exe
