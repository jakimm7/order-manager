#!/usr/bin/env bash
#
# Compila el tablero de pedidos para Windows y arma la carpeta dist/TableroPedidos, lista
# para copiar a las PCs con Windows 10/11 (no necesitan instalar nada más).
#
# Ejecutar desde la terminal "MSYS2 UCRT64" (https://www.msys2.org), parado en la carpeta
# del proyecto:
#
#     ./windows/empaquetar.sh [carpeta donde corre el programa en esta PC]
#
# Actualizaciones automáticas: el servidor reparte a las demás PCs el programa de SU carpeta
# (la de pedidos.db), con la versión que dice version.txt. Este script escribe version.txt
# en dist/TableroPedidos y, si se le pasa una carpeta (por ejemplo /c/TableroPedidos),
# también copia ahí el programa nuevo (sin tocar sus datos). Las demás PCs se actualizan
# solas en menos de un minuto (los programas abiertos se cierran y se vuelven a abrir).
#
set -euo pipefail

if [[ "${MSYSTEM:-}" != "UCRT64" ]]; then
    echo "Ejecutá este script desde la terminal 'MSYS2 UCRT64' (no desde MSYS ni MINGW64)." >&2
    exit 1
fi

echo "==> Instalando compilador, Qt6 y poppler (pdftotext)..."
pacman -S --needed --noconfirm \
    mingw-w64-ucrt-x86_64-gcc \
    mingw-w64-ucrt-x86_64-cmake \
    mingw-w64-ucrt-x86_64-ninja \
    mingw-w64-ucrt-x86_64-qt6-base \
    mingw-w64-ucrt-x86_64-qt6-tools \
    mingw-w64-ucrt-x86_64-poppler

INSTALADO="${1:-}"
if [[ -n "$INSTALADO" && ! -d "$INSTALADO" ]]; then
    echo "No existe la carpeta $INSTALADO" >&2
    exit 1
fi

# Windows no deja reemplazar un .exe abierto. El observador de facturas (si esta PC lo tiene)
# se cierra solo y se vuelve a abrir al final.
observador_abierto=""
if tasklist //FI "IMAGENAME eq observador.exe" 2>/dev/null | grep -qi "observador.exe"; then
    taskkill //IM observador.exe //F >/dev/null 2>&1 && observador_abierto="si"
fi
abiertos=""
for programa in servidor.exe carga.exe deposito.exe facturacion.exe pantalla.exe actualizar.exe; do
    if tasklist //FI "IMAGENAME eq $programa" 2>/dev/null | grep -qi "$programa"; then
        abiertos="$abiertos $programa"
    fi
done
if [[ -n "$abiertos" ]]; then
    echo "Cerrá primero estos programas en esta PC:$abiertos" >&2
    echo "(el servidor se cierra escribiendo q y Enter en su ventana)." >&2
    exit 1
fi

# Si la carpeta del proyecto se movió (por ejemplo, de Descargas a otra carpeta), la compilación
# anterior quedó atada a la ubicación vieja y CMake se niega a usarla: se borra y se rehace.
# Sólo tiene archivos intermedios de la compilación, ningún dato.
if [[ -f build-windows/CMakeCache.txt ]]; then
    origen="$(sed -n 's/^CMAKE_HOME_DIRECTORY:INTERNAL=//p' build-windows/CMakeCache.txt)"
    actual="$(pwd -W)"
    if [[ "${origen,,}" != "${actual,,}" ]]; then
        echo "==> El proyecto cambió de carpeta: se rehace la compilación desde cero."
        rm -rf build-windows
    fi
fi

echo "==> Compilando..."
cmake -S . -B build-windows -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-windows

DIST="dist/TableroPedidos"
echo "==> Armando $DIST..."
# Se borra el programa anterior pero NUNCA los datos: pedidos, facturas, notas y PDF de facturas, respaldos y la IP.
mkdir -p "$DIST"
find "$DIST" -mindepth 1 -maxdepth 1 \
    ! -name '*.db*' ! -name 'respaldos' ! -name 'notas' ! -name 'pdf_facturas' ! -name 'pdf_compras' ! -name 'tmp_observador' \
    ! -name 'servidor de carga.txt' ! -name 'observador.txt' ! -name 'observador_*' \
    -exec rm -rf {} +
