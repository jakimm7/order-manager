@echo off
rem PC que proyecta los pedidos. La primera vez pregunta la IP de la PC de carga
rem (aparece abajo a la derecha en el programa de carga).
rem Antes de abrir el programa lo actualiza desde la PC principal.
setlocal
cd /d "%~dp0"
set "PUERTO=47100"
set "IP="

rem La IP la guarda la pantalla en el registro de Windows la primera vez que se abre.
for /f "tokens=2,*" %%a in ('reg query "HKCU\Software\GestorPedidos\Pantalla de pedidos\servidor" /v host 2^>nul ^| findstr /i /c:"host"') do set "IP=%%b"
for /f "tokens=2,*" %%a in ('reg query "HKCU\Software\GestorPedidos\Pantalla de pedidos\conexion" /v puerto 2^>nul ^| findstr /i /c:"puerto"') do set "PUERTO=%%b"

if defined IP if exist "actualizar.exe" actualizar.exe %IP% %PUERTO%
start "" pantalla.exe
