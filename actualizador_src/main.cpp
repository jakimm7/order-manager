/*
 * actualizar <host> <puerto> [--esperar <pid>] [--abrir <programa> [argumentos...]]
 *
 * Lo corren los .bat de las PCs de carga, del depósito y de la pantalla antes de abrir el
 * programa. Le pide a la PC principal la lista de archivos del programa y baja los que
 * cambiaron, en la carpeta actual (el .bat hace cd a la suya).
 *
 * Nunca impide abrir el programa: si la PC principal no responde o algo falla, termina sin
 * cambiar nada (o dejando lo que ya se reemplazó entero) y el .bat abre la versión que haya.
 *
 * Reemplazo de archivos: se baja a "<archivo>.nuevo"; el actual se renombra a
 * "<archivo>.viejo" (Windows permite renombrar un .exe que está corriendo, pero no
 * sobrescribirlo) y el nuevo toma su lugar. Los .viejo se borran en la próxima actualización.
 * version.txt se escribe al final: si algo falló, la próxima vez se vuelve a intentar.
 *
 * Reinicio automático: cuando un programa abierto ve que la PC principal publicó una versión
 * nueva, corre "actualizar <host> <puerto> --esperar <su pid> --abrir <él mismo> <sus
 * argumentos>" y se cierra. Esto espera a que termine de cerrarse, actualiza y lo vuelve a
 * abrir (siempre, aunque la actualización falle).
 * */

#include <chrono>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <memory>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "../common_src/actualizacion.h"
#include "../common_src/plataforma.h"
#include "../common_src/socket.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace fs = std::filesystem;

namespace {

// Tiempo para conectarse a la PC principal. Si está apagada no se espera más que esto.
constexpr auto ESPERA_CONEXION = std::chrono::seconds(4);
// Tiempo máximo esperando cada respuesta una vez conectado.
constexpr int ESPERA_RESPUESTA_MS = 30000;

void borrarRestos(const fs::path& carpeta) {
    std::error_code error;
    for (auto it = fs::recursive_directory_iterator(carpeta, error);
         !error && it != fs::recursive_directory_iterator(); it.increment(error)) {
        std::string nombre = it->path().filename().u8string();
        if (nombre.find(".viejo") != std::string::npos || (nombre.size() > 6 &&
            nombre.compare(nombre.size() - 6, 6, ".nuevo") == 0)) {
            std::error_code ignorado;
            fs::remove(it->path(), ignorado);  // si sigue en uso, queda para la próxima
        }
    }
}

bool igualAlLocal(const fs::path& ruta, const actualizacion::ArchivoPrograma& remoto) {
    std::error_code error;
    if (!fs::is_regular_file(ruta, error) || fs::file_size(ruta, error) != remoto.tamanio) {
        return false;
    }
    try {
        return actualizacion::hashArchivo(ruta) == remoto.hash;
    } catch (const std::exception&) {
        return false;
    }
}

// Reemplaza `destino` por los `datos`. Devuelve false si no pudo.
bool reemplazar(const fs::path& destino, const std::vector<uint8_t>& datos) {
    std::error_code error;
    fs::create_directories(destino.parent_path(), error);
    fs::path nuevo = destino;
    nuevo += ".nuevo";
    {
        std::ofstream archivo(nuevo, std::ios::binary | std::ios::trunc);
        if (!archivo.is_open()) {
            return false;
        }
        archivo.write(reinterpret_cast<const char*>(datos.data()),
                      static_cast<std::streamsize>(datos.size()));
        if (!archivo.good()) {
            return false;
        }
    }
    if (fs::exists(destino, error)) {
        // En Linux, que el programa nuevo siga siendo ejecutable (en Windows no hace nada).
        fs::permissions(nuevo, fs::status(destino, error).permissions(), error);
        error.clear();
        // Si ya hay un .viejo en uso, se busca otro nombre libre.
        fs::path viejo;
        for (int i = 0; i < 100; ++i) {
            viejo = destino;
            viejo += ".viejo" + (i == 0 ? std::string() : std::to_string(i));
            fs::remove(viejo, error);
            if (!fs::exists(viejo, error)) {
                break;
            }
        }
        fs::rename(destino, viejo, error);
        if (error) {
            fs::remove(nuevo, error);
            return false;
        }
    }
    fs::rename(nuevo, destino, error);
    return !error;
}

// Programa a abrir al terminar (--abrir), vacío si no hay que abrir nada.
std::vector<std::string> programaAAbrir;

// Espera (hasta 15 s) a que termine el proceso `pid`.
void esperarCierre(long pid) {
#ifdef _WIN32
    HANDLE proceso = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid));
    if (proceso) {
        WaitForSingleObject(proceso, 15000);
        CloseHandle(proceso);
    }
