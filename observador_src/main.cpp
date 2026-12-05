/*
 * observador [carpeta de configuración]
 *
 * Observador de facturas: corre oculto en la PC donde el sistema de facturación guarda los PDF
 * (arranca solo con Windows) y le manda al servidor cada archivo nuevo de las carpetas de
 * facturas. Todo lo demás lo decide el servidor: si es una factura para cargar, si ya estaba,
 * a qué vendedor va... (ver server_src/manejador_observador.cpp).
 *
 * Lo configura la pestaña de facturas del programa de facturación al elegir la carpeta: escribe
 * "observador.txt" junto al programa:
 *
 *     servidor=192.168.0.15
 *     puerto=47100
 *     clave=<la que dio el servidor>
 *     carpeta=EMPRESA EJEMPLO S.R.L.|C:\Facturas\Ejemplo
 *     carpeta=OTRA EMPRESA S.A.|C:\Facturas\Otra
 *
 * Cada pocos segundos recorre las carpetas (con subcarpetas). Un PDF que no conoce, y que no
 * cambió desde la vuelta anterior (o sea, que ya se terminó de escribir), se lo consulta al
 * servidor, que dice si lo quiere; si lo quiere, se lo manda. Lo ya consultado se anota en
 * "observador_estado.txt" para no volver a preguntar (salvo que el servidor avise que cambió
 * algo, por ejemplo la lista de impagas anteriores). Lo que pasa queda en "observador_log.txt".
 *
 * Si la PC principal publica una versión nueva del programa, se actualiza y se vuelve a abrir
 * solo (como los demás programas).
 * */

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <cstdint>
#include <ctime>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <sys/stat.h>

#include "../common_src/actualizacion.h"
#include "../common_src/plataforma.h"
#include "../common_src/protocolo.h"
#include "../common_src/socket.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <spawn.h>
#include <sys/file.h>
#include <unistd.h>
extern char** environ;
#endif

namespace fs = std::filesystem;

namespace {

constexpr auto VUELTA = std::chrono::seconds(5);           // cada cuánto se despierta
constexpr auto VUELTA_CON_PENDIENTES = std::chrono::seconds(2);
#ifdef _WIN32
// Windows avisa cuando algo cambia en las carpetas: recorrerlas enteras hace falta sólo de
// vez en cuando (por si algún aviso se perdió, por ejemplo en una carpeta de red).
constexpr auto RECORRIDO_COMPLETO = std::chrono::seconds(60);
#else
constexpr auto RECORRIDO_COMPLETO = std::chrono::seconds(5);
#endif
constexpr auto SENAL = std::chrono::seconds(30);           // aviso al servidor de que anda
constexpr auto REVISION_VERSION = std::chrono::seconds(60);
constexpr int ESPERA_RESPUESTA_MS = 60000;
constexpr size_t POR_CONSULTA = 500;
constexpr int INTENTOS_MAXIMOS = 5;  // por archivo, si el servidor da error
constexpr uintmax_t TAMANIO_MAXIMO_LOG = 1024 * 1024;

fs::path carpetaPrograma;
fs::path carpetaDatos;

// ---------------------------------------------------------------- utilidades

std::string ahoraTexto() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char texto[64];
    std::strftime(texto, sizeof(texto), "%d/%m/%Y %H:%M:%S", &tm);
    return texto;
}

void anotar(const std::string& mensaje) {
    fs::path log = carpetaDatos / "observador_log.txt";
    std::error_code error;
    if (fs::exists(log, error) && fs::file_size(log, error) > TAMANIO_MAXIMO_LOG) {
        fs::rename(log, carpetaDatos / "observador_log_anterior.txt", error);
    }
    std::ofstream salida(log, std::ios::app | std::ios::binary);
    salida << ahoraTexto() << "  " << mensaje << "\r\n";
#ifndef _WIN32
    std::cerr << ahoraTexto() << "  " << mensaje << std::endl;
#endif
}

std::string minusculas(std::string s) {
    for (char& c: s) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return s;
}

