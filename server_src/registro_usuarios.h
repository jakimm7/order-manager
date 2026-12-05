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
 * Ningún usuario está en el código: la primera vez el sistema no tiene usuarios y el programa
 * de carga muestra el asistente inicial, que crea el administrador. Después el administrador
 * agrega, quita y cambia usuarios desde la pestaña Usuarios. Los usuarios nuevos (y los que
 * el administrador resetea) reciben una contraseña temporal que se pide cambiar al entrar.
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
    size_t administradores() const;
    // Guarda; si no se puede, deja la lista como estaba (`anterior`) y relanza.
    void guardarO(std::vector<Usuario> anterior);

public:
    // `carpeta`: la de pedidos.db.
    explicit RegistroUsuarios(const std::string& carpeta);

    // Si todavía no hay ningún usuario (falta la configuración inicial).
    bool vacio() const;

    // Sólo si no hay ningún usuario: crea el primer administrador (con su contraseña
    // definitiva). Lanza std::invalid_argument si no se puede.
    void crearAdministradorInicial(const std::string& usuario, const std::string& contrasenia);

    // Comprueba usuario (sin distinguir mayúsculas) y contraseña.
    ResultadoSesion iniciar(const std::string& usuario, const std::string& contrasenia);

    // Cambia la contraseña (pide la actual). Lanza std::invalid_argument si no se puede.
    // Devuelve la sesión (ya sin "debe cambiar").
    ResultadoSesion cambiar(const std::string& usuario, const std::string& actual,
                            const std::string& nueva);

    // Operaciones del administrador `quien`. Lanzan std::invalid_argument si no se puede
    // (usuario repetido o inexistente, quitarse a sí mismo, dejar el sistema sin
    // administradores...).
    // Usuario nuevo con una contraseña temporal (la cambia al entrar).
    void crear(const std::string& usuario, Rol rol, const std::string& temporal);
    void eliminar(const std::string& usuario, const std::string& quien);
    void cambiarRol(const std::string& usuario, Rol rol, const std::string& quien);
    // Le pone una contraseña temporal y pide cambiarla al entrar.
    void resetear(const std::string& usuario, const std::string& temporal);

    std::vector<InfoUsuario> listar() const;
};

#endif