#else
    for (int i = 0; i < 150 && kill(static_cast<pid_t>(pid), 0) == 0; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
#endif
    // Que Windows termine de soltar los archivos del programa.
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
}

#ifdef _WIN32
std::wstring aUtf16(const std::string& texto) {
    if (texto.empty()) {
        return {};
    }
    int largo = MultiByteToWideChar(CP_UTF8, 0, texto.data(), static_cast<int>(texto.size()),
                                    nullptr, 0);
    std::wstring resultado(static_cast<size_t>(largo), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, texto.data(), static_cast<int>(texto.size()),
                        resultado.data(), largo);
    return resultado;
}

// Un argumento entre comillas, como lo espera Windows al separar la línea de comandos.
std::wstring entreComillas(const std::wstring& argumento) {
    std::wstring resultado = L"\"";
    size_t barras = 0;
    for (wchar_t c: argumento) {
        if (c == L'\\') {
            ++barras;
        } else {
            if (c == L'"') {
                resultado.append(barras * 2 + 1, L'\\');
            } else {
                resultado.append(barras, L'\\');
            }
            barras = 0;
            resultado += c;
        }
    }
    resultado.append(barras * 2, L'\\');
    resultado += L'"';
    return resultado;
}
#endif

// Abre el programa (sin esperarlo).
void abrir(const std::vector<std::string>& comando) {
    std::cout << "Abriendo " << comando[0] << "..." << std::endl;
#ifdef _WIN32
    std::wstring linea;
    for (const std::string& parte: comando) {
        if (!linea.empty()) {
            linea += L' ';
        }
        linea += entreComillas(aUtf16(parte));
    }
    STARTUPINFOW inicio{};
    inicio.cb = sizeof(inicio);
    PROCESS_INFORMATION proceso{};
    if (CreateProcessW(nullptr, linea.data(), nullptr, nullptr, FALSE, DETACHED_PROCESS,
                       nullptr, nullptr, &inicio, &proceso)) {
        CloseHandle(proceso.hThread);
        CloseHandle(proceso.hProcess);
    } else {
        std::cout << "No se pudo abrir " << comando[0] << ". Abrilo desde su .bat." << std::endl;
    }
#else
    std::vector<char*> argv;
    for (const std::string& parte: comando) {
        argv.push_back(const_cast<char*>(parte.c_str()));
    }
    argv.push_back(nullptr);
    pid_t pid;
    if (posix_spawn(&pid, argv[0], nullptr, nullptr, argv.data(), environ) != 0) {
        std::cout << "No se pudo abrir " << comando[0] << "." << std::endl;
    }
#endif
}

