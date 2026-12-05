#include "registro_usuarios.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <stdexcept>

#include "../common_src/archivos.h"
#include "../common_src/sha256.h"

#define NOMBRE_ARCHIVO "usuarios.db"
#define CABECERA "# gestor-usuarios v1"
#define VUELTAS_HASH 20000  // para que probar contraseñas a lo bruto sea lento
#define LARGO_MINIMO 4
#define LARGO_MAXIMO_NOMBRE 40

namespace {

std::string minusculas(std::string texto) {
    std::transform(texto.begin(), texto.end(), texto.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return texto;
}

std::string hashDe(const std::string& sal, const std::string& contrasenia) {
    std::string valor = sal + ":" + contrasenia;
    for (int i = 0; i < VUELTAS_HASH; ++i) {
        valor = sha256Hex(valor + sal);
    }
    return valor;
}

std::string salNueva() {
    std::random_device azar;
    std::ostringstream texto;
    for (int i = 0; i < 4; ++i) {
        texto << std::hex << azar();
    }
    return texto.str();
}

void validarNombre(const std::string& nombre) {
    if (nombre.empty()) {
        throw std::invalid_argument("Falta el nombre del usuario.");
    }
    if (nombre.size() > LARGO_MAXIMO_NOMBRE) {
        throw std::invalid_argument("El nombre del usuario es demasiado largo.");
    }
    if (nombre.find_first_of("\t\r\n") != std::string::npos) {
        throw std::invalid_argument("El nombre no puede tener tabulaciones ni saltos de línea.");
    }
}

void validarContrasenia(const std::string& contrasenia) {
    if (contrasenia.size() < LARGO_MINIMO) {
        throw std::invalid_argument("La contraseña tiene que tener al menos " +
                                    std::to_string(LARGO_MINIMO) + " caracteres.");
    }
    if (contrasenia.find_first_of("\t\r\n") != std::string::npos) {
        throw std::invalid_argument("La contraseña no puede tener tabulaciones ni saltos de línea.");
    }
}

}  // namespace

RegistroUsuarios::RegistroUsuarios(const std::string& carpeta):
        ruta((std::filesystem::u8path(carpeta) / NOMBRE_ARCHIVO).u8string()) {
    cargar();
}

void RegistroUsuarios::cargar() {
    std::ifstream archivo(archivos::ruta(ruta), std::ios::binary);
    if (!archivo.is_open()) {
        return;
    }
    std::string linea;
    if (!std::getline(archivo, linea)) {
        return;
    }
    if (!linea.empty() && linea.back() == '\r') {
        linea.pop_back();
    }
    if (linea != CABECERA) {
        throw std::runtime_error(ruta + " no es un archivo de usuarios válido.");
    }
    while (std::getline(archivo, linea)) {
        if (!linea.empty() && linea.back() == '\r') {
            linea.pop_back();
        }
        if (linea.empty()) {
            continue;
        }
        std::istringstream campos(linea);
        Usuario u;
        std::string rolTexto, debeCambiar;
        if (!std::getline(campos, u.nombre, '\t') || !std::getline(campos, rolTexto, '\t') ||
            !std::getline(campos, u.sal, '\t') || !std::getline(campos, u.hash, '\t') ||
            !std::getline(campos, debeCambiar, '\t')) {
            throw std::runtime_error(ruta + ": línea inválida.");
        }
        int r = std::atoi(rolTexto.c_str());
        if (r < 0 || r > static_cast<int>(Rol::Facturacion)) {
            throw std::runtime_error(ruta + ": rol inválido.");
        }
        u.rol = static_cast<Rol>(r);
        u.debeCambiar = debeCambiar == "1";
        usuarios.push_back(u);
    }
}

void RegistroUsuarios::guardar() const {
    std::filesystem::path destino = archivos::ruta(ruta);
    std::filesystem::path temporal = destino;
    temporal += ".tmp";
    {
        std::ofstream archivo(temporal, std::ios::trunc | std::ios::binary);
        if (!archivo.is_open()) {
            throw std::runtime_error("No se pudo escribir " + ruta + ".tmp");
        }
        archivo << CABECERA << '\n';
        for (const Usuario& u: usuarios) {
            archivo << u.nombre << '\t' << static_cast<int>(u.rol) << '\t' << u.sal << '\t'
                    << u.hash << '\t' << (u.debeCambiar ? '1' : '0') << '\n';
        }
        archivo.flush();
        if (!archivo.good()) {
            throw std::runtime_error("Error al escribir " + ruta + ".tmp");
        }
    }
    std::error_code error = archivos::reemplazar(temporal, destino);
    if (error) {
        throw std::runtime_error("No se pudo reemplazar " + ruta + ": " + error.message());
    }
}

RegistroUsuarios::Usuario* RegistroUsuarios::buscar(const std::string& nombre) {
    for (Usuario& u: usuarios) {
        if (minusculas(u.nombre) == minusculas(nombre)) {
            return &u;
        }
    }
    return nullptr;
}

void RegistroUsuarios::ponerContrasenia(Usuario& usuario, const std::string& contrasenia) {
    usuario.sal = salNueva();
    usuario.hash = hashDe(usuario.sal, contrasenia);
}

bool RegistroUsuarios::contraseniaCorrecta(const Usuario& usuario,
                                           const std::string& contrasenia) {
    return hashDe(usuario.sal, contrasenia) == usuario.hash;
}

ResultadoSesion RegistroUsuarios::iniciar(const std::string& nombre,
                                          const std::string& contrasenia) {
    std::lock_guard<std::mutex> lock(mutex);
    ResultadoSesion resultado;
    if (usuarios.empty()) {
        resultado.mensaje = "El sistema todavía no está configurado: cerrá y volvé a abrir el "
                            "programa para hacer la configuración inicial.";
        return resultado;
    }
    Usuario* u = buscar(nombre);
    if (u == nullptr || !contraseniaCorrecta(*u, contrasenia)) {
        resultado.mensaje = "Usuario o contraseña incorrectos.";
        return resultado;
    }
    resultado.exito = true;
    resultado.usuario = u->nombre;
    resultado.rol = u->rol;
    resultado.debeCambiar = u->debeCambiar;
    resultado.mensaje = u->debeCambiar ? "Tenés que elegir una contraseña nueva." : "Bienvenido/a.";
    return resultado;
}

ResultadoSesion RegistroUsuarios::cambiar(const std::string& nombre, const std::string& actual,
                                          const std::string& nueva) {
    std::lock_guard<std::mutex> lock(mutex);
    Usuario* u = buscar(nombre);
    if (u == nullptr || !contraseniaCorrecta(*u, actual)) {
        throw std::invalid_argument("La contraseña actual no es correcta.");
    }
    validarContrasenia(nueva);
    if (nueva == actual) {
        throw std::invalid_argument("La contraseña nueva tiene que ser distinta de la actual.");
    }
    Usuario anterior = *u;
    ponerContrasenia(*u, nueva);
    u->debeCambiar = false;
    try {
        guardar();
    } catch (...) {
        *u = anterior;
        throw;
    }
    ResultadoSesion resultado;
    resultado.exito = true;
    resultado.usuario = u->nombre;
    resultado.rol = u->rol;
    resultado.mensaje = "Contraseña cambiada.";
    return resultado;
}

size_t RegistroUsuarios::administradores() const {
    return static_cast<size_t>(std::count_if(usuarios.begin(), usuarios.end(), [](const Usuario& u) {
        return u.rol == Rol::Administrador;
    }));
}

void RegistroUsuarios::guardarO(std::vector<Usuario> anterior) {
    try {
        guardar();
    } catch (...) {
        usuarios = std::move(anterior);
        throw;
    }
}

bool RegistroUsuarios::vacio() const {
    std::lock_guard<std::mutex> lock(mutex);
    return usuarios.empty();
}

void RegistroUsuarios::crearAdministradorInicial(const std::string& nombre,
                                                 const std::string& contrasenia) {
    std::lock_guard<std::mutex> lock(mutex);
    if (!usuarios.empty()) {
        throw std::invalid_argument("El sistema ya está configurado: entrá con tu usuario.");
    }
    validarNombre(nombre);
    validarContrasenia(contrasenia);
    Usuario nuevo;
    nuevo.nombre = nombre;
    nuevo.rol = Rol::Administrador;
    ponerContrasenia(nuevo, contrasenia);
    nuevo.debeCambiar = false;
    std::vector<Usuario> anterior = usuarios;
    usuarios.push_back(nuevo);
    guardarO(std::move(anterior));
}

void RegistroUsuarios::crear(const std::string& nombre, Rol rol, const std::string& temporal) {
    std::lock_guard<std::mutex> lock(mutex);
    validarNombre(nombre);
    validarContrasenia(temporal);
    if (buscar(nombre) != nullptr) {
        throw std::invalid_argument("Ya existe el usuario " + nombre + ".");
    }
    Usuario nuevo;
    nuevo.nombre = nombre;
    nuevo.rol = rol;
    ponerContrasenia(nuevo, temporal);
    nuevo.debeCambiar = true;
    std::vector<Usuario> anterior = usuarios;
    usuarios.push_back(nuevo);
    guardarO(std::move(anterior));
}

void RegistroUsuarios::eliminar(const std::string& nombre, const std::string& quien) {
    std::lock_guard<std::mutex> lock(mutex);
    Usuario* u = buscar(nombre);
    if (u == nullptr) {
        throw std::invalid_argument("No existe el usuario " + nombre + ".");
    }
    if (minusculas(u->nombre) == minusculas(quien)) {
        throw std::invalid_argument("No podés quitar tu propio usuario.");
    }
    if (u->rol == Rol::Administrador && administradores() <= 1) {
        throw std::invalid_argument("Tiene que quedar al menos un administrador.");
    }
    std::vector<Usuario> anterior = usuarios;
    std::string clave = minusculas(u->nombre);
    usuarios.erase(std::remove_if(usuarios.begin(), usuarios.end(),
                                  [&](const Usuario& x) { return minusculas(x.nombre) == clave; }),
                   usuarios.end());
    guardarO(std::move(anterior));
}

void RegistroUsuarios::cambiarRol(const std::string& nombre, Rol rol, const std::string& quien) {
    std::lock_guard<std::mutex> lock(mutex);
    Usuario* u = buscar(nombre);
    if (u == nullptr) {
        throw std::invalid_argument("No existe el usuario " + nombre + ".");
    }
    if (u->rol == rol) {
        return;
    }
    if (minusculas(u->nombre) == minusculas(quien)) {
        throw std::invalid_argument("No podés cambiar tu propio rol.");
    }
    if (u->rol == Rol::Administrador && administradores() <= 1) {
        throw std::invalid_argument("Tiene que quedar al menos un administrador.");
    }
    std::vector<Usuario> anterior = usuarios;
    u->rol = rol;
    guardarO(std::move(anterior));
}

void RegistroUsuarios::resetear(const std::string& nombre, const std::string& temporal) {
    std::lock_guard<std::mutex> lock(mutex);
    Usuario* u = buscar(nombre);
    if (u == nullptr) {
        throw std::invalid_argument("No existe el usuario " + nombre + ".");
    }
    validarContrasenia(temporal);
    std::vector<Usuario> anterior = usuarios;
    ponerContrasenia(*u, temporal);
    u->debeCambiar = true;
    guardarO(std::move(anterior));
}

std::vector<InfoUsuario> RegistroUsuarios::listar() const {
    std::lock_guard<std::mutex> lock(mutex);
    std::vector<InfoUsuario> lista;
    for (const Usuario& u: usuarios) {
        lista.push_back({u.nombre, u.rol, u.debeCambiar});
    }
    return lista;
}
