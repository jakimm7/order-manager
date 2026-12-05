#ifndef USUARIOS_H
#define USUARIOS_H

#include <cstdint>
#include <string>

// Qué puede hacer cada usuario.
//  - Administrador: todo (todas las pestañas y acciones, y resetear contraseñas).
//  - Carga: cargar y modificar pedidos, y ver las estadísticas.
//  - Deposito: marcar Pedido (completo), Mercadería y Bordado.
//  - Facturacion: marcar Facturado y manejar las facturas.
enum class Rol : uint8_t {
    Administrador = 0,
    Carga = 1,
    Deposito = 2,
    Facturacion = 3,
};

// Un usuario, como lo lista el servidor (sin contraseña).
struct InfoUsuario {
    std::string usuario;
    Rol rol = Rol::Carga;
    bool debeCambiar = false;  // todavía tiene la contraseña inicial
};

// Respuesta a IniciarSesion.
struct ResultadoSesion {
    bool exito = false;
    std::string mensaje;
    std::string usuario;  // como está escrito en el servidor ("Santi")
    Rol rol = Rol::Carga;
    bool debeCambiar = false;  // tiene que cambiar la contraseña antes de seguir
};

namespace rol {

// "Administrador", "Carga", "Depósito", "Facturación".
std::string nombre(Rol rol);

}  // namespace rol

#endif
