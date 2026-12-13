@echo off
call "%~dp0pc_env.bat" || exit /b 1
rem di-nx: local toolchain in usogeral (tools\di_env.bat)
cmake --build "%~dp0..\out\host" --target %1 -j %FILA_JOBS%
