cmake_minimum_required(VERSION 3.16)
project(tablero_pedidos C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-Wall> $<$<COMPILE_LANGUAGE:CXX>:-Wextra>
                    $<$<COMPILE_LANGUAGE:CXX>:-pedantic>)

if(WIN32)
    # Windows 10/11; sin macros min/max de windows.h; sólo lo esencial de la API.
    add_compile_definitions(_WIN32_WINNT=0x0A00 WIN32_LEAN_AND_MEAN NOMINMAX)
else()
    # Con -std=c++17 estricto las funciones POSIX (strerror_r, fork, localtime_r...) quedan
    # ocultas.
    add_compile_definitions(_POSIX_C_SOURCE=200809L)
endif()

find_package(Threads REQUIRED)

# -DWRAPSOCKS=ON corta send/recv al azar para probar que el protocolo tolera envíos parciales.
option(WRAPSOCKS "Usar common_wrap_socket.cpp para probar envíos/recepciones parciales" OFF)

# ---------------------------------------------------------------- común (servidor y apps)

add_library(common STATIC
    common_src/liberror.cpp
    common_src/resolver.cpp
    common_src/resolvererror.cpp
    common_src/red.cpp
    common_src/socket.cpp
    common_src/protocolo.cpp
    common_src/pedido.cpp
    common_src/factura.cpp
    common_src/usuarios.cpp
    common_src/sha256.cpp
    common_src/archivos_factura.cpp
    common_src/texto.cpp
    common_src/fecha.cpp
    common_src/archivos.cpp
    common_src/plataforma.cpp
    common_src/vendedores.cpp
    common_src/catalogo.cpp
    common_src/importes.cpp
    common_src/actualizacion.cpp
    common_src/reporte.cpp
)

if(WIN32)
    target_link_libraries(common PUBLIC ws2_32 shell32)
endif()

if(WRAPSOCKS AND NOT WIN32)
    target_sources(common PRIVATE common_src/common_wrap_socket.cpp)
    target_compile_definitions(common PRIVATE wrapsocks)
    target_link_options(common INTERFACE -Wl,--wrap=send -Wl,--wrap=recv)
endif()

# ---------------------------------------------------------------- SQLite
# La base de pedidos y facturas del servidor. Va el código fuente oficial de SQLite (un solo
# archivo, de dominio público) para no depender de nada instalado.
add_library(sqlite STATIC third_party/sqlite/sqlite3.c)
target_compile_definitions(sqlite PRIVATE SQLITE_THREADSAFE=1 SQLITE_OMIT_LOAD_EXTENSION
                           SQLITE_DQS=0 SQLITE_DEFAULT_MEMSTATUS=0)
target_compile_options(sqlite PRIVATE -w)
target_link_libraries(sqlite PUBLIC Threads::Threads)

# ---------------------------------------------------------------- servidor

add_executable(servidor
    server_src/server_main.cpp
    server_src/servidor.cpp
    server_src/manejador_cliente.cpp
    server_src/registro_pedidos.cpp
    server_src/registro_facturas.cpp
    server_src/registro_usuarios.cpp
    server_src/registro_observador.cpp
    server_src/registro_compras.cpp
    server_src/registro_catalogo.cpp
    server_src/manejador_observador.cpp
    app_src/factura_pdf.cpp
    app_src/nota_pedido.cpp
    server_src/archivo_pedidos.cpp
    server_src/archivo_notas.cpp
    server_src/base_datos.cpp
    server_src/distribucion.cpp
    server_src/bitacora.cpp
)
target_link_libraries(servidor common sqlite Threads::Threads)

# ---------------------------------------------------------------- actualizador
# Lo corren los .bat de las otras PCs antes de abrir el programa: baja de la PC principal
# los archivos del programa que cambiaron.
add_executable(actualizar actualizador_src/main.cpp)
target_link_libraries(actualizar common Threads::Threads)

# ---------------------------------------------------------------- observador de facturas
# Corre oculto en la PC donde se guardan los PDF de las facturas y se los manda al servidor.
add_executable(observador observador_src/main.cpp)
target_link_libraries(observador common Threads::Threads)

# Con MinGW el servidor, el actualizador y el observador se enlazan estáticos: no necesitan
# DLLs. El observador, sin ventana de consola (-mwindows): no se ve.
if(MINGW)
    target_link_options(servidor PRIVATE -static)
    target_link_options(actualizar PRIVATE -static)
    target_link_options(observador PRIVATE -static -mwindows)
endif()

# ---------------------------------------------------------------- apps con ventana (Qt6)
#   Linux: sudo apt install qt6-base-dev
#   Windows (MSYS2 UCRT64): pacman -S mingw-w64-ucrt-x86_64-qt6-base

find_package(Qt6 COMPONENTS Widgets Network QUIET)
if(Qt6_FOUND)
    set(CMAKE_AUTOMOC ON)

    # Lo que comparten la carga y la pantalla: conexión en segundo plano, estados, PDF.
    add_library(apps_comun STATIC
        app_src/conexion.cpp
        app_src/visual.cpp
        app_src/nota_pedido.cpp
        app_src/factura_pdf.cpp
        app_src/orden_compra_pdf.cpp
        app_src/tema.cpp
        app_src/reinicio.cpp
    )
    target_link_libraries(apps_comun PUBLIC common Qt6::Widgets)

    add_executable(carga
        carga_src/main.cpp
        carga_src/ventana_carga.cpp
        carga_src/dialogo_pedido.cpp
        carga_src/estadisticas.cpp
        carga_src/facturas.cpp
        carga_src/dialogo_login.cpp
        carga_src/pestania_usuarios.cpp
        carga_src/compras.cpp
        carga_src/reporte_pedidos.cpp
        carga_src/configuracion_sistema.cpp
    )
    target_link_libraries(carga apps_comun Qt6::Network)

    # deposito.exe y facturacion.exe: el mismo programa de carga (con usuario y contraseña;
    # lo que se ve depende del usuario). Siguen existiendo para los accesos directos viejos.
    add_executable(deposito
        carga_src/main.cpp
        carga_src/ventana_carga.cpp
        carga_src/dialogo_pedido.cpp
        carga_src/estadisticas.cpp
        carga_src/facturas.cpp
        carga_src/dialogo_login.cpp
        carga_src/pestania_usuarios.cpp
        carga_src/compras.cpp
        carga_src/reporte_pedidos.cpp
        carga_src/configuracion_sistema.cpp
    )
    target_link_libraries(deposito apps_comun Qt6::Network)

    add_executable(facturacion
        carga_src/main.cpp
        carga_src/ventana_carga.cpp
        carga_src/dialogo_pedido.cpp
        carga_src/estadisticas.cpp
        carga_src/facturas.cpp
        carga_src/dialogo_login.cpp
        carga_src/pestania_usuarios.cpp
        carga_src/compras.cpp
        carga_src/reporte_pedidos.cpp
        carga_src/configuracion_sistema.cpp
    )
    target_link_libraries(facturacion apps_comun Qt6::Network)

    add_executable(pantalla
        pantalla_src/main.cpp
        pantalla_src/tablero.cpp
    )
    target_link_libraries(pantalla apps_comun)

    # En Windows, sin ventana de consola detrás.
    set_target_properties(carga deposito facturacion pantalla PROPERTIES WIN32_EXECUTABLE ON)
else()
    message(STATUS "Qt6 no encontrado: sólo se compila el servidor")
endif()