std::string recortar(const std::string& s) {
    size_t inicio = s.find_first_not_of(" \t\r\n");
    size_t fin = s.find_last_not_of(" \t\r\n");
    return inicio == std::string::npos ? "" : s.substr(inicio, fin - inicio + 1);
}

// Fecha de modificación (segundos desde 1970) y tamaño, sin depender del reloj de
// std::filesystem (que en C++17 no se puede convertir de forma portable).
bool datosDe(const fs::path& ruta, int64_t& modificado, uint64_t& tamanio) {
#ifdef _WIN32
    struct _stat64 info;
    if (_wstat64(ruta.c_str(), &info) != 0) {
        return false;
    }
#else
    struct stat info;
    if (stat(ruta.c_str(), &info) != 0) {
        return false;
    }
#endif
    modificado = static_cast<int64_t>(info.st_mtime);
    tamanio = static_cast<uint64_t>(info.st_size);
    return true;
}

bool leerArchivo(const fs::path& ruta, std::vector<uint8_t>& datos) {
    std::ifstream entrada(ruta, std::ios::binary);
    if (!entrada.is_open()) {
        return false;
    }
    datos.assign(std::istreambuf_iterator<char>(entrada), std::istreambuf_iterator<char>());
    return !entrada.bad();
}

fs::path programaActual() {
#ifdef _WIN32
    std::wstring ruta(32768, L'\0');
    DWORD largo = GetModuleFileNameW(nullptr, ruta.data(), static_cast<DWORD>(ruta.size()));
    ruta.resize(largo);
    return fs::path(ruta);
#else
    std::error_code error;
    return fs::read_symlink("/proc/self/exe", error);
#endif
}

// ---------------------------------------------------------------- una sola copia

#ifdef _WIN32
HANDLE marcaUnica = nullptr;
#else
int marcaUnica = -1;
#endif

// false si ya hay otro observador corriendo en esta PC.
bool soyElUnico() {
#ifdef _WIN32
    marcaUnica = CreateMutexW(nullptr, TRUE, L"Local\\TableroPedidos-ObservadorFacturas");
    return marcaUnica != nullptr && GetLastError() != ERROR_ALREADY_EXISTS;
#else
    marcaUnica = open((carpetaDatos / "observador_bloqueo").c_str(), O_CREAT | O_RDWR, 0644);
    return marcaUnica >= 0 && flock(marcaUnica, LOCK_EX | LOCK_NB) == 0;
#endif
}

void soltarMarca() {
#ifdef _WIN32
    if (marcaUnica != nullptr) {
        ReleaseMutex(marcaUnica);
        CloseHandle(marcaUnica);
        marcaUnica = nullptr;
    }
#else
    if (marcaUnica >= 0) {
        close(marcaUnica);
        marcaUnica = -1;
    }
#endif
}

// ---------------------------------------------------------------- configuración

struct Carpeta {
    std::string empresa;
    std::string ruta;  // UTF-8
};

struct Configuracion {
    std::string servidor;
    std::string puerto = "47100";
    std::string clave;
    std::vector<Carpeta> carpetas;

    bool completa() const { return !servidor.empty() && !clave.empty() && !carpetas.empty(); }
};

Configuracion leerConfiguracion() {
    Configuracion config;
    std::ifstream entrada(carpetaDatos / "observador.txt", std::ios::binary);
    std::string linea;
    while (std::getline(entrada, linea)) {
        linea = recortar(linea);
        if (linea.size() >= 3 && static_cast<unsigned char>(linea[0]) == 0xEF) {
            linea = linea.substr(3);  // BOM
        }
        size_t igual = linea.find('=');
        if (linea.empty() || linea[0] == '#' || igual == std::string::npos) {
            continue;
        }
        std::string nombre = minusculas(recortar(linea.substr(0, igual)));
        std::string valor = recortar(linea.substr(igual + 1));
        if (nombre == "servidor") {
            config.servidor = valor;
        } else if (nombre == "puerto") {
            config.puerto = valor;
        } else if (nombre == "clave") {
            config.clave = valor;
        } else if (nombre == "carpeta") {
            size_t barra = valor.find('|');
            if (barra != std::string::npos) {
                config.carpetas.push_back(
                        {recortar(valor.substr(0, barra)), recortar(valor.substr(barra + 1))});
            }
        }
    }
    return config;
}

