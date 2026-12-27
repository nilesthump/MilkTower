@echo off
pushd "%~dp0" || exit /b 1
MilkHeadless.exe --play
popd
pause
