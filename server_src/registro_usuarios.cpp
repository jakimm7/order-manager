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

namespace {

struct UsuarioInicial {
    const char* nombre;
    Rol rol;
    const char* contrasenia;
};

// Los usuarios del sistema y su contraseña inicial.
const UsuarioInicial USUARIOS_INICIALES[] = {
        {"Santi", Rol::Administrador, "2222"}, {"Debo", Rol::Facturacion, "1111"},
        {"Depo", Rol::Deposito, "0000"},       {"Nico", Rol::Carga, "3333"},
        {"Mica", Rol::Carga, "4444"},          {"Vanesa", Rol::Carga, "5555"},
        {"Lucas", Rol::Carga, "6666"},         {"Fran", Rol::Carga, "7777"},
};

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

const UsuarioInicial* inicial(const std::string& nombre) {
    for (const UsuarioInicial& u: USUARIOS_INICIALES) {
        if (minusculas(u.nombre) == minusculas(nombre)) {
            return &u;
        }
    }
    return nullptr;
}

}  // namespace

RegistroUsuarios::RegistroUsuarios(const std::string& carpeta):
        ruta((std::filesystem::u8path(carpeta) / NOMBRE_ARCHIVO).u8string()) {
    cargar();
    // Los que falten (primera vez, o agregados a la lista): con su contraseña inicial.
    bool agregados = false;
    for (const UsuarioInicial& u: USUARIOS_INICIALES) {
        if (buscar(u.nombre) == nullptr) {
            Usuario nuevo;
            nuevo.nombre = u.nombre;
            nuevo.rol = u.rol;
            ponerContrasenia(nuevo, u.contrasenia);
            nuevo.debeCambiar = true;
            usuarios.push_back(nuevo);
            agregados = true;
        }
    }
    if (agregados) {
        guardar();
    }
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
        // El rol manda el de la lista del programa (por si se cambió).
        if (const UsuarioInicial* i = inicial(u.nombre)) {
            u.rol = i->rol;
        }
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
    if (nueva.size() < LARGO_MINIMO) {
        throw std::invalid_argument("La contraseña nueva tiene que tener al menos " +
                                    std::to_string(LARGO_MINIMO) + " caracteres.");
    }
    if (nueva == actual) {
        throw std::invalid_argument("La contraseña nueva tiene que ser distinta de la actual.");
    }
    if (const UsuarioInicial* i = inicial(u->nombre); i != nullptr && nueva == i->contrasenia) {
        throw std::invalid_argument("La contraseña nueva no puede ser la inicial.");
    }
    if (nueva.find_first_of("\t\r\n") != std::string::npos) {
        throw std::invalid_argument("La contraseña no puede tener tabulaciones ni saltos de línea.");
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

void RegistroUsuarios::resetear(const std::string& nombre) {
    std::lock_guard<std::mutex> lock(mutex);
    Usuario* u = buscar(nombre);
    const UsuarioInicial* i = inicial(nombre);
    if (u == nullptr || i == nullptr) {
        throw std::invalid_argument("No existe el usuario " + nombre + ".");
    }
    Usuario anterior = *u;
    ponerContrasenia(*u, i->contrasenia);
    u->debeCambiar = true;
    try {
        guardar();
    } catch (...) {
        *u = anterior;
        throw;
    }
}

std::vector<InfoUsuario> RegistroUsuarios::listar() const {
    std::lock_guard<std::mutex> lock(mutex);
    std::vector<InfoUsuario> lista;
    for (const Usuario& u: usuarios) {
        lista.push_back({u.nombre, u.rol, u.debeCambiar});
    }
    return lista;
}
