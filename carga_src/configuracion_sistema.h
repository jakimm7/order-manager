#ifndef CONFIGURACION_SISTEMA_H
#define CONFIGURACION_SISTEMA_H

#include <optional>

#include <QDialog>
#include <QString>
#include <QWidget>

#include "../common_src/catalogo.h"

#include "dialogo_login.h"

class ClienteServidor;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

/*
 * Configuración propia de cada instalación (nada de esto está en el código):
 *  - EditorCatalogo: las empresas que facturan, los vendedores y los apodos (rankings).
 *  - PestaniaConfiguracion: la pestaña del administrador para cambiarlos.
 *  - AsistenteInicial: la primera vez (el servidor todavía no tiene usuarios) crea el
 *    administrador y carga las empresas y los vendedores.
 * */

// Tablas editables: empresas, vendedores y apodos.
class EditorCatalogo: public QWidget {
    Q_OBJECT

public:
    explicit EditorCatalogo(QWidget* parent = nullptr);

    void mostrar(const Catalogo& catalogo);

    // Lo que hay en las tablas, validado. Lanza std::invalid_argument con un mensaje para
    // mostrar si falta algo o hay repetidos.
    Catalogo leer() const;

signals:
    void cambiado();

private:
    QTableWidget* empresas;
    QTableWidget* vendedores;
    QTableWidget* apodos;
    bool llenando = false;

    void agregarEmpresa(const Empresa& empresa);
    void agregarVendedor(const Vendedor& vendedor);
    void agregarApodo(const Apodo& apodo);
};

// Pestaña "Configuración" del administrador.
class PestaniaConfiguracion: public QWidget {
    Q_OBJECT

public:
    explicit PestaniaConfiguracion(ClienteServidor& cliente, QWidget* parent = nullptr);

private:
    ClienteServidor& cliente;
    EditorCatalogo* editor;
    QPushButton* botonGuardar;
    QLabel* aviso;
    quint64 pedidoGuardar = 0;
    Catalogo enviado;

    void guardar();
};

// Configuración inicial: administrador, empresas y vendedores.
class AsistenteInicial: public QDialog {
    Q_OBJECT

public:
    AsistenteInicial(const QString& host, const QString& puerto, QWidget* parent = nullptr);

    // Después de aceptado: la sesión del administrador recién creado.
    Sesion sesion() const;

private:
    QString host, puerto;
    Sesion resultado;
    QLineEdit* usuario;
    QLineEdit* contrasenia;
    QLineEdit* repetida;
    EditorCatalogo* editor;
    QLabel* error;
    QPushButton* botonTerminar;

    void terminar();
};

// El catálogo y si el sistema todavía necesita la configuración inicial, preguntándole al
// servidor (sin sesión). Vacío si no se pudo (servidor apagado...).
struct EstadoSistema {
    Catalogo catalogo;
    bool sinConfigurar = false;
};
std::optional<EstadoSistema> consultarSistema(const QString& host, const QString& puerto);

#endif
