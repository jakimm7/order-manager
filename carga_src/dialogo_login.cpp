#include "dialogo_login.h"

#include <chrono>
#include <future>
#include <memory>
#include <stdexcept>
#include <thread>

#include <QApplication>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QVBoxLayout>

#include "../common_src/protocolo.h"
#include "../common_src/socket.h"

namespace {

const char* const CLAVE_ULTIMO_USUARIO = "sesion/ultimoUsuario";
// Si el servidor no contesta en este tiempo, se avisa (la PC principal apagada, otra IP...).
constexpr int ESPERA_MAXIMA_MS = 10000;
constexpr int LARGO_MINIMO = 4;

}  // namespace

template <typename T>
T conServidor(const QString& host, const QString& puerto,
              const std::function<T(ProtocoloClient&)>& tarea) {
    struct Estado {
        std::promise<T> promesa;
    };
    auto estado = std::make_shared<Estado>();
    std::future<T> futuro = estado->promesa.get_future();
    std::string h = host.toStdString(), p = puerto.toStdString();
    // Hilo suelto: si el servidor no responde, se deja (el connect de Windows puede tardar).
    std::thread([estado, h, p, tarea] {
        try {
            ProtocoloClient protocolo(Socket(h.c_str(), p.c_str()));
            protocolo.establecerTiempoDeEspera(ESPERA_MAXIMA_MS);
            protocolo.saludar();
            estado->promesa.set_value(tarea(protocolo));
        } catch (...) {
            estado->promesa.set_exception(std::current_exception());
        }
    }).detach();
    auto limite = std::chrono::steady_clock::now() + std::chrono::milliseconds(ESPERA_MAXIMA_MS);
    while (futuro.wait_for(std::chrono::milliseconds(20)) != std::future_status::ready) {
        QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        if (std::chrono::steady_clock::now() > limite) {
            throw std::runtime_error("La PC principal (" + h + ") no responde. Revisá que esté "
                                     "prendida y con el servidor abierto.");
        }
    }
    try {
        return futuro.get();
    } catch (const ProtocoloIncompatibleError&) {
        throw std::runtime_error("Este programa y el de la PC principal son de versiones "
                                 "distintas. Cerrá y volvé a abrir desde el acceso directo.");
    } catch (const std::exception& e) {
        throw std::runtime_error("No se pudo conectar con la PC principal (" + h + ":" + p +
                                 "): " + e.what());
    }
}

template ResultadoSesion conServidor<ResultadoSesion>(
        const QString&, const QString&, const std::function<ResultadoSesion(ProtocoloClient&)>&);
template Respuesta conServidor<Respuesta>(const QString&, const QString&,
                                          const std::function<Respuesta(ProtocoloClient&)>&);

