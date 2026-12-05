#ifndef ARCHIVO_PEDIDOS_H
#define ARCHIVO_PEDIDOS_H

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <atomic>
#include <thread>
#include <string>
#include <vector>

#include "../common_src/pedido.h"

struct ContenidoArchivo {
    std::vector<Pedido> pedidos;

    // true si las líneas están en un formato anterior: hay que volver a guardarlas.
    bool formatoAnterior = false;

    // El id más alto que existe (archivados incluidos).
    uint32_t maximoId = 0;
};

class BaseDatos;

/*
 * Pedidos guardados en una base SQLite (pedidos.db), un pedido por fila (ver base_datos.h).
 * Cada fila es una línea de texto UTF-8 separada por tabs, como el archivo de antes:
 *
 *   <id> <fecha de carga> <razón social> <vendedor> <NP> <OC> <facturado> <completo>
 *   <en stock> <entrega> <bordado> <armado por> <espera pago> <envío> <monto neto>
 *   <fecha de armado> <entregas> <bultos (0: sin dato)>
 *
 * Los pedidos viejos ya cerrados se ARCHIVAN: siguen en la base pero no se cargan en memoria
 * (ver RegistroPedidos::archivarViejos).
 *
 * Si `pedidos.db` es todavía el archivo de texto de las versiones anteriores, al abrirlo se
 * pasa a la base y el original queda como "pedidos.db.texto".
 * */
// Si todavía no hay copia de hoy del archivo `ruta`, lo copia a
// "respaldos/<nombre>-aaaa-mm-dd<extensión>" (carpeta "respaldos" junto al archivo) y deja
// sólo las copias de los últimos días. Con `copiar`, la copia la hace esa función (para una
// base abierta). Nunca lanza.
void respaldoDiarioDe(const std::string& ruta,
                      const std::function<void(const std::filesystem::path&)>& copiar = nullptr);

// La copia diaria de una base SQLite, en otro hilo: así el primer cambio del día no espera a
// que se copie toda la base (con antivirus, puede tardar segundos).
class RespaldoDiario {
private:
    std::string ruta;
    std::thread hilo;
    std::atomic<bool> corriendo{false};

public:
    explicit RespaldoDiario(std::string ruta);
    ~RespaldoDiario();
    RespaldoDiario(const RespaldoDiario&) = delete;
    RespaldoDiario& operator=(const RespaldoDiario&) = delete;

    // Si todavía no hay copia de hoy (y no se está haciendo), la empieza. No espera.
    void pedir();
};

class ArchivoPedidos {
private:
    // Ruta del archivo (UTF-8).
    std::string ruta;
    std::unique_ptr<BaseDatos> base;
    std::string copiaTexto;  // el archivo de texto anterior, si se convirtió
    std::unique_ptr<RespaldoDiario> respaldo;

    // v5, o v3/v4 (`version`): lo que falta queda con su valor por defecto (sin vendedor,
    // mercadería en stock).
    std::vector<Pedido> leerFormatoActual(std::istream& entrada, int version) const;

    // Formato v1/v2: toma la cabecera de cada pedido y deduce los estados de sus items y entregas.
    std::vector<Pedido> leerFormatoAnterior(std::istream& entrada) const;

    // El archivo de texto de las versiones anteriores.
    ContenidoArchivo cargarTexto(const std::filesystem::path& rutaTexto) const;
    std::vector<Pedido> parsear(const std::vector<std::string>& lineas) const;

public:
    // Abre la base (y la crea o convierte el archivo de texto anterior si hace falta).
    explicit ArchivoPedidos(std::string ruta);
    ~ArchivoPedidos();

    // Los pedidos no archivados. Lanza si alguno está mal formado.
    ContenidoArchivo cargar() const;

    // Guarda sólo lo que cambió, todo junto (si falla, no queda nada a medias).
    void guardar(const std::vector<Pedido>& cambiados, const std::vector<uint32_t>& eliminados);
    void guardarTodos(const std::vector<Pedido>& pedidos);

    // --- archivo de pedidos viejos
    std::vector<Pedido> archivados() const;
    void archivar(const std::vector<uint32_t>& ids);
    std::optional<Pedido> archivado(uint32_t id) const;
    // Lo vuelve a los pedidos de siempre (para editarlo o borrarlo) y lo devuelve.
    std::optional<Pedido> sacarDelArchivo(uint32_t id);
    std::optional<Pedido> archivadoConNp(const std::string& np, uint32_t salvo) const;
    size_t cantidadArchivados() const;

    std::vector<uint32_t> ids() const;  // todos, archivados también

    // Datos sueltos guardados en la base (tabla meta), como los del reporte de pedidos.
    std::string dato(const std::string& nombre) const;
    void ponerDato(const std::string& nombre, const std::string& valor);

    // Si todavía no hay copia de hoy, copia la base a "respaldos/pedidos-aaaa-mm-dd.db"
    // y deja sólo las copias de los últimos días. Nunca lanza.
    void respaldoDiario() const;

    // Ruta del archivo de texto anterior si se convirtió al abrir; si no, vacío.
    const std::string& copiaDelTexto() const;

    static std::string lineaDe(const Pedido& pedido);
};

#endif
