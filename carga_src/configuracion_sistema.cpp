#include "configuracion_sistema.h"

#include <functional>
#include <stdexcept>

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include "../app_src/conexion.h"
#include "../common_src/protocolo.h"

namespace {

constexpr int LARGO_MINIMO = 4;

QString qs(const std::string& s) { return QString::fromStdString(s); }

QString celda(const QTableWidget* tabla, int fila, int columna) {
    const QTableWidgetItem* item = tabla->item(fila, columna);
    return item != nullptr ? item->text().trimmed() : QString();
}

QTableWidget* nuevaTabla(const QStringList& columnas) {
    auto* tabla = new QTableWidget(0, columnas.size());
    tabla->setHorizontalHeaderLabels(columnas);
    tabla->setSelectionBehavior(QAbstractItemView::SelectRows);
    tabla->setSelectionMode(QAbstractItemView::SingleSelection);
    tabla->verticalHeader()->setVisible(false);
    tabla->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    return tabla;
}

// Botones Agregar / Quitar debajo de una tabla.
QWidget* conBotones(QTableWidget* tabla, const QString& titulo, const QString& ayuda,
                    const std::function<void()>& agregar) {
    auto* grupo = new QGroupBox(titulo);
    auto* layout = new QVBoxLayout(grupo);
    auto* explicacion = new QLabel(ayuda);
    explicacion->setWordWrap(true);
    explicacion->setStyleSheet("color: gray;");
    layout->addWidget(explicacion);
    layout->addWidget(tabla, 1);
    auto* fila = new QHBoxLayout();
    auto* botonAgregar = new QPushButton("Agregar");
    auto* botonQuitar = new QPushButton("Quitar");
    fila->addWidget(botonAgregar);
    fila->addWidget(botonQuitar);
    fila->addStretch(1);
    layout->addLayout(fila);
    QObject::connect(botonAgregar, &QPushButton::clicked, tabla, [tabla, agregar] {
        agregar();
        tabla->setCurrentCell(tabla->rowCount() - 1, 0);
        tabla->editItem(tabla->item(tabla->rowCount() - 1, 0));
    });
    QObject::connect(botonQuitar, &QPushButton::clicked, tabla, [tabla] {
        if (tabla->currentRow() >= 0) {
            tabla->removeRow(tabla->currentRow());
        }
    });
    return grupo;
}

}  // namespace

// ---------------------------------------------------------------- EditorCatalogo

EditorCatalogo::EditorCatalogo(QWidget* parent): QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    empresas = nuevaTabla({"Nombre en las facturas", "Nombre corto (pestaña)"});
    layout->addWidget(conBotones(
            empresas, "Empresas que facturan",
            "Una pestaña de facturas por empresa. El nombre tiene que ser como figura en las "
            "facturas (por ejemplo, \"EMPRESA EJEMPLO S.R.L.\").",
            [this] { agregarEmpresa({}); }));

    vendedores = nuevaTabla({"Iniciales", "Nombre", "Nº en la nota", "Solapa fija"});
    vendedores->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    vendedores->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    vendedores->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    layout->addWidget(conBotones(
            vendedores, "Vendedores",
            "Las iniciales se guardan en cada pedido. \"Nº en la nota\" es el número con el que "
            "figura en las notas de pedido (VENDEDOR: 5); si no se sabe, dejarlo vacío. "
            "\"Solapa fija\": en las facturas, su solapa está aunque en el mes no tenga ninguna.",
            [this] { agregarVendedor({}); }),
                      2);

    apodos = nuevaTabla({"Apodo", "Nombre"});
    layout->addWidget(conBotones(
            apodos, "Apodos (rankings de armadores y repartidores)",
            "Si a alguien lo anotan con dos nombres distintos (\"Juancito\" y \"Juan\"), "
            "se lo cuenta una sola vez, con el nombre.",
            [this] { agregarApodo({}); }));

    for (QTableWidget* tabla: {empresas, vendedores, apodos}) {
        connect(tabla, &QTableWidget::itemChanged, this, [this] {
            if (!llenando) {
                emit cambiado();
            }
        });
        connect(tabla->model(), &QAbstractItemModel::rowsRemoved, this, [this] {
            if (!llenando) {
                emit cambiado();
            }
        });
    }
}

void EditorCatalogo::agregarEmpresa(const Empresa& empresa) {
    int fila = empresas->rowCount();
    empresas->insertRow(fila);
    empresas->setItem(fila, 0, new QTableWidgetItem(qs(empresa.nombre)));
    empresas->setItem(fila, 1, new QTableWidgetItem(qs(empresa.titulo)));
}

