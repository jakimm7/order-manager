#include "base_datos.h"

#include <fstream>
#include <stdexcept>

#include "../third_party/sqlite/sqlite3.h"

namespace {

// Sentencia preparada que se libera sola.
class Sentencia {
private:
    sqlite3_stmt* s = nullptr;

public:
    Sentencia(sqlite3* base, const std::string& sql) {
        if (sqlite3_prepare_v2(base, sql.c_str(), -1, &s, nullptr) != SQLITE_OK) {
            throw std::runtime_error(std::string("Error en la base de datos: ") +
                                     sqlite3_errmsg(base));
        }
    }
    ~Sentencia() { sqlite3_finalize(s); }
    Sentencia(const Sentencia&) = delete;
    Sentencia& operator=(const Sentencia&) = delete;

    void texto(int posicion, const std::string& valor) {
        sqlite3_bind_text(s, posicion, valor.c_str(), static_cast<int>(valor.size()),
                          SQLITE_TRANSIENT);
    }
    void entero(int posicion, int64_t valor) { sqlite3_bind_int64(s, posicion, valor); }
    // true si hay una fila para leer.
    bool paso() {
        int r = sqlite3_step(s);
        if (r == SQLITE_ROW) {
            return true;
        }
        if (r != SQLITE_DONE) {
            throw std::runtime_error(std::string("Error en la base de datos: ") +
                                     sqlite3_errmsg(sqlite3_db_handle(s)));
        }
        return false;
    }
    void reiniciar() {
        sqlite3_reset(s);
        sqlite3_clear_bindings(s);
    }
    std::string columnaTexto(int i) const {
        const unsigned char* t = sqlite3_column_text(s, i);
        return t == nullptr ? std::string()
                            : std::string(reinterpret_cast<const char*>(t),
                                          static_cast<size_t>(sqlite3_column_bytes(s, i)));
    }
    int64_t columnaEntero(int i) const { return sqlite3_column_int64(s, i); }
};

}  // namespace

BaseDatos::BaseDatos(const std::filesystem::path& ruta): ruta(ruta) {
    if (sqlite3_open_v2(ruta.u8string().c_str(), &base,
                        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
                        nullptr) != SQLITE_OK) {
        std::string error = base != nullptr ? sqlite3_errmsg(base) : "sin memoria";
        sqlite3_close(base);
        base = nullptr;
        throw std::runtime_error("No se pudo abrir " + ruta.u8string() + ": " + error);
    }
    sqlite3_busy_timeout(base, 5000);
    // WAL: cada cambio se agrega al final de "<base>-wal" (sin crear ni borrar archivos en
    // cada guardado, que en Windows con antivirus es lento). Si el programa se corta, la base
    // queda bien; si se corta la luz, a lo sumo se pierde el último cambio.
    ejecutar("PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL;");
    ejecutar("CREATE TABLE IF NOT EXISTS registros (id INTEGER PRIMARY KEY, "
             "archivado INTEGER NOT NULL DEFAULT 0, clave TEXT NOT NULL DEFAULT '', "
             "linea TEXT NOT NULL);"
             "CREATE INDEX IF NOT EXISTS registros_clave ON registros(clave);"
             "CREATE TABLE IF NOT EXISTS meta (nombre TEXT PRIMARY KEY, valor TEXT);");
}

BaseDatos::~BaseDatos() { sqlite3_close(base); }

void BaseDatos::fallar(const std::string& que) const {
    throw std::runtime_error("Error al " + que + " " + ruta.u8string() + ": " +
                             sqlite3_errmsg(base));
}

void BaseDatos::ejecutar(const std::string& sql) {
    char* error = nullptr;
    if (sqlite3_exec(base, sql.c_str(), nullptr, nullptr, &error) != SQLITE_OK) {
        std::string mensaje = error != nullptr ? error : "";
        sqlite3_free(error);
        throw std::runtime_error("Error en " + ruta.u8string() + ": " + mensaje);
    }
}

bool BaseDatos::esSqlite(const std::filesystem::path& ruta) {
    std::ifstream archivo(ruta, std::ios::binary);
    char cabecera[16] = {};
    archivo.read(cabecera, sizeof(cabecera));
    return archivo.gcount() == 16 && std::string(cabecera, 15) == "SQLite format 3";
}

std::string BaseDatos::meta(const std::string& nombre) const {
    Sentencia s(base, "SELECT valor FROM meta WHERE nombre = ?");
    s.texto(1, nombre);
    return s.paso() ? s.columnaTexto(0) : std::string();
}

void BaseDatos::ponerMeta(const std::string& nombre, const std::string& valor) {
    Sentencia s(base, "INSERT OR REPLACE INTO meta (nombre, valor) VALUES (?, ?)");
    s.texto(1, nombre);
    s.texto(2, valor);
    s.paso();
}

std::vector<std::string> BaseDatos::lineas(bool archivados) const {
    Sentencia s(base, "SELECT linea FROM registros WHERE archivado = ? ORDER BY id");
    s.entero(1, archivados ? 1 : 0);
    std::vector<std::string> resultado;
    while (s.paso()) {
        resultado.push_back(s.columnaTexto(0));
    }
    return resultado;
}

