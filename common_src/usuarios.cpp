#include "usuarios.h"

namespace rol {

std::string nombre(Rol rol) {
    switch (rol) {
        case Rol::Administrador:
            return "Administrador";
        case Rol::Deposito:
            return "Depósito";
        case Rol::Facturacion:
            return "Facturación";
        case Rol::Carga:
            break;
    }
    return "Carga";
}

}  // namespace rol