int64_t modificacionDeConfiguracion() {
    int64_t modificado = 0;
    uint64_t tamanio = 0;
    datosDe(carpetaDatos / "observador.txt", modificado, tamanio);
    return modificado * 1000003 + static_cast<int64_t>(tamanio);
}

// ---------------------------------------------------------------- estado

// Lo ya consultado: "empresa|archivo en minúsculas" -> tamaño y fecha con que se consultó.
struct Estado {
    uint32_t generacion = 0;
    std::string reiniciadoPor;  // versión por la que ya se reinició (para no insistir)
    std::map<std::string, std::pair<uint64_t, int64_t>> respondidos;
    bool cambiado = false;

    void cargar() {
        std::ifstream entrada(carpetaDatos / "observador_estado.txt", std::ios::binary);
        std::string linea;
        while (std::getline(entrada, linea)) {
            if (!linea.empty() && linea.back() == '\r') {
                linea.pop_back();
            }
            if (linea.rfind("generacion=", 0) == 0) {
                generacion = static_cast<uint32_t>(std::stoul(linea.substr(11)));
                continue;
            }
            if (linea.rfind("reiniciado=", 0) == 0) {
                reiniciadoPor = linea.substr(11);
                continue;
            }
            std::istringstream campos(linea);
            std::string tamanio, modificado, clave;
            if (std::getline(campos, tamanio, '\t') && std::getline(campos, modificado, '\t') &&
                std::getline(campos, clave)) {
                try {
                    respondidos[clave] = {std::stoull(tamanio), std::stoll(modificado)};
                } catch (const std::exception&) {
                }
            }
        }
    }

    void guardar() {
        if (!cambiado) {
            return;
        }
        fs::path destino = carpetaDatos / "observador_estado.txt";
        fs::path temporal = carpetaDatos / "observador_estado.txt.tmp";
        {
            std::ofstream salida(temporal, std::ios::binary | std::ios::trunc);
            salida << "generacion=" << generacion << "\n";
            salida << "reiniciado=" << reiniciadoPor << "\n";
            for (const auto& [clave, datos]: respondidos) {
                salida << datos.first << '\t' << datos.second << '\t' << clave << "\n";
            }
            if (!salida.good()) {
                return;
            }
        }
        std::error_code error;
        fs::rename(temporal, destino, error);
        if (!error) {
            cambiado = false;
        }
    }
};

// ---------------------------------------------------------------- recorrer las carpetas

struct Visto {
    fs::path ruta;
    ArchivoObservado archivo;
};

std::vector<Visto> recorrer(const Carpeta& carpeta) {
    std::vector<Visto> vistos;
    fs::path raiz = fs::u8path(carpeta.ruta);
    std::error_code error;
    fs::recursive_directory_iterator it(raiz, fs::directory_options::skip_permission_denied,
                                        error);
    for (; !error && it != fs::recursive_directory_iterator(); it.increment(error)) {
        const fs::path& ruta = it->path();
        if (minusculas(ruta.extension().u8string()) != ".pdf") {
            continue;
        }
        std::error_code errorTipo;
        if (!it->is_regular_file(errorTipo)) {
            continue;
        }
        Visto v;
        v.ruta = ruta;
        v.archivo.archivo = ruta.lexically_relative(raiz).generic_u8string();
        if (!datosDe(ruta, v.archivo.modificado, v.archivo.tamanio)) {
            continue;
        }
        vistos.push_back(std::move(v));
    }
    return vistos;
}

// ---------------------------------------------------------------- reinicio por versión nueva

