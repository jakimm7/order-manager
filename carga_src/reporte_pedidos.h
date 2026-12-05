#ifndef REPORTE_PEDIDOS_H
#define REPORTE_PEDIDOS_H

#include <map>
#include <memory>
#include <set>
#include <vector>

#include <QDialog>
#include <QImage>
#include <QTemporaryDir>
#include <QWidget>

#include "../common_src/pedido.h"
#include "../common_src/reporte.h"

class ClienteServidor;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QProcess;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

/*
 * Visor de PDF dentro del programa: convierte cada hoja en imagen con pdftoppm (de poppler,
 * junto al programa, como pdftotext) y las muestra una debajo de la otra. Recuerda las ya
 * convertidas (por clave) para volver a mostrarlas al instante.
 * */
class VisorPdf: public QWidget {
    Q_OBJECT

public:
    explicit VisorPdf(QWidget* parent = nullptr);
    ~VisorPdf() override;

    // Muestra un texto en lugar del PDF ("Cargando…", "No tiene PDF").
    void mostrarMensaje(const QString& texto);

    // Muestra el PDF (`clave`: con qué recordarlo, por ejemplo el id del pedido).
    void mostrarPdf(quint32 clave, const QByteArray& datos);

    // Si ya tiene convertido el PDF de esa clave (lo muestra y devuelve true).
    bool mostrarGuardado(quint32 clave);

    // Convierte de antemano (sin mostrarlo), para que el próximo se vea al instante.
    void preparar(quint32 clave, const QByteArray& datos);
    bool tiene(quint32 clave) const;

protected:
    void resizeEvent(QResizeEvent* evento) override;

private:
    QTemporaryDir carpeta;
    std::map<quint32, std::vector<QImage>> hojas;  // ya convertidos
    std::set<quint32> convirtiendo;
    quint32 actual = 0;
    bool hayActual = false;
    double zoom = 1.0;  // 1 = al ancho de la ventana

    QScrollArea* desplazamiento;
    QWidget* contenido;
    QVBoxLayout* columna;
    QLabel* mensaje;
    QLabel* etiquetaZoom;

    void convertir(quint32 clave, const QByteArray& datos);
    void dibujar();
};

/*
 * Reporte de pedidos (botón del administrador): recorre los pedidos en pantalla, de a uno,
 * para escribir sus PENDIENTES y FECHA ESTIMADA DE ENTREGA mirando la nota de pedido al lado,
 * y lo pasa a un PDF (RAZÓN SOCIAL, NÚMERO DE OC O NP, PENDIENTES, FECHA ESTIMADA DE ENTREGA).
 * Lo escrito se guarda en el servidor: el próximo reporte arranca con eso.
 * */
class DialogoReporte: public QDialog {
    Q_OBJECT

public:
    DialogoReporte(ClienteServidor& cliente, std::vector<Pedido> pedidos,
                   QWidget* parent = nullptr);

protected:
    void done(int resultado) override;

private:
    ClienteServidor& cliente;
    std::vector<Pedido> pedidos;  // por razón social
    std::map<quint32, DatoReporte> datos;      // lo escrito
    std::map<quint32, DatoReporte> guardados;  // lo que tiene el servidor
    int actual = -1;
    bool llenando = false;

    std::set<quint64> consultas;              // PedirDatosReporte pendientes
    bool consultaFallida = false;
    std::map<quint64, std::map<quint32, DatoReporte>> guardando;  // solicitud -> lo mandado
    std::map<quint64, quint32> pdfsPedidos;   // solicitud -> pedido
    std::set<quint32> pdfsEnCamino;
    std::set<quint32> sinPdf;                 // el servidor no lo tiene

    QListWidget* lista;
    QLabel* titulo;
    QLabel* subtitulo;
    QPlainTextEdit* pendientes;
    QLineEdit* fecha;
    QPushButton* anterior;
    QPushButton* siguiente;
    QPushButton* generar;
    QLabel* estado;
    VisorPdf* visor;

    void construir();
    void pedirDatos();
    void elegir(int indice);
    void tomarLoEscrito();      // del formulario a `datos`
    void guardarCambios();      // manda al servidor lo que cambió
    void pedirPdf(int indice, bool mostrar);
    void rotular(int indice);   // el renglón de la lista
    void actualizarEstado();
    void generarPdf();

    void alRecibirRespuesta(quint64 id, bool exito, const QString& mensaje);
    void alRecibirNota(quint64 id, bool exito, const QString& mensaje, const QByteArray& datos);
};

#endif
