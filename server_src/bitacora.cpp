#include "bitacora.h"

#include <ctime>
#include <iostream>
#include <mutex>

namespace bitacora {

void anotar(const std::string& mensaje) {
    static std::mutex mutex;

    std::time_t ahora = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &ahora);
#else
    localtime_r(&ahora, &local);
#endif
    char hora[16];
    std::strftime(hora, sizeof(hora), "%d/%m %H:%M:%S", &local);

    std::lock_guard<std::mutex> lock(mutex);
    std::cout << "[" << hora << "] " << mensaje << std::endl;
}

}  // namespace bitacora