void abrirActualizador(const Configuracion& config) {
    fs::path actualizador = carpetaPrograma /
#ifdef _WIN32
                            "actualizar.exe";
#else
                            "actualizar";
#endif
#ifdef _WIN32
    std::wstring linea = L"\"" + actualizador.wstring() + L"\" \"" +
                         fs::u8path(config.servidor).wstring() + L"\" \"" +
                         fs::u8path(config.puerto).wstring() + L"\" --esperar " +
                         std::to_wstring(GetCurrentProcessId()) + L" --abrir \"" +
                         programaActual().wstring() + L"\"";
    STARTUPINFOW inicio{};
    inicio.cb = sizeof(inicio);
    PROCESS_INFORMATION proceso{};
    if (CreateProcessW(nullptr, linea.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                       nullptr, carpetaPrograma.wstring().c_str(), &inicio, &proceso)) {
        CloseHandle(proceso.hThread);
        CloseHandle(proceso.hProcess);
        return;
    }
    throw std::runtime_error("no se pudo abrir actualizar.exe");
#else
    std::string pid = std::to_string(getpid());
    std::string yo = programaActual().string();
    std::string ruta = actualizador.string();
    std::vector<char*> argv{ruta.data(), const_cast<char*>(config.servidor.c_str()),
                            const_cast<char*>(config.puerto.c_str()), const_cast<char*>("--esperar"),
                            pid.data(), const_cast<char*>("--abrir"), yo.data(), nullptr};
    pid_t hijo;
    if (posix_spawn(&hijo, argv[0], nullptr, nullptr, argv.data(), environ) != 0) {
        throw std::runtime_error("no se pudo abrir actualizar");
    }
#endif
}

// true si hay que cerrarse para actualizar.
bool hayVersionNueva(const Configuracion& config, Estado& estado) {
    std::string local = actualizacion::leerVersion(carpetaPrograma);
    if (local.empty()) {
        return false;  // recién compilado, sin version.txt
    }
    std::string publicada;
    try {
        ProtocoloActualizacion protocolo(Socket(config.servidor.c_str(), config.puerto.c_str()));
        protocolo.establecerTiempoDeEspera(ESPERA_RESPUESTA_MS);
        protocolo.saludar();
        publicada = protocolo.pedirManifiesto().version;
    } catch (const std::exception&) {
        return false;
    }
    if (publicada.empty() || publicada == local || publicada == estado.reiniciadoPor) {
        return false;
    }
    fs::path actualizador = carpetaPrograma /
#ifdef _WIN32
                            "actualizar.exe";
#else
                            "actualizar";
#endif
    if (!fs::exists(actualizador)) {
        return false;
    }
    try {
        abrirActualizador(config);
    } catch (const std::exception& e) {
        anotar(std::string("Hay una versión nueva pero ") + e.what() + ".");
        estado.reiniciadoPor = publicada;
        estado.cambiado = true;
        return false;
    }
    anotar("La PC principal publicó la versión " + publicada + ": se actualiza y se vuelve a abrir.");
    estado.reiniciadoPor = publicada;
    estado.cambiado = true;
    return true;
}

// ---------------------------------------------------------------- avisos de cambios

// Despierta al observador cuando cambia algo en las carpetas (en Windows, con los avisos del
// sistema; en otros sistemas no hace nada y se recorren las carpetas seguido).
class Avisos {
private:
    std::mutex mutex;
    std::condition_variable despertar;
    bool huboCambio = false;
    std::atomic<bool> parar{false};
    std::vector<std::thread> hilos;

    void avisar() {
        {
            std::lock_guard<std::mutex> lock(mutex);
            huboCambio = true;
        }
        despertar.notify_all();
    }

#ifdef _WIN32
    void mirar(fs::path carpeta) {
        HANDLE aviso = INVALID_HANDLE_VALUE;
        while (!parar) {
            if (aviso == INVALID_HANDLE_VALUE) {
                aviso = FindFirstChangeNotificationW(
                        carpeta.c_str(), TRUE,
                        FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                                FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE);
                if (aviso == INVALID_HANDLE_VALUE) {
                    // La carpeta no está (todavía): se reintenta en un rato.
                    for (int i = 0; i < 10 && !parar; ++i) {
                        Sleep(1000);
                    }
                    continue;
                }
            }
            DWORD r = WaitForSingleObject(aviso, 1000);
            if (r == WAIT_OBJECT_0) {
                avisar();
                if (!FindNextChangeNotification(aviso)) {
                    FindCloseChangeNotification(aviso);
                    aviso = INVALID_HANDLE_VALUE;
                }
            } else if (r != WAIT_TIMEOUT) {
                FindCloseChangeNotification(aviso);
                aviso = INVALID_HANDLE_VALUE;
            }
        }
        if (aviso != INVALID_HANDLE_VALUE) {
            FindCloseChangeNotification(aviso);
        }
    }
#endif

public:
    ~Avisos() { detener(); }