cp build-windows/servidor.exe build-windows/carga.exe build-windows/deposito.exe \
    build-windows/facturacion.exe build-windows/pantalla.exe build-windows/actualizar.exe \
    build-windows/observador.exe "$DIST/"
cp /ucrt64/bin/pdftotext.exe "$DIST/"
# pdftoppm: convierte la nota de pedido en imágenes para verla dentro del programa (reporte).
cp /ucrt64/bin/pdftoppm.exe "$DIST/"

# DLLs y plugins de Qt (ventanas, estilos, imágenes).
WINDEPLOYQT="$(command -v windeployqt6 || command -v windeployqt-qt6 || command -v windeployqt || true)"
if [[ -z "$WINDEPLOYQT" ]]; then
    echo "No se encontró windeployqt (paquete mingw-w64-ucrt-x86_64-qt6-tools)." >&2
    exit 1
fi
"$WINDEPLOYQT" --release --no-translations --dir "$DIST" "$DIST/carga.exe" "$DIST/deposito.exe" "$DIST/facturacion.exe" \
    "$DIST/pantalla.exe"

# El resto de las DLLs de MSYS2 que usan los .exe y los plugins (runtime de C++, las de
# poppler para pdftotext, etc.). Se repite hasta que no falte ninguna.
dlls_faltantes() {
    find "$DIST" \( -name '*.exe' -o -name '*.dll' \) -print0 |
        xargs -0 ldd 2>/dev/null |
        awk '$3 ~ /^\/ucrt64\// {print $3}' |
        sort -u |
        while read -r dll; do
            [[ -f "$DIST/$(basename "$dll")" ]] || echo "$dll"
        done
}
while true; do
    faltan="$(dlls_faltantes)"
    [[ -z "$faltan" ]] && break
    while read -r dll; do cp "$dll" "$DIST/"; done <<< "$faltan"
done

cp windows/*.bat "$DIST/"
cp README.md "$DIST/LEEME.md"

# Versión que reparte el servidor (se escribe al final: con ella, las PCs se actualizan).
VERSION="$(date '+%Y-%m-%d %H:%M')"
printf '%s\r\n' "$VERSION" > "$DIST/version.txt"

if [[ -n "$INSTALADO" ]]; then
    echo "==> Copiando el programa a $INSTALADO (sin tocar pedidos, notas, respaldos ni la IP)..."
    tar -C "$DIST" \
        --exclude='./*.db*' --exclude='./notas' --exclude='./pdf_facturas' --exclude='./pdf_compras' --exclude='./respaldos' \
        --exclude='./tmp_observador' --exclude='./observador.txt' --exclude='./observador_*' \
        --exclude='./servidor de carga.txt' --exclude='./version.txt' -cf - . |
        tar -C "$INSTALADO" -xf -
    printf '%s\r\n' "$VERSION" > "$INSTALADO/version.txt"
    # Los .bat de antes del inicio de sesión ya no sirven.
    rm -f "$INSTALADO/1 - PC de carga (servidor y carga).bat" "$INSTALADO/2 - PC de pantalla.bat" \
        "$INSTALADO/3 - Otra PC de carga (sin servidor).bat" \
        "$INSTALADO/4 - PC de deposito (completo, mercaderia y bordado).bat" \
        "$INSTALADO/5 - PC de facturacion (solo facturado).bat" "$INSTALADO/Solo servidor.bat"
fi

if [[ -n "$observador_abierto" ]]; then
    destino="${INSTALADO:-$DIST}"
    (cd "$destino" && cmd //c start "" observador.exe)
fi

echo
echo "Listo: $DIST (versión $VERSION)"
if [[ -n "$INSTALADO" ]]; then
    echo "Programa actualizado en $INSTALADO."
fi
echo "En la PC principal: '1 - Iniciar servidor.bat' y después '2 - Entrar al sistema.bat'."
echo "En las demás PCs (carga, depósito, facturación): '2 - Entrar al sistema.bat' (se actualizan"
echo "solas). En la TV: 'Pantalla (TV, sin usuario).bat'. Los .bat no se reparten solos."
