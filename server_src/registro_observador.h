#ifndef REGISTRO_OBSERVADOR_H
#define REGISTRO_OBSERVADOR_H

#include <cstdint>
#include <ctime>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

/*
 * Lo que el servidor necesita para el observador de facturas (el programa oculto que mira la
 * carpeta de facturas y manda cada PDF nuevo). Se guarda en "observador.db", junto a
 * pedidos.db:
 *
 *     # gestor-observador v1
 *     G <generación>
 *     O <sha256 de la clave> <nombre de la PC> <fecha de alta>      (observadores autorizados)
 *     V <empresa> <archivo> <motivo>     (archivos ya vistos que no son facturas para cargar:
 *                                         descartados, duplicados, eliminados, "No cargar")
 *     I <empresa> <número>               (impagas anteriores a FECHA_INICIO que sí se cargan)
 *     N 1                                (ya se cargan las notas de crédito)
 *
 * Campos separados por tabulaciones. <empresa> es la clave de la razón social
 * (texto::claveRazonSocial) y <archivo>, la ruta relativa a la carpeta en minúsculas.
 *
 * Thread-safe.
 * */
class RegistroObservador {
private:
    struct Observador {
        std::string hash;
        std::string nombrePc;
        std::string alta;
    };
    // Lo último que se supo de cada observador y carpeta (sólo en memoria).
    struct Estado {
        std::string nombrePc;
        std::string empresa;
        std::string carpeta;
        std::time_t ultimaSenal = 0;
        std::string ultimo;  // lo último que pasó con un archivo
        std::time_t cuandoUltimo = 0;
    };

    mutable std::mutex mutex;
    std::filesystem::path ruta;
    uint32_t generacion = 1;
    std::vector<Observador> observadores;
    std::set<std::pair<std::string, std::string>> vistas;
    std::map<std::pair<std::string, std::string>, std::string> motivos;
    std::map<std::string, std::vector<std::string>> impagas;
    std::map<std::pair<std::string, std::string>, Estado> estados;  // (hash, empresa)

    bool notasDeCredito = false;  // si ya se cargan las notas de crédito ("N 1")
    void cargar();
    void guardar() const;
    std::optional<std::string> hashValido(const std::string& clave) const;

public:
    // `carpeta`: la de pedidos.db.
    explicit RegistroObservador(const std::filesystem::path& carpeta);

    // Autoriza a un observador nuevo (reemplaza al anterior de la misma PC) y devuelve su
    // clave (sólo se guarda su hash).
    std::string registrar(const std::string& nombrePc);

    // Nombre de la PC del observador con esa clave, si es válida.
    std::optional<std::string> pcDe(const std::string& clave) const;

    // El observador dio señales de vida mirando `carpeta` (de `empresa`).
    void senal(const std::string& clave, const std::string& empresa, const std::string& carpeta);
    // Qué pasó con el último archivo que mandó (para mostrarlo en la pestaña).
    void anotar(const std::string& clave, const std::string& empresa, const std::string& mensaje);

    bool visto(const std::string& empresa, const std::string& archivo) const;
    void marcarVisto(const std::string& empresa, const std::string& archivo,
                     const std::string& motivo);
    // Varios de una vez (lo que la PC de facturación ya había descartado o elegido no cargar).
    // Devuelve cuántos eran nuevos.
    size_t marcarVistos(const std::string& empresa, const std::vector<std::string>& archivos,
                        const std::string& motivo);

    std::vector<std::string> impagasDe(const std::string& empresa) const;
    void guardarImpagas(const std::string& empresa, const std::vector<std::string>& numeros);
    bool enImpagas(const std::string& empresa, const std::string& numero) const;
    // Saca el número de la lista (ya se cargó su factura).
    void consumirImpaga(const std::string& empresa, const std::string& numero);

    uint32_t generacionActual() const;

    // Un renglón por observador y carpeta: "PC \t empresa \t carpeta \t segundos desde la
    // última señal \t lo último que pasó".
    std::string estado() const;

    // Carpeta para los PDF que se leen (se borran enseguida).
    std::filesystem::path carpetaTemporal() const;

    // Clave para agrupar: la de la empresa (sin puntos ni espacios) y el archivo en minúsculas.
    static std::string claveEmpresa(const std::string& empresa);
    static std::string claveArchivo(const std::string& archivo);
};

#endif