    void mirar(const std::vector<Carpeta>& carpetas) {
        detener();
        parar = false;
#ifdef _WIN32
        for (const Carpeta& c: carpetas) {
            hilos.emplace_back([this, ruta = fs::u8path(c.ruta)] { mirar(ruta); });
        }
#else
        (void) carpetas;
#endif
    }

    void detener() {
        parar = true;
        for (std::thread& h: hilos) {
            h.join();
        }
        hilos.clear();
    }

    // Espera hasta `maximo` o hasta un aviso. Devuelve si hubo algún aviso (y lo borra).
    bool esperar(std::chrono::milliseconds maximo) {
        std::unique_lock<std::mutex> lock(mutex);
        despertar.wait_for(lock, maximo, [this] { return huboCambio; });
        bool hubo = huboCambio;
        huboCambio = false;
        return hubo;
    }
};

// ---------------------------------------------------------------- el observador

class Observador {
private:
    Configuracion config;
    int64_t marcaConfig = -1;
    Estado estado;
    std::unique_ptr<ProtocoloClient> protocolo;
    // Lo visto en la vuelta anterior (para saber si un archivo ya se terminó de escribir).
    std::map<std::string, std::pair<uint64_t, int64_t>> anterior;
    std::map<std::string, int> fallas;
    std::chrono::steady_clock::time_point ultimaSenal{};
    std::chrono::steady_clock::time_point ultimaRevisionVersion{};
    std::string ultimoProblema;
    Avisos avisos;
    bool hayAviso = true;         // cambió algo en las carpetas: hay que recorrerlas
    bool quedanPendientes = true; // archivos nuevos todavía sin consultar
    std::chrono::steady_clock::time_point ultimoRecorrido{};

    static std::string claveDe(const Carpeta& carpeta, const std::string& archivo) {
        return carpeta.empresa + "|" + minusculas(archivo);
    }

    // Anota un problema sólo si es distinto del último (para no llenar el log).
    void problema(const std::string& texto) {
        if (texto != ultimoProblema) {
            anotar(texto);
            ultimoProblema = texto;
        }
    }

    void conectar() {
        if (protocolo) {
            return;
        }
        auto nuevo = std::make_unique<ProtocoloClient>(
                Socket(config.servidor.c_str(), config.puerto.c_str()));
        nuevo->establecerTiempoDeEspera(ESPERA_RESPUESTA_MS);
        nuevo->saludar();
        protocolo = std::move(nuevo);
        if (!ultimoProblema.empty()) {
            anotar("Conectado de nuevo con la PC principal (" + config.servidor + ").");
            ultimoProblema.clear();
        }
    }