std::optional<std::string> BaseDatos::linea(uint32_t id, bool* archivado) const {
    Sentencia s(base, "SELECT linea, archivado FROM registros WHERE id = ?");
    s.entero(1, id);
    if (!s.paso()) {
        return std::nullopt;
    }
    if (archivado != nullptr) {
        *archivado = s.columnaEntero(1) != 0;
    }
    return s.columnaTexto(0);
}

std::optional<std::string> BaseDatos::archivadoConClave(const std::string& clave,
                                                        uint32_t salvo) const {
    Sentencia s(base,
                "SELECT linea FROM registros WHERE archivado = 1 AND clave = ? AND id <> ? "
                "LIMIT 1");
    s.texto(1, clave);
    s.entero(2, salvo);
    return s.paso() ? std::optional<std::string>(s.columnaTexto(0)) : std::nullopt;
}

std::vector<uint32_t> BaseDatos::ids() const {
    Sentencia s(base, "SELECT id FROM registros");
    std::vector<uint32_t> resultado;
    while (s.paso()) {
        resultado.push_back(static_cast<uint32_t>(s.columnaEntero(0)));
    }
    return resultado;
}

size_t BaseDatos::cantidadArchivados() const {
    Sentencia s(base, "SELECT COUNT(*) FROM registros WHERE archivado = 1");
    return s.paso() ? static_cast<size_t>(s.columnaEntero(0)) : 0;
}

void BaseDatos::guardar(const std::vector<Fila>& cambiadas,
                        const std::vector<uint32_t>& eliminadas) {
    ejecutar("BEGIN IMMEDIATE");
    try {
        Sentencia poner(base,
                        "INSERT OR REPLACE INTO registros (id, archivado, clave, linea) "
                        "VALUES (?, 0, ?, ?)");
        for (const Fila& f: cambiadas) {
            poner.reiniciar();
            poner.entero(1, f.id);
            poner.texto(2, f.clave);
            poner.texto(3, f.linea);
            poner.paso();
        }
        Sentencia borrar(base, "DELETE FROM registros WHERE id = ?");
        for (uint32_t id: eliminadas) {
            borrar.reiniciar();
            borrar.entero(1, id);
            borrar.paso();
        }
        ejecutar("COMMIT");
    } catch (...) {
        sqlite3_exec(base, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}

void BaseDatos::archivar(const std::vector<uint32_t>& ids, bool archivado) {
    ejecutar("BEGIN IMMEDIATE");
    try {
        Sentencia s(base, "UPDATE registros SET archivado = ? WHERE id = ?");
        for (uint32_t id: ids) {
            s.reiniciar();
            s.entero(1, archivado ? 1 : 0);
            s.entero(2, id);
            s.paso();
        }
        ejecutar("COMMIT");
    } catch (...) {
        sqlite3_exec(base, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}

void BaseDatos::copiar(const std::filesystem::path& origen,
                       const std::filesystem::path& destino) {
    sqlite3* fuente = nullptr;
    if (sqlite3_open_v2(origen.u8string().c_str(), &fuente, SQLITE_OPEN_READONLY, nullptr) !=
        SQLITE_OK) {
        sqlite3_close(fuente);
        throw std::runtime_error("No se pudo abrir " + origen.u8string());
    }
    sqlite3_busy_timeout(fuente, 5000);
    sqlite3* copia = nullptr;
    if (sqlite3_open(destino.u8string().c_str(), &copia) != SQLITE_OK) {
        sqlite3_close(copia);
        sqlite3_close(fuente);
        throw std::runtime_error("No se pudo crear " + destino.u8string());
    }
    sqlite3_backup* respaldo = sqlite3_backup_init(copia, "main", fuente, "main");
    int resultado = SQLITE_ERROR;
    if (respaldo != nullptr) {
        sqlite3_backup_step(respaldo, -1);
        resultado = sqlite3_backup_finish(respaldo);
    }
    sqlite3_close(copia);
    sqlite3_close(fuente);
    if (resultado != SQLITE_OK) {
        throw std::runtime_error("No se pudo copiar " + origen.u8string());
    }
}

void BaseDatos::copiarEn(const std::filesystem::path& destino) const {
    sqlite3* copia = nullptr;
    if (sqlite3_open(destino.u8string().c_str(), &copia) != SQLITE_OK) {
        sqlite3_close(copia);
        throw std::runtime_error("No se pudo crear " + destino.u8string());
    }
    sqlite3_backup* respaldo = sqlite3_backup_init(copia, "main", base, "main");
    int resultado = SQLITE_ERROR;
    if (respaldo != nullptr) {
        sqlite3_backup_step(respaldo, -1);
        resultado = sqlite3_backup_finish(respaldo);
    }
    sqlite3_close(copia);
    if (resultado != SQLITE_OK) {
        throw std::runtime_error("No se pudo copiar " + ruta.u8string() + " a " +
                                 destino.u8string());
    }
}
