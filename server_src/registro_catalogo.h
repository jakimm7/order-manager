#ifndef REGISTRO_CATALOGO_H
#define REGISTRO_CATALOGO_H

#include <mutex>
#include <string>

#include "../common_src/catalogo.h"

/*
 * Catálogo de empresas y vendedores de esta instalación (ver common_src/catalogo.h). Se guarda
 * en "catalogo.db" (texto), en la carpeta de pedidos.db. Si no existe, el catálogo está vacío
 * hasta que el administrador lo complete (asistente inicial o pestaña Configuración).
 *
 * Al cargarlo y al guardarlo lo deja como catálogo vigente del servidor (catalogo::establecer),
 * que es el que usan los registros para reconocer a los vendedores.
 * */
class RegistroCatalogo {
private:
    mutable std::mutex mutex;
    std::string ruta;

public:
    // `carpeta`: la de pedidos.db.
    explicit RegistroCatalogo(const std::string& carpeta);

    // El catálogo en texto (para mandarlo a los programas).
    std::string texto() const;

    // Reemplaza el catálogo. Lanza std::invalid_argument si no es válido.
    void guardar(const std::string& texto);
};

#endif