    // Consulta (y manda lo que el servidor quiera) los archivos `lista` de `carpeta`.
    void consultar(const Carpeta& carpeta, const std::vector<const Visto*>& lista) {
        std::vector<ArchivoObservado> archivos;
        for (const Visto* v: lista) {
            archivos.push_back(v->archivo);
        }
        ConsultaArchivos consulta =
                protocolo->consultarArchivos(config.clave, carpeta.empresa, carpeta.ruta, archivos);
        if (!consulta.exito) {
            throw std::runtime_error(consulta.mensaje);
        }
        if (consulta.generacion != estado.generacion) {
            // Cambió algo en el servidor (por ejemplo, la lista de impagas anteriores): se
            // vuelve a consultar todo.
            if (estado.generacion != 0) {
                anotar("La PC principal pidió revisar de nuevo todos los archivos.");
            }
            estado.respondidos.clear();
            estado.generacion = consulta.generacion;
            estado.cambiado = true;
        }
        std::set<uint32_t> pedidos(consulta.pedidos.begin(), consulta.pedidos.end());
        for (uint32_t i = 0; i < lista.size(); ++i) {
            const Visto& v = *lista[i];
            std::string clave = claveDe(carpeta, v.archivo.archivo);
            if (pedidos.count(i) == 0) {
                estado.respondidos[clave] = {v.archivo.tamanio, v.archivo.modificado};
                estado.cambiado = true;
                continue;
            }
            std::vector<uint8_t> datos;
            if (!leerArchivo(v.ruta, datos)) {
                continue;  // todavía abierto por otro programa: la próxima vuelta
            }
            Respuesta respuesta = protocolo->entregarArchivo(
                    config.clave, carpeta.empresa, v.archivo.archivo, v.archivo.modificado, datos);
            if (respuesta.exito || ++fallas[clave] >= INTENTOS_MAXIMOS) {
                anotar(carpeta.empresa + ": " + v.archivo.archivo + " -> " + respuesta.mensaje);
                estado.respondidos[clave] = {v.archivo.tamanio, v.archivo.modificado};
                estado.cambiado = true;
                fallas.erase(clave);
            } else {
                anotar(carpeta.empresa + ": " + v.archivo.archivo +
                       " -> error, se reintenta: " + respuesta.mensaje);
            }
        }
    }

    void vuelta() {
        int64_t marca = modificacionDeConfiguracion();
        if (marca != marcaConfig) {
            marcaConfig = marca;
            config = leerConfiguracion();
            protocolo.reset();
            avisos.mirar(config.carpetas);
            hayAviso = true;
            if (config.completa()) {
                std::string carpetas;
                for (const Carpeta& c: config.carpetas) {
                    carpetas += "\n    " + c.empresa + ": " + c.ruta;
                }
                anotar("Configuración: servidor " + config.servidor + ":" + config.puerto +
                       ", carpetas:" + carpetas);
            } else {
                anotar("Sin configurar: se configura eligiendo la carpeta en la pestaña de "
                       "facturas del programa de facturación.");
            }
        }
        if (!config.completa()) {
            return;
        }

        auto ahora = std::chrono::steady_clock::now();
        bool tocaSenal = ahora - ultimaSenal >= SENAL;
        // Se recorren las carpetas sólo si algo cambió, si quedaron archivos sin consultar o
        // cada tanto por las dudas; si no, sólo se avisa que el observador sigue andando.
        bool toca = hayAviso || quedanPendientes || ahora - ultimoRecorrido >= RECORRIDO_COMPLETO;
        if (!toca) {
            if (tocaSenal) {
                try {
                    conectar();
                    for (const Carpeta& carpeta: config.carpetas) {
                        consultar(carpeta, {});
                    }
                    ultimaSenal = ahora;
                } catch (const std::exception& e) {
                    protocolo.reset();
                    problema("No se pudo hablar con la PC principal (" + config.servidor +
                             "): " + e.what());
                }
            }
            return;
        }
        hayAviso = false;
        ultimoRecorrido = ahora;
        quedanPendientes = false;

        // Recorrer las carpetas y juntar lo que hay que consultar (lo nuevo o cambiado que ya
        // no está cambiando).
        std::map<std::string, std::pair<uint64_t, int64_t>> actual;
        std::vector<std::pair<const Carpeta*, std::vector<Visto>>> porCarpeta;
        bool hayAlgo = false;
        std::set<std::string> presentes;
        for (const Carpeta& carpeta: config.carpetas) {
            std::error_code error;
            if (!fs::is_directory(fs::u8path(carpeta.ruta), error)) {
                problema("No se encuentra la carpeta " + carpeta.ruta + " (" + carpeta.empresa +
                         ").");
            }
            std::vector<Visto> vistos = recorrer(carpeta);
            std::vector<Visto> aConsultar;
            const int64_t limite = static_cast<int64_t>(std::time(nullptr)) - 3;
            for (Visto& v: vistos) {
                std::string clave = claveDe(carpeta, v.archivo.archivo);
                std::pair<uint64_t, int64_t> datos{v.archivo.tamanio, v.archivo.modificado};
                actual[clave] = datos;
                presentes.insert(clave);
                auto respondido = estado.respondidos.find(clave);
                if (respondido != estado.respondidos.end() && respondido->second == datos) {
                    continue;
                }
                auto antes = anterior.find(clave);
                bool quieto = antes != anterior.end() && antes->second == datos &&
                              v.archivo.modificado <= limite && v.archivo.tamanio > 0;
                if (quieto) {
                    aConsultar.push_back(std::move(v));
                } else {
                    quedanPendientes = true;  // se vuelve a mirar en un ratito
                }
            }
            hayAlgo = hayAlgo || !aConsultar.empty();
            porCarpeta.emplace_back(&carpeta, std::move(aConsultar));
        }
        anterior = std::move(actual);

        // Olvidar los archivos que ya no están (para que el estado no crezca sin fin).
        for (auto it = estado.respondidos.begin(); it != estado.respondidos.end();) {
            bool deUnaCarpeta = false;
            for (const Carpeta& c: config.carpetas) {
                deUnaCarpeta = deUnaCarpeta || it->first.rfind(c.empresa + "|", 0) == 0;
            }
            if (deUnaCarpeta && presentes.count(it->first) == 0) {
                it = estado.respondidos.erase(it);
                estado.cambiado = true;
            } else {
                ++it;
            }
        }

        if (!hayAlgo && !tocaSenal) {
            return;
        }
        try {
            conectar();
            for (auto& [carpeta, lista]: porCarpeta) {
                if (lista.empty()) {
                    consultar(*carpeta, {});  // sólo la señal (y por si cambió la generación)
                    continue;
                }
                for (size_t desde = 0; desde < lista.size(); desde += POR_CONSULTA) {
                    std::vector<const Visto*> tanda;
                    for (size_t i = desde; i < lista.size() && i < desde + POR_CONSULTA; ++i) {
                        tanda.push_back(&lista[i]);
                    }
                    consultar(*carpeta, tanda);
                }
            }
            ultimaSenal = ahora;
        } catch (const std::exception& e) {
            protocolo.reset();
            quedanPendientes = quedanPendientes || hayAlgo;  // reintentar
            problema("No se pudo hablar con la PC principal (" + config.servidor + "): " +
                     e.what());
        }
        // Si algo no se pudo mandar (por ejemplo, abierto por otro programa), se reintenta.
        for (auto& [carpeta, lista]: porCarpeta) {
            for (const Visto& v: lista) {
                auto respondido = estado.respondidos.find(claveDe(*carpeta, v.archivo.archivo));
                if (respondido == estado.respondidos.end() ||
                    respondido->second !=
                            std::make_pair(v.archivo.tamanio, v.archivo.modificado)) {
                    quedanPendientes = true;
                }
            }
        }
        estado.guardar();
    }

public:
    Observador() { estado.cargar(); }

