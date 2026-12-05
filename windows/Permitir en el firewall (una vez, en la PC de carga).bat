@echo off
rem Permite que la PC de pantalla se conecte al servidor (puerto 47100), solo desde la red local.
rem Necesita permisos de administrador: si no los tiene, los pide.
net session >nul 2>&1
if errorlevel 1 (
    powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b
)
netsh advfirewall firewall delete rule name="Gestor de pedidos (servidor)" >nul 2>&1
netsh advfirewall firewall add rule name="Gestor de pedidos (servidor)" dir=in action=allow protocol=TCP localport=47100 remoteip=localsubnet profile=any
if errorlevel 1 (
    echo.
    echo No se pudo agregar la regla.
) else (
    echo.
    echo Listo: la pantalla ya se puede conectar a esta PC por el puerto 47100.
)
pause
