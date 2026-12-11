#pragma once
 








#include <string>

#include <rex/logging.h>

namespace nfsmw::nativo {
inline bool InformeInfoHabilitado() {
  auto* logger = rex::GetLoggerRaw(rex::log::core());
  return logger && logger->should_log(spdlog::level::info);
}

void InformeDiferido(std::string linea);
}   

#define NFSMW_INFORME_DIFERIDO(...)                                       \
  do {                                                                   \
    if (::nfsmw::nativo::InformeInfoHabilitado()) {                        \
      ::nfsmw::nativo::InformeDiferido(fmt::format(__VA_ARGS__));           \
    }                                                                     \
  } while (0)