    // Devuelve cuando hay que cerrarse para actualizar.
    void correr() {
        anotar("Observador de facturas abierto.");
        while (true) {
            try {
                vuelta();
            } catch (const std::exception& e) {
                problema(std::string("Error: ") + e.what());
            }
            estado.guardar();
            auto ahora = std::chrono::steady_clock::now();
            if (config.completa() && ahora - ultimaRevisionVersion >= REVISION_VERSION) {
                ultimaRevisionVersion = ahora;
                if (hayVersionNueva(config, estado)) {
                    estado.guardar();
                    return;
                }
            }
            // Hasta la próxima vuelta, o antes si Windows avisa que cambió algo.
            if (avisos.esperar(quedanPendientes ? VUELTA_CON_PENDIENTES : VUELTA)) {
                hayAviso = true;
            }
        }
    }
};

}  // namespace

int main(int argc, char* argv[]) {
    carpetaPrograma = programaActual().parent_path();
    // Para probar: otra carpeta de configuración.
    std::vector<std::string> argumentos = plataforma::argumentos(argc, argv);
    carpetaDatos = argumentos.size() > 1 ? fs::u8path(argumentos[1]) : carpetaPrograma;
    if (!soyElUnico()) {
        return 0;  // ya hay uno andando en esta PC
    }
    Observador observador;
    observador.correr();
    soltarMarca();
    return 0;
}
