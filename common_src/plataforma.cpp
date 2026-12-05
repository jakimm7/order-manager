#include "plataforma.h"

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

namespace plataforma {

void configurarConsola() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    // Sin "edición rápida": con ella, un clic en la ventana la deja seleccionando texto y el
    // programa se FRENA en cuanto quiere escribir algo (hasta que se aprieta una tecla). En el
    // servidor eso demoraba las respuestas a todas las PCs.
    HANDLE entrada = GetStdHandle(STD_INPUT_HANDLE);
    DWORD modo = 0;
    if (entrada != INVALID_HANDLE_VALUE && GetConsoleMode(entrada, &modo)) {
        modo &= ~static_cast<DWORD>(ENABLE_QUICK_EDIT_MODE);
        SetConsoleMode(entrada, modo | ENABLE_EXTENDED_FLAGS);
    }
#endif
}

std::vector<std::string> argumentos(int argc, char* argv[]) {
#ifdef _WIN32
    int cantidad = 0;
    LPWSTR* anchos = CommandLineToArgvW(GetCommandLineW(), &cantidad);
    if (anchos != nullptr) {
        std::vector<std::string> resultado;
        for (int i = 0; i < cantidad; ++i) {
            int largo = WideCharToMultiByte(CP_UTF8, 0, anchos[i], -1, nullptr, 0, nullptr, nullptr);
            std::string utf8(largo > 0 ? largo - 1 : 0, '\0');
            if (largo > 1) {
                WideCharToMultiByte(CP_UTF8, 0, anchos[i], -1, &utf8[0], largo, nullptr, nullptr);
            }
            resultado.push_back(utf8);
        }
        LocalFree(anchos);
        return resultado;
    }
#endif
    return std::vector<std::string>(argv, argv + argc);
}

}  // namespace plataforma
