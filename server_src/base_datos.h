#ifndef BASE_DATOS_H
#define BASE_DATOS_H

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

struct sqlite3;

/*
 * Base SQLite con una tabla de registros (pedidos o facturas), uno por fila:
 *
 *     registros(id INTEGER PRIMARY KEY, archivado INTEGER, clave TEXT, linea TEXT)
 *     meta(nombre TEXT PRIMARY KEY, valor TEXT)
 *
 * `linea` es el registro en el formato de texto de siempre (campos separados por tabulaciones),
 * así el código que lo lee y lo escribe es el mismo de antes. `clave` sirve para buscar sin
 * leer todo (el número de NP de los pedidos). `meta` guarda el formato de las líneas.
 *
 * Cada cambio guarda sólo las filas que cambiaron, en una transacción: si se corta la luz a
 * mitad, la base queda como antes del cambio.
 *
 * No es thread-safe: la usa cada registro con su mutex tomado.
 * */
class BaseDatos {
public:
    struct Fila {
        uint32_t id = 0;
        std::string clave;
        std::string linea;
    };

private:
    sqlite3* base = nullptr;
    std::filesystem::path ruta;

    void ejecutar(const std::string& sql);
    [[noreturn]] void fallar(const std::string& que) const;

public:
    // Abre (o crea) la base. Lanza std::runtime_error si no puede.
    explicit BaseDatos(const std::filesystem::path& ruta);
    ~BaseDatos();
    BaseDatos(const BaseDatos&) = delete;
    BaseDatos& operator=(const BaseDatos&) = delete;

    // Si el archivo existe y es una base SQLite (no un archivo de texto de antes).
    static bool esSqlite(const std::filesystem::path& ruta);

    std::string meta(const std::string& nombre) const;
    void ponerMeta(const std::string& nombre, const std::string& valor);

    // Las líneas, por id. `archivados`: las archivadas en vez de las demás.
    std::vector<std::string> lineas(bool archivados) const;
    std::optional<std::string> linea(uint32_t id, bool* archivado = nullptr) const;
    // Línea de un registro archivado con esa clave (otro que `salvo`).
    std::optional<std::string> archivadoConClave(const std::string& clave, uint32_t salvo) const;
    std::vector<uint32_t> ids() const;  // todos, archivados también
    size_t cantidadArchivados() const;

    // Guarda las filas que cambiaron (como no archivadas) y borra las eliminadas, todo junto.
    void guardar(const std::vector<Fila>& cambiadas, const std::vector<uint32_t>& eliminadas);
    void archivar(const std::vector<uint32_t>& ids, bool archivado = true);

    // Copia consistente de la base (aunque esté abierta) en `destino`.
    void copiarEn(const std::filesystem::path& destino) const;

    // Lo mismo, con una conexión propia (para hacerlo en otro hilo mientras la base se usa).
    static void copiar(const std::filesystem::path& origen, const std::filesystem::path& destino);
};

#endif
