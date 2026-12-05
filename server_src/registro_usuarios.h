#ifndef REGISTRO_USUARIOS_H
#define REGISTRO_USUARIOS_H

#include <mutex>
#include <string>
#include <vector>

#include "../common_src/usuarios.h"

/*
 * Usuarios y contraseñas. Se guardan en "usuarios.db", en la carpeta de pedidos.db:
 *     # gestor-usuarios v1
 *     usuario rol sal hash debeCambiar
 * La contraseña no se guarda: sólo un SHA-256 repetido con una "sal" al azar por usuario.
 *
 * Los usuarios son fijos (USUARIOS_INICIALES en registro_usuarios.cpp), cada uno con su
 * contraseña inicial: la primera vez, y cada vez que el administrador la resetea, al entrar
 * se pide cambiarla. Si se agrega un usuario a esa lista, aparece solo al abrir el servidor.
 * */
class RegistroUsuarios {
private:
    struct Usuario {
        std::string nombre;
        Rol rol = Rol::Carga;
        std::string sal;
        std::string hash;
        bool debeCambiar = true;
    };

    mutable std::mutex mutex;
    std::string ruta;
    std::vector<Usuario> usuarios;

    void cargar();
    void guardar() const;
    Usuario* buscar(const std::string& nombre);
    void ponerContrasenia(Usuario& usuario, const std::string& contrasenia);
    static bool contraseniaCorrecta(const Usuario& usuario, const std::string& contrasenia);

public:
    // `carpeta`: la de pedidos.db.
    explicit RegistroUsuarios(const std::string& carpeta);

    // Comprueba usuario (sin distinguir mayúsculas) y contraseña.
    ResultadoSesion iniciar(const std::string& usuario, const std::string& contrasenia);

    // Cambia la contraseña (pide la actual). Lanza std::invalid_argument si no se puede.
    // Devuelve la sesión (ya sin "debe cambiar").
    ResultadoSesion cambiar(const std::string& usuario, const std::string& actual,
                            const std::string& nueva);

    // Vuelve a la contraseña inicial y pide cambiarla al entrar.
    void resetear(const std::string& usuario);

    std::vector<InfoUsuario> listar() const;
};

#endif
