#include "nota_pedido.h"

#include <cerrno>
#include <cstring>
#include <fstream>
#include <regex>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "../common_src/archivos.h"
#include "../common_src/importes.h"
#include "../common_src/texto.h"

#define COMANDO_PDF "pdftotext"
#define CODIGO_SALIDA_EXEC_FALLIDO 127

namespace {

// Ej: "0010-00003268" (punto de venta - número).
const std::regex REGEX_NUMERO_NOTA(R"((\d{4}-\d{8}))");

const std::regex REGEX_FECHA(R"(Fecha\s+(\d{1,2}/\d{1,2}/\d{4}))");

// "VENDEDOR:          26" -> "26"
const std::regex REGEX_VENDEDOR(R"(VENDEDOR\s*:?\s*(.*\S))");

// "ORDEN DE COMPRA Nº: 51522" -> "51522"
const std::regex REGEX_ORDEN_COMPRA(R"(ORDEN DE COMPRA\D*(\d[\d\-/]*))");

// "$ 53,616.00" -> "53,616.00"
const std::regex REGEX_IMPORTE(R"(\$\s*(\d[\d.,]*\d|\d))");

// Después de "SUBTOTAL", en cuántas líneas con texto se busca el importe.
constexpr int LINEAS_BUSCANDO_SUBTOTAL = 3;

// Separa columnas de pdftotext -layout. Se exige un hueco amplio para no cortar una razón
// social que venga con espacios dobles ("ACME  SRL").
const std::regex REGEX_SEPARADOR_COLUMNAS(R"(\s{5,})");

std::string primeraColumna(const std::string& linea) {
    std::string recortada = texto::recortar(linea);
    std::smatch separador;
    if (std::regex_search(recortada, separador, REGEX_SEPARADOR_COLUMNAS)) {
        return recortada.substr(0, separador.position(0));
    }
    return recortada;
}

}  // namespace

#ifdef _WIN32

namespace {

std::wstring aUtf16(const std::string& utf8) {
    if (utf8.empty()) {
        return std::wstring();
    }
    int largo = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()),
                                    nullptr, 0);
    std::wstring resultado(largo, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), &resultado[0],
                        largo);
    return resultado;
}

// pdftotext.exe junto al programa si existe (así se distribuye), si no se busca en el PATH.
std::wstring ubicarPdftotext() {
    wchar_t propio[MAX_PATH];
    DWORD largo = GetModuleFileNameW(nullptr, propio, MAX_PATH);
    if (largo > 0 && largo < MAX_PATH) {
        std::wstring carpeta(propio, largo);
        carpeta = carpeta.substr(0, carpeta.find_last_of(L"\\/") + 1);
        std::wstring candidato = carpeta + L"pdftotext.exe";
        if (GetFileAttributesW(candidato.c_str()) != INVALID_FILE_ATTRIBUTES) {
            return candidato;
        }
    }
    return L"pdftotext.exe";
}

// Cierra un HANDLE al salir del bloque.
class Manija {
private:
    HANDLE manija;

public:
    explicit Manija(HANDLE manija = nullptr): manija(manija) {}
    ~Manija() { cerrar(); }
    Manija(const Manija&) = delete;
    Manija& operator=(const Manija&) = delete;
    HANDLE get() const { return manija; }
    HANDLE* direccion() { return &manija; }
    void cerrar() {
        if (manija != nullptr && manija != INVALID_HANDLE_VALUE) {
            CloseHandle(manija);
        }
        manija = nullptr;
    }
};

}  // namespace

