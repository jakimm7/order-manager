#include <filesystem>
#include <exception>
#include <iostream>
#include <string>
#include <vector>

#include "../common_src/plataforma.h"
#include "../common_src/texto.h"

#include "bitacora.h"
#include "registro_facturas.h"
#include "registro_pedidos.h"
#include "registro_usuarios.h"
#include "registro_catalogo.h"
#include "servidor.h"
#include "distribucion.h"
#include "../common_src/actualizacion.h"
#include "../common_src/archivos.h"

int main(int argc, char* argv[]) {
    plataforma::configurarConsola();
    std::vector<std::string> argumentos = plataforma::argumentos(argc, argv);

    if (argumentos.size() != 3) {
        std::cerr << "Uso: servidor <puerto> <archivo_pedidos>\n";
        return 1;
    }
    const std::string& puerto = argumentos[1];
    const std::string& rutaArchivo = argumentos[2];

    try {
        // Primero el catálogo: los registros lo usan al cargar (para reconocer vendedores).
        RegistroCatalogo catalogo(
                std::filesystem::absolute(archivos::ruta(rutaArchivo)).parent_path().u8string());

        RegistroPedidos registro(rutaArchivo);
        if (!registro.copiaDelFormatoAnterior().empty()) {
            bitacora::anotar("El archivo era de una versión anterior y se convirtió. Copia "
                             "del original: " + registro.copiaDelFormatoAnterior());
        }

        // El programa que se reparte a las demás PCs es el de la carpeta de pedidos.db.
        Distribucion distribucion(std::filesystem::absolute(archivos::ruta(rutaArchivo)).parent_path());
        std::string version = actualizacion::leerVersion(archivos::ruta(rutaArchivo).parent_path());
        bitacora::anotar(version.empty()
                                 ? std::string("Sin version.txt: no se reparten actualizaciones.")
                                 : "Versión del programa para repartir: " + version + ".");

        RegistroFacturas facturas(
                std::filesystem::absolute(archivos::ruta(rutaArchivo)).parent_path().u8string());

        RegistroCompras compras(
                std::filesystem::absolute(archivos::ruta(rutaArchivo)).parent_path().u8string());

        RegistroUsuarios usuarios(
                std::filesystem::absolute(archivos::ruta(rutaArchivo)).parent_path().u8string());

        if (usuarios.vacio()) {
            bitacora::anotar("Todavía no hay usuarios: abrí el programa de carga para hacer la "
                             "configuración inicial (crear el administrador, las empresas y los "
                             "vendedores).");
        }

        Servidor servidor(puerto.c_str(), registro, facturas, compras, usuarios, catalogo,
                          distribucion);
        servidor.iniciar();
        bitacora::anotar("Servidor de pedidos escuchando en el puerto " + puerto + ". Pedidos: " +
                         std::to_string(registro.cantidad()) + " (" +
                         std::to_string(registro.cantidadEnPantalla()) + " en pantalla). Facturas: " +
                         std::to_string(facturas.cantidad()) + ".");
        std::cout << "Escribí q y Enter para cerrar el servidor." << std::endl;

        std::string linea;
        bool pidioSalir = false;
        while (std::getline(std::cin, linea)) {
            if (texto::mayusculas(texto::recortar(linea)) == "Q") {
                pidioSalir = true;
                break;
            }
            std::cout << "Escribí q y Enter para cerrar el servidor." << std::endl;
        }
        if (!pidioSalir) {
            // Sin entrada estándar (por ejemplo, iniciado en segundo plano): sigue atendiendo
            // hasta que se cierre el proceso.
            servidor.esperar();
        }

        servidor.detener();
        bitacora::anotar("Servidor cerrado.");

    } catch (const std::exception& e) {
        std::cerr << "Error en el servidor: " << e.what() << '\n'
                  << "Si el puerto está ocupado, puede que el servidor ya esté abierto." << '\n';
        return 1;
    } catch (...) {
        std::cerr << "Error desconocido en el servidor.\n";
        return 1;
    }
    return 0;
}