DialogoLogin::DialogoLogin(const QString& host, const QString& puerto, QWidget* parent):
        QDialog(parent), host(host), puerto(puerto) {
    setWindowTitle("Entrar al sistema de pedidos");
    setFixedWidth(420);
    auto* layout = new QVBoxLayout(this);
    paginas = new QStackedWidget();
    layout->addWidget(paginas);

    // --- Entrada
    auto* entrada = new QWidget();
    auto* le = new QVBoxLayout(entrada);
    le->addWidget(new QLabel("<b style='font-size:16pt'>Pedidos</b><br>Entrá con tu usuario y "
                             "contraseña."));
    auto* formulario = new QFormLayout();
    usuario = new QLineEdit(QSettings().value(CLAVE_ULTIMO_USUARIO).toString());
    contrasenia = new QLineEdit();
    contrasenia->setEchoMode(QLineEdit::Password);
    formulario->addRow("Usuario:", usuario);
    formulario->addRow("Contraseña:", contrasenia);
    le->addLayout(formulario);
    estadoEntrada = new QLabel();
    estadoEntrada->setWordWrap(true);
    estadoEntrada->setStyleSheet("color: #d7443e;");
    le->addWidget(estadoEntrada);
    auto* botones = new QDialogButtonBox();
    botonEntrar = botones->addButton("Entrar", QDialogButtonBox::AcceptRole);
    botones->addButton("Salir", QDialogButtonBox::RejectRole);
    botonEntrar->setDefault(true);
    connect(botonEntrar, &QPushButton::clicked, this, &DialogoLogin::entrar);
    connect(botones, &QDialogButtonBox::rejected, this, &QDialog::reject);
    le->addWidget(botones);
    auto* servidor = new QLabel("PC principal: " + host + ":" + puerto);
    servidor->setStyleSheet("color: gray;");
    le->addWidget(servidor);
    paginas->addWidget(entrada);

    // --- Contraseña nueva
    auto* cambio = new QWidget();
    auto* lc = new QVBoxLayout(cambio);
    auto* explicacion = new QLabel("<b style='font-size:14pt'>Elegí tu contraseña</b><br>Es la "
                                   "primera vez que entrás (o te la resetearon): elegí una "
                                   "contraseña nueva, de al menos 4 caracteres, que sólo sepas "
                                   "vos.");
    explicacion->setWordWrap(true);
    lc->addWidget(explicacion);
    auto* fc = new QFormLayout();
    nueva = new QLineEdit();
    nueva->setEchoMode(QLineEdit::Password);
    repetida = new QLineEdit();
    repetida->setEchoMode(QLineEdit::Password);
    fc->addRow("Contraseña nueva:", nueva);
    fc->addRow("Repetila:", repetida);
    lc->addLayout(fc);
    estadoCambio = new QLabel();
    estadoCambio->setWordWrap(true);
    estadoCambio->setStyleSheet("color: #d7443e;");
    lc->addWidget(estadoCambio);
    auto* botonesCambio = new QDialogButtonBox();
    botonCambiar = botonesCambio->addButton("Guardar y entrar", QDialogButtonBox::AcceptRole);
    botonesCambio->addButton("Salir", QDialogButtonBox::RejectRole);
    connect(botonCambiar, &QPushButton::clicked, this, &DialogoLogin::cambiar);
    connect(botonesCambio, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lc->addWidget(botonesCambio);
    paginas->addWidget(cambio);

    if (usuario->text().isEmpty()) {
        usuario->setFocus();
    } else {
        contrasenia->setFocus();
    }
}

Sesion DialogoLogin::sesion() const { return resultado; }

void DialogoLogin::entrar() {
    QString u = usuario->text().trimmed();
    QString c = contrasenia->text();
    if (u.isEmpty() || c.isEmpty()) {
        estadoEntrada->setText("Escribí el usuario y la contraseña.");
        return;
    }
    botonEntrar->setEnabled(false);
    estadoEntrada->setStyleSheet("color: gray;");
    estadoEntrada->setText("Entrando…");
    ResultadoSesion respuesta;
    try {
        respuesta = conServidor<ResultadoSesion>(
                host, puerto, [u = u.toStdString(), c = c.toStdString()](ProtocoloClient& p) {
                    return p.iniciarSesion(u, c);
                });
    } catch (const std::exception& e) {
        respuesta.mensaje = e.what();
    }
    botonEntrar->setEnabled(true);
    estadoEntrada->setStyleSheet("color: #d7443e;");
    if (!respuesta.exito) {
        estadoEntrada->setText(QString::fromStdString(respuesta.mensaje));
        contrasenia->selectAll();
        contrasenia->setFocus();
        return;
    }
    resultado.usuario = QString::fromStdString(respuesta.usuario);
    resultado.contrasenia = c;
    resultado.rol = respuesta.rol;
    QSettings().setValue(CLAVE_ULTIMO_USUARIO, resultado.usuario);
    if (respuesta.debeCambiar) {
        paginas->setCurrentIndex(1);
        botonCambiar->setDefault(true);
        nueva->setFocus();
        return;
    }
    accept();
}

void DialogoLogin::cambiar() {
    if (nueva->text().size() < LARGO_MINIMO) {
        estadoCambio->setText("Tiene que tener al menos 4 caracteres.");
        return;
    }
    if (nueva->text() != repetida->text()) {
        estadoCambio->setText("Las dos no son iguales: escribilas de nuevo.");
        repetida->clear();
        repetida->setFocus();
        return;
    }
    botonCambiar->setEnabled(false);
    Respuesta respuesta;
    try {
        respuesta = conServidor<Respuesta>(
                host, puerto,
                [u = resultado.usuario.toStdString(), a = resultado.contrasenia.toStdString(),
                 n = nueva->text().toStdString()](ProtocoloClient& p) {
                    return p.cambiarContrasenia(u, a, n);
                });
    } catch (const std::exception& e) {
        respuesta.mensaje = e.what();
    }
    botonCambiar->setEnabled(true);
    if (!respuesta.exito) {
        estadoCambio->setText(QString::fromStdString(respuesta.mensaje));
        return;
    }
    resultado.contrasenia = nueva->text();
    accept();
}

std::optional<Sesion> DialogoLogin::entrarSinPreguntar(const QString& host, const QString& puerto,
                                                       const QString& usuario,
                                                       const QString& contrasenia) {
    try {
        ResultadoSesion r = conServidor<ResultadoSesion>(
                host, puerto,
                [u = usuario.toStdString(), c = contrasenia.toStdString()](ProtocoloClient& p) {
                    return p.iniciarSesion(u, c);
                });
        if (!r.exito || r.debeCambiar) {
            return std::nullopt;
        }
        return Sesion{QString::fromStdString(r.usuario), contrasenia, r.rol};
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

std::optional<std::pair<QString, QString>> pedirCambioContrasenia(QWidget* parent) {
    QDialog dialogo(parent);
    dialogo.setWindowTitle("Cambiar mi contraseña");
    auto* layout = new QVBoxLayout(&dialogo);
    auto* formulario = new QFormLayout();
    auto* actual = new QLineEdit();
    auto* nueva = new QLineEdit();
    auto* repetida = new QLineEdit();
    for (QLineEdit* campo: {actual, nueva, repetida}) {
        campo->setEchoMode(QLineEdit::Password);
    }
    formulario->addRow("Contraseña actual:", actual);
    formulario->addRow("Contraseña nueva:", nueva);
    formulario->addRow("Repetila:", repetida);
    layout->addLayout(formulario);
    auto* error = new QLabel();
    error->setStyleSheet("color: #d7443e;");
    layout->addWidget(error);
    auto* botones = new QDialogButtonBox();
    auto* guardar = botones->addButton("Guardar", QDialogButtonBox::AcceptRole);
    botones->addButton("Cancelar", QDialogButtonBox::RejectRole);
    QObject::connect(botones, &QDialogButtonBox::rejected, &dialogo, &QDialog::reject);
    QObject::connect(guardar, &QPushButton::clicked, &dialogo, [&] {
        if (nueva->text().size() < LARGO_MINIMO) {
            error->setText("La nueva tiene que tener al menos 4 caracteres.");
        } else if (nueva->text() != repetida->text()) {
            error->setText("Las dos nuevas no son iguales.");
        } else {
            dialogo.accept();
        }
    });
    layout->addWidget(botones);
    if (dialogo.exec() != QDialog::Accepted) {
        return std::nullopt;
    }
    return std::make_pair(actual->text(), nueva->text());
}