void EditorCatalogo::agregarVendedor(const Vendedor& vendedor) {
    int fila = vendedores->rowCount();
    vendedores->insertRow(fila);
    vendedores->setItem(fila, 0, new QTableWidgetItem(qs(vendedor.iniciales)));
    vendedores->setItem(fila, 1, new QTableWidgetItem(qs(vendedor.nombre)));
    vendedores->setItem(fila, 2,
                        new QTableWidgetItem(vendedor.numeroEnNota == SIN_NUMERO
                                                     ? QString()
                                                     : QString::number(vendedor.numeroEnNota)));
    auto* solapa = new QTableWidgetItem();
    solapa->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    solapa->setCheckState(vendedor.solapaFija ? Qt::Checked : Qt::Unchecked);
    vendedores->setItem(fila, 3, solapa);
}

void EditorCatalogo::agregarApodo(const Apodo& apodo) {
    int fila = apodos->rowCount();
    apodos->insertRow(fila);
    apodos->setItem(fila, 0, new QTableWidgetItem(qs(apodo.apodo)));
    apodos->setItem(fila, 1, new QTableWidgetItem(qs(apodo.nombre)));
}

void EditorCatalogo::mostrar(const Catalogo& catalogo) {
    llenando = true;
    empresas->setRowCount(0);
    vendedores->setRowCount(0);
    apodos->setRowCount(0);
    for (const Apodo& a: catalogo.apodos) {
        agregarApodo(a);
    }
    for (const Empresa& e: catalogo.empresas) {
        agregarEmpresa(e);
    }
    for (const Vendedor& v: catalogo.vendedores) {
        agregarVendedor(v);
    }
    llenando = false;
}

Catalogo EditorCatalogo::leer() const {
    Catalogo catalogo;
    for (int fila = 0; fila < empresas->rowCount(); ++fila) {
        Empresa e{celda(empresas, fila, 0).toStdString(), celda(empresas, fila, 1).toStdString()};
        if (!e.nombre.empty() || !e.titulo.empty()) {
            catalogo.empresas.push_back(e);
        }
    }
    for (int fila = 0; fila < vendedores->rowCount(); ++fila) {
        Vendedor v;
        v.iniciales = celda(vendedores, fila, 0).toStdString();
        v.nombre = celda(vendedores, fila, 1).toStdString();
        QString numero = celda(vendedores, fila, 2);
        if (v.iniciales.empty() && v.nombre.empty() && numero.isEmpty()) {
            continue;  // fila vacía (se agregó y no se completó)
        }
        if (!numero.isEmpty()) {
            bool esNumero = false;
            v.numeroEnNota = numero.toInt(&esNumero);
            if (!esNumero || v.numeroEnNota < 0) {
                throw std::invalid_argument("\"" + numero.toStdString() +
                                            "\" no es un número de vendedor válido.");
            }
        }
        const QTableWidgetItem* solapa = vendedores->item(fila, 3);
        v.solapaFija = solapa != nullptr && solapa->checkState() == Qt::Checked;
        catalogo.vendedores.push_back(v);
    }
    for (int fila = 0; fila < apodos->rowCount(); ++fila) {
        Apodo a{celda(apodos, fila, 0).toStdString(), celda(apodos, fila, 1).toStdString()};
        if (!a.apodo.empty() || !a.nombre.empty()) {
            catalogo.apodos.push_back(a);
        }
    }
    catalogo::validar(catalogo);
    return catalogo;
}

// ---------------------------------------------------------------- PestaniaConfiguracion

PestaniaConfiguracion::PestaniaConfiguracion(ClienteServidor& cliente, QWidget* parent):
        QWidget(parent), cliente(cliente) {
    auto* layout = new QVBoxLayout(this);
    editor = new EditorCatalogo();
    editor->mostrar(catalogo::actual());
    layout->addWidget(editor, 1);

    auto* fila = new QHBoxLayout();
    botonGuardar = new QPushButton("Guardar cambios");
    botonGuardar->setEnabled(false);
    auto* botonDeshacer = new QPushButton("Descartar cambios");
    fila->addWidget(botonGuardar);
    fila->addWidget(botonDeshacer);
    fila->addStretch(1);
    layout->addLayout(fila);
    aviso = new QLabel("Los cambios en las empresas se ven al volver a abrir el programa en cada "
                       "PC; los de los vendedores, enseguida.");
    aviso->setWordWrap(true);
    aviso->setStyleSheet("color: gray;");
    layout->addWidget(aviso);

    connect(editor, &EditorCatalogo::cambiado, this, [this] { botonGuardar->setEnabled(true); });
    connect(botonGuardar, &QPushButton::clicked, this, &PestaniaConfiguracion::guardar);
    connect(botonDeshacer, &QPushButton::clicked, this, [this] {
        editor->mostrar(catalogo::actual());
        botonGuardar->setEnabled(false);
    });
    connect(&cliente, &ClienteServidor::respuestaRecibida, this,
            [this](quint64 id, bool exito, const QString& mensaje, quint32) {
                if (id != pedidoGuardar) {
                    return;
                }
                pedidoGuardar = 0;
                if (!exito) {
                    botonGuardar->setEnabled(true);
                    QMessageBox::warning(this, "Configuración", mensaje);
                    return;
                }
                catalogo::establecer(enviado);
                editor->mostrar(enviado);
                aviso->setText(mensaje);
            });
}