int actualizar(const std::string& host, const std::string& puerto) {
    const fs::path carpeta = fs::current_path();
    borrarRestos(carpeta);

    std::cout << "Buscando actualizaciones en " << host << "..." << std::endl;

    // Conectar en otro hilo para poder dejar de esperar si la PC principal no responde.
    auto conectando = std::async(std::launch::async, [host, puerto] {
        auto protocolo = std::make_unique<ProtocoloActualizacion>(
                Socket(host.c_str(), puerto.c_str()));
        protocolo->establecerTiempoDeEspera(ESPERA_RESPUESTA_MS);
        protocolo->saludar();
        return protocolo;
    });
    if (conectando.wait_for(ESPERA_CONEXION) != std::future_status::ready) {
        std::cout << "La PC principal no responde: se abre la versión instalada." << std::endl;
        if (!programaAAbrir.empty()) {
            abrir(programaAAbrir);
        }
        std::cout.flush();
        std::_Exit(0);  // el hilo sigue bloqueado en connect; se termina sin esperarlo
    }
    std::unique_ptr<ProtocoloActualizacion> protocolo;
    try {
        protocolo = conectando.get();
    } catch (const ProtocoloIncompatibleError& e) {
        std::cout << "La PC principal todavía no reparte actualizaciones (" << e.what()
                  << ")." << std::endl;
        return 0;
    } catch (const std::exception& e) {
        std::cout << "No se pudo conectar con la PC principal: se abre la versión instalada."
                  << std::endl;
        return 0;
    }

    actualizacion::Manifiesto manifiesto = protocolo->pedirManifiesto();
    std::string versionLocal = actualizacion::leerVersion(carpeta);
    if (manifiesto.version.empty()) {
        std::cout << "La PC principal no publicó ninguna versión." << std::endl;
        return 0;
    }
    if (manifiesto.version == versionLocal) {
        std::cout << "El programa está actualizado (" << versionLocal << ")." << std::endl;
        return 0;
    }

    std::vector<const actualizacion::ArchivoPrograma*> cambiados;
    for (const actualizacion::ArchivoPrograma& archivo: manifiesto.archivos) {
        if (!igualAlLocal(carpeta / fs::u8path(archivo.nombre), archivo)) {
            cambiados.push_back(&archivo);
        }
    }
    std::cout << "Actualizando a la versión " << manifiesto.version << " (" << cambiados.size()
              << " archivos)..." << std::endl;

    bool todoBien = true;
    size_t numero = 0;
    for (const actualizacion::ArchivoPrograma* archivo: cambiados) {
        ++numero;
        std::cout << "  [" << numero << "/" << cambiados.size() << "] " << archivo->nombre
                  << std::endl;
        std::vector<uint8_t> datos;
        try {
            datos = protocolo->pedirArchivo(archivo->nombre);
        } catch (const ConexionCerradaError&) {
            throw;
        } catch (const std::exception& e) {
            std::cout << "      no se pudo bajar: " << e.what() << std::endl;
            todoBien = false;
            continue;
        }
        if (datos.size() != archivo->tamanio) {
            std::cout << "      llegó incompleto" << std::endl;
            todoBien = false;
            continue;
        }
        if (!reemplazar(carpeta / fs::u8path(archivo->nombre), datos)) {
            std::cout << "      no se pudo reemplazar (¿está abierto?)" << std::endl;
            todoBien = false;
        }
    }

    if (!todoBien) {
        std::cout << "La actualización quedó a medias: se va a reintentar la próxima vez."
                  << std::endl;
        return 0;
    }
    std::ofstream version(carpeta / "version.txt", std::ios::binary | std::ios::trunc);
    version << manifiesto.version << "\r\n";
    std::cout << "Listo: versión " << manifiesto.version << "." << std::endl;
    return 0;
}

}  // namespace

int main(int argc, char* argv[]) {
    plataforma::configurarConsola();
    std::vector<std::string> argumentos = plataforma::argumentos(argc, argv);
    if (argumentos.size() < 3) {
        std::cerr << "Uso: actualizar <host> <puerto> [--esperar <pid>] "
                     "[--abrir <programa> [argumentos...]]\n";
        return 1;
    }
    long pidAnterior = 0;
    std::vector<std::string> programa;
    for (size_t i = 3; i < argumentos.size(); ++i) {
        if (argumentos[i] == "--esperar" && i + 1 < argumentos.size()) {
            pidAnterior = std::atol(argumentos[++i].c_str());
        } else if (argumentos[i] == "--abrir" && i + 1 < argumentos.size()) {
            programa.assign(argumentos.begin() + static_cast<long>(i) + 1, argumentos.end());
            programaAAbrir = programa;
            break;
        }
    }
    if (pidAnterior > 0) {
        std::cout << "Hay una versión nueva del programa: se reinicia solo." << std::endl;
        esperarCierre(pidAnterior);
    }

    // Con --abrir no se puede usar el corte rápido de actualizar() si la PC principal no
    // responde (terminaría sin abrir el programa): se corre en otro hilo y se espera ahí.
    int resultado = 0;
    try {
        if (programa.empty()) {
            resultado = actualizar(argumentos[1], argumentos[2]);
        } else {
            auto tarea = std::async(std::launch::async, [&argumentos] {
                return actualizar(argumentos[1], argumentos[2]);
            });
            if (tarea.wait_for(std::chrono::seconds(120)) == std::future_status::ready) {
                resultado = tarea.get();
            }
            abrir(programa);
            std::cout.flush();
            std::_Exit(resultado);  // sin esperar un hilo que haya quedado trabado
        }
    } catch (const std::exception& e) {
        // Nunca impedir que se abra el programa.
        std::cout << "No se pudo actualizar: " << e.what() << std::endl;
        if (!programa.empty()) {
            abrir(programa);
        }
    }
    return resultado;
}
