@echo off
rem ----------------------------------------------------------------------------
rem  En TODAS las PCs (principal, deposito, facturacion y carga). Actualiza el
rem  programa y pide usuario y contrasenia; segun el usuario se abre lo que
rem  corresponde (todo, deposito, facturacion o solo carga).
rem
rem  En la PC del servidor se conecta solo a esta misma PC (primero hay que abrir
rem  "1 - Iniciar servidor"). En las demas, la primera vez pregunta la IP de la PC
rem  principal y la guarda en "servidor de carga.txt"; para cambiarla, borrar ese
rem  archivo.
rem ----------------------------------------------------------------------------
setlocal
cd /d "%~dp0"
set "PUERTO=47100"
set "ARCHIVO=%~dp0servidor de carga.txt"
set "IP="

tasklist /fi "imagename eq servidor.exe" | find /i "servidor.exe" >nul
if not errorlevel 1 (
    start "" carga.exe localhost %PUERTO%
    exit /b 0
)

if exist "%ARCHIVO%" set /p IP=<"%ARCHIVO%"

if not defined IP (
    echo Escribi la IP de la PC principal y apreta Enter.
    echo Aparece abajo a la derecha en su programa, por ejemplo 192.168.0.15
    echo Si esta ES la PC principal, cerra esto y abri primero "1 - Iniciar servidor".
    echo.
    set /p "IP=IP: "
)

rem Sin espacios (por si se copio con alguno de mas).
if defined IP set "IP=%IP: =%"

if not defined IP (
    echo.
    echo No se ingreso ninguna IP. Volve a abrir este archivo y escribila.
    pause
    exit /b 1
)

> "%ARCHIVO%" echo %IP%

rem Antes de abrir, baja de la PC principal lo que haya cambiado del programa.
if exist "actualizar.exe" actualizar.exe %IP% %PUERTO%
start "" carga.exe %IP% %PUERTO%
