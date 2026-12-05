#ifndef TABLERO_H
#define TABLERO_H

#include <vector>

#include <QColor>
#include <QDateTime>
#include <QRectF>
#include <QString>
#include <QTimer>
#include <QWidget>

#include "../app_src/conexion.h"
#include "../common_src/pedido.h"

/*
 * Pantalla para proyectar: los pedidos que no están entregados y facturados, en letra grande,
 * de a páginas que rotan solas. Se actualiza sola y, si se corta la conexión, sigue mostrando
 * lo último que recibió con un aviso.
 *
 * Teclas: F11 o doble clic = pantalla completa · T = tema claro/oscuro · C = cambiar servidor
 *         ← → = página · + − 0 = tamaño de letra · F5 = actualizar
 * */
class Tablero: public QWidget {
    Q_OBJECT

public:
    explicit Tablero(ClienteServidor& cliente, QWidget* parent = nullptr);

protected:
    void paintEvent(QPaintEvent* evento) override;
    void keyPressEvent(QKeyEvent* evento) override;
    void mouseMoveEvent(QMouseEvent* evento) override;
    void mouseDoubleClickEvent(QMouseEvent* evento) override;
    void resizeEvent(QResizeEvent* evento) override;

private:
    struct Paleta {
        QColor fondo, banda, texto, tenue, linea;
    };

    // Posiciones de cada zona según el tamaño de la ventana.
    struct Geometria {
        qreal base;  // tamaño de letra de referencia, en píxeles
        QRectF encabezado, cabeceraTabla, filas, pie;
        qreal altoFila;
        int filasPorPagina;
    };

    ClienteServidor& cliente;
    std::vector<Pedido> pedidos;  // sólo los que se proyectan, ordenados
    bool conectado = false;
    bool recibioDatos = false;
    QString detalleConexion;
    QDateTime ultimaActualizacion;

    int pagina = 0;
    bool oscuro = true;
    qreal zoom = 1.0;
    QDateTime mostrarAyudaHasta;

    QTimer rotacion;
    QTimer reloj;
    QTimer ocultarCursor;

    Geometria calcular() const;
    Paleta paleta() const;
    int cantidadPaginas(const Geometria& g) const;

    void dibujarEncabezado(QPainter& p, const Geometria& g, const Paleta& c);
    void dibujarCabeceraTabla(QPainter& p, const Geometria& g, const Paleta& c);
    void dibujarFilas(QPainter& p, const Geometria& g, const Paleta& c);
    void dibujarPie(QPainter& p, const Geometria& g, const Paleta& c);

    void recibirPedidos(const std::vector<Pedido>& todos);
    void cambiarPagina(int delta);
    void alternarPantallaCompleta();
    void cambiarServidor();
    void mostrarAyuda();
    void guardarPreferencias() const;
};

// Pide la dirección del servidor ("192.168.0.15", o "192.168.0.15:puerto" si no es el de siempre). Devuelve false si se
// cancela.
bool pedirServidor(QWidget* padre, QString& host, QString& puerto);

// Clave de ajustes del puerto. Es distinta de la de la primera versión ("servidor/puerto",
// que guardaba 8080) para que ese valor viejo no se use.
#define CLAVE_PUERTO "conexion/puerto"

#endif
