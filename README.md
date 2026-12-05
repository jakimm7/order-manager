# Order Manager — Tablero de pedidos

Sistema cliente-servidor en **C++17 + Qt6** para gestionar los pedidos de una distribuidora en red local: carga de notas de pedido en PDF, seguimiento del armado, bordado, entrega y facturación, una pantalla grande para el depósito y estadísticas de ventas.

Está pensado para varias PCs con Windows 10/11 en la misma LAN: una PC principal corre el servidor y las demás (carga, depósito, facturación, TV) se conectan a ella y se **actualizan solas**.

---

## Características

### Pedidos
- **Carga desde la nota de pedido en PDF**: se leen automáticamente fecha, cliente, vendedor, número de NP, orden de compra y monto neto (con `pdftotext`). También se pueden cargar a mano.
- **Estados por pedido**: facturado, completo (quién lo armó y en cuántos bultos), mercadería en stock/faltante, bordado/estampado (no enviado, en proceso, terminado, no lleva), entrega (no entregado, parcial, entregado, con registro de repartidores), tipo de envío (expreso, retiro, entrega) y "espera pago".
- **Resaltado**: los pedidos listos que esperan en el depósito se marcan en turquesa; los que esperan pago, en rojo.
- **Historial**: los pedidos entregados y facturados salen de la pantalla y pasan al historial; los muy viejos se archivan.
- **Visor de la nota**: el PDF de cada pedido queda guardado en el servidor y se puede ver desde cualquier PC.

### Pantalla para TV
- Muestra los pedidos abiertos en letra grande, en páginas que rotan solas.
- Se actualiza al instante y, si se corta la conexión, sigue mostrando lo último con un aviso.
- Evita que Windows apague el monitor. Teclas: `F11` pantalla completa · `T` tema · `←/→` página · `+/−/0` tamaño de letra · `C` cambiar servidor · `F5` actualizar.

### Facturación
- **Observador de facturas** (`observador.exe`): corre oculto en la PC donde el sistema de facturación guarda los PDF y le envía al servidor cada comprobante nuevo.
- Facturas, proformas y notas de crédito/débito por empresa y vendedor, con estado de pago (impaga, parcial, pagada).

### Compras
- Registro de órdenes de compra a proveedores, con su PDF.

### Estadísticas
- Ventas por mes, ranking de vendedores, de armadores y de repartidores, y tiempos de entrega.
- Reporte de pedidos pendientes con fecha estimada de entrega.

### Usuarios y roles
Inicio de sesión con usuario y contraseña (hash SHA-256 con sal e iteraciones). El administrador agrega y quita usuarios, les cambia el rol y les resetea la contraseña con una temporal que se pide cambiar al entrar. Lo que se ve depende del rol:

| Rol | Puede |
|---|---|
| **Administrador** | Todo, incluida la gestión de usuarios y el reseteo de contraseñas |
| **Carga** | Cargar y modificar pedidos, ver estadísticas |
| **Depósito** | Marcar pedido completo, mercadería y bordado |
| **Facturación** | Marcar facturado y manejar las facturas |

### Infraestructura
- **Protocolo binario propio sobre TCP** (puerto `47100`), tolerante a envíos parciales, con notificación de cambios por *long polling* (las PCs se enteran al instante).
- **SQLite embebido** (incluido en el repo, sin dependencias externas) con transacciones: un corte de luz no deja la base a medias.
- **Respaldos diarios** automáticos de las bases.
- **Actualización automática**: el servidor reparte la versión nueva a las demás PCs; los programas abiertos se cierran y se vuelven a abrir solos, sin pedir de nuevo la contraseña.
- Tema claro / oscuro.

