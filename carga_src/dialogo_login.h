#ifndef DIALOGO_LOGIN_H
#define DIALOGO_LOGIN_H

#include <functional>
#include <optional>

#include <QDialog>
#include <QString>

#include "../common_src/usuarios.h"

class ProtocoloClient;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;

// Usuario que entró al sistema.
struct Sesion {
    QString usuario;
    QString contrasenia;
    Rol rol = Rol::Carga;
};

/*
 * Entrada al sistema: usuario y contraseña, contra el servidor. Si es la contraseña inicial (o
 * se la resetearon), pide elegir una nueva antes de seguir. Recuerda el último usuario de la PC.
 * */
class DialogoLogin: public QDialog {
    Q_OBJECT

public:
    DialogoLogin(const QString& host, const QString& puerto, QWidget* parent = nullptr);

    // Después de aceptado.
    Sesion sesion() const;

    // Entra sin preguntar (para el reinicio automático, que ya tiene usuario y contraseña).
    // Vacío si no se pudo (contraseña cambiada, servidor apagado...).
    static std::optional<Sesion> entrarSinPreguntar(const QString& host, const QString& puerto,
                                                    const QString& usuario,
                                                    const QString& contrasenia);

private:
    QString host, puerto;
    Sesion resultado;

    QStackedWidget* paginas;
    QLineEdit* usuario;
    QLineEdit* contrasenia;
    QLabel* estadoEntrada;
    QPushButton* botonEntrar;

    QLineEdit* nueva;
    QLineEdit* repetida;
    QLabel* estadoCambio;
    QPushButton* botonCambiar;

    void entrar();
    void cambiar();
};

// Cambiar la propia contraseña estando adentro: devuelve {actual, nueva} o vacío si se canceló.
std::optional<std::pair<QString, QString>> pedirCambioContrasenia(QWidget* parent);

// Habla con el servidor en otro hilo (sin trabar la ventana) con un tiempo máximo. Lanza
// std::runtime_error con un mensaje para mostrar si no se pudo.
template <typename T>
T conServidor(const QString& host, const QString& puerto,
              const std::function<T(ProtocoloClient&)>& tarea);

#endif