std::string convertirPdf(const std::string& ruta) {
    SECURITY_ATTRIBUTES heredable{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    Manija lectura, escritura;
    if (!CreatePipe(lectura.direccion(), escritura.direccion(), &heredable, 0)) {
        throw ErrorNotaPedido("No se pudo crear la tubería para pdftotext.");
    }
    // El extremo de lectura es nuestro: el proceso hijo no lo tiene que heredar.
    SetHandleInformation(lectura.get(), HANDLE_FLAG_INHERIT, 0);
    Manija nulo(CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            &heredable, OPEN_EXISTING, 0, nullptr));

    STARTUPINFOW inicio{};
    inicio.cb = sizeof(inicio);
    inicio.dwFlags = STARTF_USESTDHANDLES;
    inicio.hStdInput = nulo.get();
    inicio.hStdOutput = escritura.get();
    inicio.hStdError = nulo.get();

    // Las rutas de Windows no pueden contener comillas, así que entrecomillarlas alcanza.
    std::wstring comando = L"\"" + ubicarPdftotext() + L"\" -layout -enc UTF-8 \"" +
                           aUtf16(ruta) + L"\" -";
    PROCESS_INFORMATION proceso{};
    BOOL creado = CreateProcessW(nullptr, &comando[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                                 nullptr, nullptr, &inicio, &proceso);
    if (!creado) {
        throw ErrorNotaPedido("No se encontró pdftotext.exe. Tiene que estar en la misma "
                              "carpeta que el programa o en el PATH (ver README).");
    }
    Manija hilo(proceso.hThread), hijo(proceso.hProcess);

    // Sin cerrar nuestra copia del extremo de escritura, ReadFile nunca vería el fin.
    escritura.cerrar();

    std::string salida;
    char buffer[4096];
    DWORD leidos = 0;
    while (ReadFile(lectura.get(), buffer, sizeof(buffer), &leidos, nullptr) && leidos > 0) {
        salida.append(buffer, leidos);
    }

    WaitForSingleObject(hijo.get(), INFINITE);
    DWORD codigo = 1;
    GetExitCodeProcess(hijo.get(), &codigo);
    if (codigo != 0) {
        throw ErrorNotaPedido("pdftotext no pudo leer " + ruta + ".");
    }
    return salida;
}

#else

std::string convertirPdf(const std::string& ruta) {
    int tuberia[2];
    if (pipe(tuberia) == -1) {
        throw ErrorNotaPedido(std::string("pipe falló: ") + std::strerror(errno));
    }

    pid_t pid = fork();
    if (pid == -1) {
        close(tuberia[0]);
        close(tuberia[1]);
        throw ErrorNotaPedido(std::string("fork falló: ") + std::strerror(errno));
    }

    if (pid == 0) {
        // Proceso hijo: la salida estándar va a la tubería. Se usa exec y no system/popen
        // para no pasar la ruta por un shell (espacios, comillas, etc.).
        dup2(tuberia[1], STDOUT_FILENO);
        close(tuberia[0]);
        close(tuberia[1]);
        execlp(COMANDO_PDF, COMANDO_PDF, "-layout", "-enc", "UTF-8", ruta.c_str(), "-",
               static_cast<char*>(nullptr));
        _exit(CODIGO_SALIDA_EXEC_FALLIDO);
    }

    close(tuberia[1]);
    std::string salida;
    char buffer[4096];
    ssize_t leidos;
    while ((leidos = read(tuberia[0], buffer, sizeof(buffer))) > 0) {
        salida.append(buffer, leidos);
    }
    close(tuberia[0]);

    int estado = 0;
    waitpid(pid, &estado, 0);
    if (!WIFEXITED(estado) || WEXITSTATUS(estado) == CODIGO_SALIDA_EXEC_FALLIDO) {
        throw ErrorNotaPedido("No se pudo ejecutar pdftotext. Instalalo con: "
                              "sudo apt install poppler-utils");
    }
    if (WEXITSTATUS(estado) != 0) {
        throw ErrorNotaPedido("pdftotext no pudo leer " + ruta + ".");
    }
    return salida;
}

#endif

namespace {

std::string extraerTexto(const std::string& ruta) {
    std::ifstream archivo(archivos::ruta(ruta), std::ios::binary);
    if (!archivo.is_open()) {
        throw ErrorNotaPedido("No se pudo abrir " + ruta + ".");
    }
    if (archivos::tieneExtension(ruta, ".pdf")) {
        archivo.close();
        return convertirPdf(ruta);
    }
    std::ostringstream contenido;
    contenido << archivo.rdbuf();
    return contenido.str();
}

NotaPedido interpretar(const std::string& contenido) {
    NotaPedido nota;
    std::istringstream lineas(contenido);
    std::string linea;
    bool razonSocialEnProximaLinea = false;
    // El SUBTOTAL viene así (el primer importe después del rótulo es el neto):
    //     SUBTOTAL          21.00                  TOTAL
    //     $ 53,616.00       $ 11,259.36            $ 64,875.36
    int buscandoSubtotal = 0;

    while (std::getline(lineas, linea)) {
        std::smatch m;
        std::string enMayusculas = texto::mayusculas(linea);
        size_t rotulo = enMayusculas.find("SUBTOTAL");
        if (rotulo != std::string::npos) {
            // Si la nota tiene varias hojas, vale el último SUBTOTAL.
            buscandoSubtotal = LINEAS_BUSCANDO_SUBTOTAL;
            std::string resto = linea.substr(rotulo);
            if (std::regex_search(resto, m, REGEX_IMPORTE)) {
                if (auto monto = importes::parsear(m[1])) {
                    nota.montoNeto = *monto;
                    buscandoSubtotal = 0;
                }
            }
            continue;
        }
        if (buscandoSubtotal > 0 && !texto::recortar(linea).empty()) {
            --buscandoSubtotal;
            if (std::regex_search(linea, m, REGEX_IMPORTE)) {
                if (auto monto = importes::parsear(m[1])) {
                    nota.montoNeto = *monto;
                }
                buscandoSubtotal = 0;
            }
            continue;
        }
        if (nota.numeroNP.empty() && std::regex_search(linea, m, REGEX_NUMERO_NOTA)) {
            nota.numeroNP = m[1];
        }
        if (nota.fecha.empty() && std::regex_search(linea, m, REGEX_FECHA)) {
            nota.fecha = m[1];
        }

        // La razón social es la primera línea con texto después de "VENDEDOR".
        if (nota.razonSocial.empty() && linea.find("VENDEDOR") != std::string::npos) {
            if (std::regex_search(linea, m, REGEX_VENDEDOR)) {
                nota.vendedor = texto::normalizar(m[1]);
            }
            razonSocialEnProximaLinea = true;
            continue;
        }
        if (razonSocialEnProximaLinea && !texto::recortar(linea).empty()) {
            nota.razonSocial = texto::normalizar(primeraColumna(linea));
            razonSocialEnProximaLinea = false;
            continue;
        }

        // La orden de compra figura como un ítem más: "ORDEN DE COMPRA Nº: 51522".
        std::string mayusculas = texto::mayusculas(linea);
        if (nota.ordenCompra.empty() && std::regex_search(mayusculas, m, REGEX_ORDEN_COMPRA)) {
            nota.ordenCompra = m[1];
        }
    }
    return nota;
}

}  // namespace

std::string textoDePdf(const std::string& ruta) { return extraerTexto(ruta); }

NotaPedido leerNotaPedido(const std::string& ruta) {
    NotaPedido nota = interpretar(extraerTexto(ruta));
    if (nota.numeroNP.empty() && nota.razonSocial.empty()) {
        throw ErrorNotaPedido("No se encontró el número de NP ni la razón social en " + ruta +
                              ". ¿Es una nota de pedido con el formato esperado?");
    }
    return nota;
}