### Configuración por instalación
Ningún dato propio de la empresa está en el código: usuarios, empresas que facturan y vendedores se cargan **la primera vez que se abre el programa** (ver [Primer uso](#primer-uso)) y se guardan sólo en la PC principal.

---

## Arquitectura

```
                     ┌──────────────────────────────┐
                     │     PC principal             │
                     │  servidor.exe  (TCP 47100)   │
                     │  pedidos.db · facturas.db    │
                     │  usuarios.db · notas/ · PDFs │
                     └──────────────┬───────────────┘
                                    │ LAN
        ┌───────────────┬───────────┼───────────────┬──────────────────┐
        │               │           │               │                  │
   carga.exe       carga.exe    carga.exe      pantalla.exe      observador.exe
   (carga)        (depósito)  (facturación)     (TV)          (PC de facturación,
                                                                  oculto)
```

| Ejecutable | Carpeta | Descripción |
|---|---|---|
| `servidor` | `server_src/` | Servidor multihilo: pedidos, facturas, compras, usuarios, distribución de actualizaciones |
| `carga` | `carga_src/` | App Qt principal (login + pestañas según el rol). `deposito` y `facturacion` son el mismo programa, para accesos directos viejos |
| `pantalla` | `pantalla_src/` | Tablero de pantalla completa para TV |
| `observador` | `observador_src/` | Servicio sin ventana que vigila las carpetas de facturas |
| `actualizar` | `actualizador_src/` | Descarga de la PC principal los archivos del programa que cambiaron |

Código compartido:
- `common_src/` — sockets, protocolo, modelo de datos (pedido, factura, compra, usuario), SHA-256, utilidades.
- `app_src/` — lo común a las apps Qt: conexión en segundo plano, lectura de PDF, tema, reinicio automático.
- `third_party/sqlite/` — amalgamación oficial de SQLite (dominio público).

---

## Compilación

Requisitos: CMake ≥ 3.16, compilador con C++17 y, para las apps con ventana, **Qt6** (Widgets y Network). Sin Qt6 se compilan sólo el servidor, el observador y el actualizador.

En tiempo de ejecución, la lectura de PDF usa `pdftotext` y `pdftoppm` (poppler).

### Linux

```bash
sudo apt install build-essential cmake qt6-base-dev poppler-utils
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

Para probar que el protocolo tolera envíos/recepciones parciales:

```bash
cmake -S . -B build -DWRAPSOCKS=ON
```

### Windows (paquete listo para distribuir)

Desde la terminal **MSYS2 UCRT64**, en la carpeta del proyecto:

```bash
./windows/empaquetar.sh [carpeta donde corre el programa en esta PC]
```

El script instala las dependencias (gcc, CMake, Ninja, Qt6, poppler), compila, junta las DLLs necesarias y arma `dist/TableroPedidos/`, que se copia tal cual a las PCs (no necesitan instalar nada). También escribe `version.txt`; si se le pasa la carpeta de la PC principal, copia ahí el programa nuevo **sin tocar los datos**, y el resto de las PCs se actualiza solo en menos de un minuto.

---

## Uso

### Primer uso

Con el servidor recién instalado (sin usuarios), el programa de carga muestra un **asistente de configuración inicial** en lugar del inicio de sesión:

1. Crear el usuario **administrador** y su contraseña.
2. Cargar las **empresas** que facturan (nombre como figura en las facturas y un nombre corto para la pestaña).
3. Cargar los **vendedores** (iniciales, nombre y número con el que figuran en las notas de pedido).

Después, el administrador puede cambiar todo desde las pestañas **Usuarios** y **Configuración**.

### Windows

1. **PC principal**: `1 - Iniciar servidor.bat` (abre el servidor minimizado; se cierra escribiendo `q` y Enter en su ventana).
2. Una sola vez, en la PC principal: `Permitir en el firewall (una vez, en la PC de carga).bat` para habilitar el puerto 47100 en la red local.
3. **Todas las PCs**: `2 - Entrar al sistema.bat`. La primera vez pide la IP de la PC principal (se ve abajo a la derecha en el programa) y la guarda.
4. **TV**: `Pantalla (TV, sin usuario).bat`.

### Línea de comandos

```bash
servidor <puerto> <ruta/a/pedidos.db>
carga    [host] [puerto]
pantalla [host] [puerto] [--ventana]
observador [carpeta de configuración]
actualizar <host> <puerto>
```

Los datos del servidor (`pedidos.db`, `facturas.db`, `usuarios.db`, `catalogo.db`, `notas/`, `pdf_facturas/`, `pdf_compras/`, `respaldos/`) quedan en la carpeta de `pedidos.db`. Ninguno se reparte a las demás PCs ni se sube al repositorio.

---

## Estructura del repositorio

```
├── CMakeLists.txt
├── server_src/         Servidor
├── carga_src/          App de carga / depósito / facturación (Qt)
├── pantalla_src/       Pantalla para TV (Qt)
├── observador_src/     Observador de facturas
├── actualizador_src/   Actualizador
├── app_src/            Código común de las apps Qt
├── common_src/         Código común a todo (red, protocolo, modelo)
├── third_party/sqlite/ SQLite
└── windows/            Scripts .bat y script de empaquetado
```

---

## Adaptarlo a otra empresa

Usuarios, empresas, vendedores y apodos se configuran desde el programa (ver [Primer uso](#primer-uso)), sin tocar el código. Lo que sí depende del formato de los documentos de cada empresa es la **lectura de PDF**:

- `app_src/nota_pedido.cpp`: nota de pedido (número, fecha, cliente, vendedor, orden de compra, subtotal).
- `app_src/factura_pdf.cpp`: facturas, notas de crédito/débito y proformas.
- `app_src/orden_compra_pdf.cpp`: órdenes de compra.

Si tus PDF tienen otro formato, esos son los archivos a ajustar. Los pedidos también se pueden cargar a mano, sin PDF.

---

## Licencia

[MIT](LICENSE): se puede usar, copiar, modificar y distribuir libremente, también con fines comerciales, manteniendo el aviso de copyright. SQLite (`third_party/sqlite/`) es de dominio público; Qt6 se usa bajo LGPL v3 con enlace dinámico.