void PestaniaConfiguracion::guardar() {
    try {
        enviado = editor->leer();
    } catch (const std::invalid_argument& e) {
        QMessageBox::warning(this, "Configuración", QString::fromUtf8(e.what()));
        return;
    }
    botonGuardar->setEnabled(false);
    pedidoGuardar = cliente.administrar(Operacion::GuardarCatalogo, QString(), QString(),
                                        qs(catalogo::aTexto(enviado)));
}

// ---------------------------------------------------------------- AsistenteInicial

AsistenteInicial::AsistenteInicial(const QString& host, const QString& puerto, QWidget* parent):
        QDialog(parent), host(host), puerto(puerto) {
    setWindowTitle("Configuración inicial del sistema de pedidos");
    resize(760, 720);
    auto* layout = new QVBoxLayout(this);
    auto* titulo = new QLabel(
            "<b style='font-size:15pt'>Bienvenido/a</b><br>El sistema todavía no está "
            "configurado. Creá el usuario administrador y cargá las empresas y los vendedores. "
            "Todo se puede cambiar después desde las pestañas <b>Usuarios</b> y "
            "<b>Configuración</b>.");
    titulo->setWordWrap(true);
    layout->addWidget(titulo);

    auto* grupo = new QGroupBox("Administrador");
    auto* formulario = new QFormLayout(grupo);
    usuario = new QLineEdit();
    contrasenia = new QLineEdit();
    repetida = new QLineEdit();
    contrasenia->setEchoMode(QLineEdit::Password);
    repetida->setEchoMode(QLineEdit::Password);
    formulario->addRow("Usuario:", usuario);
    formulario->addRow("Contraseña:", contrasenia);
    formulario->addRow("Repetila:", repetida);
    layout->addWidget(grupo);

    editor = new EditorCatalogo();
    layout->addWidget(editor, 1);

    error = new QLabel();
    error->setWordWrap(true);
    error->setStyleSheet("color: #d7443e;");
    layout->addWidget(error);

    auto* botones = new QDialogButtonBox();
    botonTerminar = botones->addButton("Terminar y entrar", QDialogButtonBox::AcceptRole);
    botones->addButton("Salir", QDialogButtonBox::RejectRole);
    connect(botonTerminar, &QPushButton::clicked, this, &AsistenteInicial::terminar);
    connect(botones, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(botones);
    usuario->setFocus();
}

Sesion AsistenteInicial::sesion() const { return resultado; }

void AsistenteInicial::terminar() {
    QString u = usuario->text().trimmed();
    if (u.isEmpty()) {
        error->setText("Escribí el nombre del usuario administrador.");
        usuario->setFocus();
        return;
    }
    if (contrasenia->text().size() < LARGO_MINIMO) {
        error->setText(QString("La contraseña tiene que tener al menos %1 caracteres.")
                               .arg(LARGO_MINIMO));
        contrasenia->setFocus();
        return;
    }
    if (contrasenia->text() != repetida->text()) {
        error->setText("Las dos contraseñas no son iguales.");
        repetida->clear();
        repetida->setFocus();
        return;
    }
    Catalogo catalogo;
    try {
        catalogo = editor->leer();
    } catch (const std::invalid_argument& e) {
        error->setText(QString::fromUtf8(e.what()));
        return;
    }
    botonTerminar->setEnabled(false);
    error->setText("Guardando…");
    Respuesta respuesta;
    try {
        respuesta = conServidor<Respuesta>(
                host, puerto,
                [u = u.toStdString(), c = contrasenia->text().toStdString(),
                 t = catalogo::aTexto(catalogo)](ProtocoloClient& p) {
                    return p.administrar(Operacion::ConfiguracionInicial, u, c, t);
                });
    } catch (const std::exception& e) {
        respuesta.mensaje = e.what();
    }
    botonTerminar->setEnabled(true);
    if (!respuesta.exito) {
        error->setText(qs(respuesta.mensaje));
        return;
    }
    catalogo::establecer(catalogo);
    resultado = {u, contrasenia->text(), Rol::Administrador};
    accept();
}

// ---------------------------------------------------------------- consultarSistema

std::optional<EstadoSistema> consultarSistema(const QString& host, const QString& puerto) {
    try {
        Respuesta r = conServidor<Respuesta>(
                host, puerto, [](ProtocoloClient& p) { return p.pedirCatalogo(); });
        if (!r.exito) {
            return std::nullopt;
        }
        EstadoSistema estado;
        estado.catalogo = catalogo::desdeTexto(r.mensaje);
        estado.sinConfigurar = r.idPedido == 1;
        return estado;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}
