@echo off
rem ----------------------------------------------------------------------------
rem  SOLO en la PC principal (la del servidor). Abre el servidor de pedidos
rem  minimizado, si no esta abierto. Los datos quedan en esta carpeta:
rem  pedidos.db, facturas.db, usuarios.db, pdf_facturas, notas y respaldos.
rem  Para cerrarlo: en su ventana, escribir q y Enter.
rem ----------------------------------------------------------------------------
cd /d "%~dp0"
tasklist /fi "imagename eq servidor.exe" | find /i "servidor.exe" >nul
if not errorlevel 1 (
    echo El servidor ya esta abierto.
    timeout /t 3 >nul
    exit /b 0
)
start "Servidor de pedidos - NO CERRAR - q y Enter para cerrar" /min servidor.exe 47100 "%~dp0pedidos.db"
timeout /t 3 /nobreak >nul

rem Si no quedo abierto (por ejemplo, el puerto esta ocupado), mostrar el motivo.
tasklist /fi "imagename eq servidor.exe" | find /i "servidor.exe" >nul
if errorlevel 1 (
    echo No se pudo abrir el servidor de pedidos. Motivo:
    echo.
    servidor.exe 47100 "%~dp0pedidos.db" < nul
    echo.
    pause
    exit /b 1
)
echo Servidor abierto. Ahora se puede entrar con "2 - Entrar al sistema".
timeout /t 3 >nul
