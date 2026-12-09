/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2013 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 *
 * @modified    Tom Clay, 2026 - Adapted for ReXGlue runtime
 */

#include <rex/filesystem/devices/host_path_entry.h>
#include <rex/filesystem/devices/host_path_file.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <unordered_map>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>

 








REXCVAR_DEFINE_INT32(nfsmw_io_ventana_kb, 256, "Filesystem",
                     "Lectura anticipada por fichero, en KB (0 = apagada). Solo datos de solo lectura.");

 

REXCVAR_DEFINE_INT32(nfsmw_io_ventanas_max, 16, "Filesystem",
                     "Maximo de ficheros con lectura anticipada a la vez.");

 





















REXCVAR_DEFINE_INT32(nfsmw_io_trozo_mb, 4, "Filesystem",
                     "Parte las lecturas directas grandes en trozos de estos MB (0 = de una sola vez).");

 








































REXCVAR_DEFINE_INT32(nfsmw_io_cache_mb, 0, "Filesystem",
                     "Cache en RAM de lo ya leido del disco, en MB (0 = apagada). Solo datos de solo "
                     "lectura. El juego relee cada vuelta lo mismo.");

 






































 















REXCVAR_DEFINE_INT32(nfsmw_io_rangos_mb, 64, "Filesystem",
                     "Cache de lecturas por rango exacto, tope total en MB (0 = apagada). 64 = la huella "
                     "medida de una carrera (56,6 MB) sin expulsiones; mas no compra nada.");

 
REXCVAR_DEFINE_INT32(nfsmw_io_rangos_min_kb, 256, "Filesystem",
                     "Solo se cachean las lecturas de estos KB o mas. 256 = el punto donde la simulacion "
                     "deja de ganar (con 128 suben las expulsiones y bajan los aciertos).");

 
REXCVAR_DEFINE_INT32(nfsmw_io_rangos_min_mb, 0, "Filesystem",
                     "OBSOLETO (build 131): usar nfsmw_io_rangos_min_kb. Si es > 0 manda sobre el de KB.");

 
REXCVAR_DEFINE_INT32(nfsmw_io_rangos_max_mb, 12, "Filesystem",
                     "Ninguna entrada de la cache de rangos pasa de estos MB.");

namespace rex::filesystem {

namespace {
std::atomic<uint64_t> g_aciertos{0};
std::atomic<uint64_t> g_rellenos{0};
std::atomic<uint64_t> g_directas{0};
std::atomic<uint64_t> g_bytes_ram{0};
std::atomic<int64_t> g_ventanas_vivas{0};

 
constexpr size_t kPeticionMaxFraccion = 4;   

 
constexpr size_t kBloqueCache = 256 * 1024;

struct BloqueCache {
  std::vector<uint8_t> datos;   
  uint64_t uso = 0;             
};

std::mutex g_cache_mutex;
std::unordered_map<uint64_t, BloqueCache> g_cache;    
std::map<uint64_t, uint64_t> g_cache_lru;             
std::unordered_map<std::string, uint32_t> g_cache_ids;   
uint64_t g_cache_bytes = 0;
uint64_t g_cache_uso = 0;
uint64_t g_cache_aciertos = 0;
uint64_t g_cache_fallos = 0;
uint64_t g_cache_bytes_servidos = 0;
uint64_t g_cache_bytes_disco = 0;
uint64_t g_cache_expulsados = 0;
uint64_t g_cache_informe = 0;
bool g_cache_sin_memoria = false;   

 

uint32_t IdDeRuta(const std::string& ruta) {
  std::lock_guard lock(g_cache_mutex);
  const auto [it, nuevo] = g_cache_ids.try_emplace(ruta, uint32_t(g_cache_ids.size() + 1));
  return it->second;
}

 
void TocarBloque(uint64_t clave, BloqueCache& bloque) {
  if (bloque.uso) {
    g_cache_lru.erase(bloque.uso);
  }
  bloque.uso = ++g_cache_uso;
  g_cache_lru[bloque.uso] = clave;
}

 
void PodarCache(size_t limite) {
  while (g_cache_bytes > limite && !g_cache_lru.empty()) {
    const auto viejo = g_cache_lru.begin();
    const auto it = g_cache.find(viejo->second);
    if (it != g_cache.end()) {
      g_cache_bytes -= it->second.datos.size();
      g_cache.erase(it);
      ++g_cache_expulsados;
    }
    g_cache_lru.erase(viejo);
  }
}

 




bool LeerConCache(FileHandle* fh, uint32_t id, std::span<uint8_t> buffer, size_t byte_offset,
                  size_t* out_bytes_read) {
  const size_t limite = static_cast<size_t>(REXCVAR_GET(nfsmw_io_cache_mb)) * 1024u * 1024u;
  const size_t pedido = buffer.size();
  if (!limite || !pedido || !id || g_cache_sin_memoria) {
    return false;
  }
  const uint64_t primero = byte_offset / kBloqueCache;
  const uint64_t ultimo = (byte_offset + pedido - 1) / kBloqueCache;
   
  if ((ultimo - primero + 1) * kBloqueCache > limite / 2) {
    return false;
  }

  std::lock_guard lock(g_cache_mutex);
  size_t copiados = 0;
  for (uint64_t b = primero; b <= ultimo; ++b) {
    const uint64_t clave = (static_cast<uint64_t>(id) << 32) | b;
    auto it = g_cache.find(clave);
    if (it == g_cache.end()) {
       
      uint64_t fin = b;
      while (fin < ultimo && !g_cache.count((static_cast<uint64_t>(id) << 32) | (fin + 1))) {
        ++fin;
      }
      const size_t tramo = static_cast<size_t>(fin - b + 1) * kBloqueCache;
      size_t leidos = 0;
       



      try {
        std::vector<uint8_t> tmp(tramo);
         




        const int32_t trozo_mb = REXCVAR_GET(nfsmw_io_trozo_mb);
        const size_t trozo = trozo_mb > 0 ? static_cast<size_t>(trozo_mb) * 1024u * 1024u : tramo;
        while (leidos < tramo) {
          size_t n = 0;
          const size_t pide = std::min(trozo, tramo - leidos);
          if (!fh->Read(b * kBloqueCache + leidos, tmp.data() + leidos, pide, &n)) {
            if (leidos == 0) {
              return false;   
            }
            break;
          }
          if (n == 0) {
            break;   
          }
          leidos += n;
        }
        ++g_cache_fallos;
        g_cache_bytes_disco += leidos;
        for (uint64_t k = b; k <= fin; ++k) {
          const size_t desde = static_cast<size_t>(k - b) * kBloqueCache;
          if (desde >= leidos) {
            break;   
          }
          const size_t n = std::min(kBloqueCache, leidos - desde);
          const uint64_t ck = (static_cast<uint64_t>(id) << 32) | k;
          BloqueCache& nuevo = g_cache[ck];
          nuevo.datos.assign(tmp.begin() + desde, tmp.begin() + desde + n);
          g_cache_bytes += n;
          TocarBloque(ck, nuevo);
        }
      } catch (const std::bad_alloc&) {
        const uint64_t tenia = g_cache_bytes >> 20;
        g_cache_sin_memoria = true;
        g_cache.clear();
        g_cache_lru.clear();
        g_cache_bytes = 0;
        REXLOG_WARN("[io] cache en RAM: sin memoria, se apaga (iba por {} MB). El juego sigue leyendo "
                    "del disco como antes",
                    tenia);
        return false;
      }
      PodarCache(limite);
      it = g_cache.find(clave);   
      if (it == g_cache.end()) {
        break;   
      }
    } else {
      ++g_cache_aciertos;
      TocarBloque(clave, it->second);
    }
    const size_t dentro = byte_offset + copiados - static_cast<size_t>(b * kBloqueCache);
    if (dentro >= it->second.datos.size()) {
      break;   
    }
    const size_t n = std::min(it->second.datos.size() - dentro, pedido - copiados);
    std::memcpy(buffer.data() + copiados, it->second.datos.data() + dentro, n);
    copiados += n;
    if (it->second.datos.size() < kBloqueCache) {
      break;   
    }
  }
  g_cache_bytes_servidos += copiados;
  *out_bytes_read = copiados;

  const uint64_t vueltas = g_cache_aciertos + g_cache_fallos;
  if (vueltas >= g_cache_informe + 200) {
    g_cache_informe = vueltas;
    REXLOG_INFO("[io] cache en RAM: {} bloques ({} MB de {}), {} servidas de RAM y {} del disco "
                "({:.1f} % de aciertos); {:.1f} MB entregados, {:.1f} leidos de la SD, {} bloques "
                "expulsados",
                g_cache.size(), g_cache_bytes >> 20, REXCVAR_GET(nfsmw_io_cache_mb), g_cache_aciertos,
                g_cache_fallos, vueltas ? 100.0 * double(g_cache_aciertos) / double(vueltas) : 0.0,
                double(g_cache_bytes_servidos) / 1048576.0, double(g_cache_bytes_disco) / 1048576.0,
                g_cache_expulsados);
  }
  return true;
}

 










struct EntradaRango {
  uint32_t id = 0;                
  uint64_t desplazamiento = 0;    
  uint32_t pedido = 0;            


  std::shared_ptr<const std::vector<uint8_t>> datos;
  uint64_t uso = 0;               
};

std::mutex g_rangos_mutex;
std::vector<EntradaRango> g_rangos;
uint64_t g_rangos_uso = 0;
uint64_t g_rangos_bytes = 0;
bool g_rangos_sin_memoria = false;   

 
std::atomic<uint64_t> g_rangos_aciertos{0};
std::atomic<uint64_t> g_rangos_fallos{0};
std::atomic<uint64_t> g_rangos_bytes_ram{0};
std::atomic<uint64_t> g_rangos_bytes_disco{0};
std::atomic<uint64_t> g_rangos_expulsiones{0};
std::atomic<uint64_t> g_rangos_entradas{0};
std::atomic<uint64_t> g_rangos_bytes_vivos{0};
 

std::atomic<uint64_t> g_rangos_bajo_suelo{0};      
std::atomic<uint64_t> g_rangos_sobre_techo{0};     
std::atomic<uint64_t> g_rangos_secuenciales{0};    
std::atomic<uint64_t> g_rangos_secuenciales_mb{0};

 
std::unordered_map<uint32_t, uint64_t> g_rangos_ultimo_fin;

int64_t SueloBytes() {
  const int64_t viejo_mb = REXCVAR_GET(nfsmw_io_rangos_min_mb);
  if (viejo_mb > 0) {
    return viejo_mb * 1024 * 1024;   
  }
  return int64_t(REXCVAR_GET(nfsmw_io_rangos_min_kb)) * 1024;
}

 

bool RangoElegible(size_t pedido) {
  const int64_t tope = int64_t(REXCVAR_GET(nfsmw_io_rangos_mb)) * 1024 * 1024;
  if (tope <= 0) {
    return false;
  }
  const int64_t techo = int64_t(REXCVAR_GET(nfsmw_io_rangos_max_mb)) * 1024 * 1024;
  if (int64_t(pedido) < SueloBytes()) {
    g_rangos_bajo_suelo.fetch_add(1, std::memory_order_relaxed);
    return false;
  }
  if (int64_t(pedido) > techo || int64_t(pedido) > tope) {
    g_rangos_sobre_techo.fetch_add(1, std::memory_order_relaxed);
    return false;
  }
  return true;
}

 









constexpr uint64_t kBarridoMinimo = uint64_t(4) << 20;

bool EsBarridoYAnotar(uint32_t id, uint64_t desplazamiento, uint32_t pedido) {
   
  auto it = g_rangos_ultimo_fin.find(id);
  const bool seguida = it != g_rangos_ultimo_fin.end() && it->second == desplazamiento;
  g_rangos_ultimo_fin[id] = desplazamiento + pedido;
  return seguida && pedido >= kBarridoMinimo;
}

 






std::shared_ptr<const std::vector<uint8_t>> BuscarRango(uint32_t id, uint64_t desplazamiento,
                                                        uint32_t pedido) {
  std::lock_guard lock(g_rangos_mutex);
  for (auto& e : g_rangos) {
    if (e.id == id && e.desplazamiento == desplazamiento && e.pedido == pedido) {
      e.uso = ++g_rangos_uso;
      return e.datos;
    }
  }
  return nullptr;
}

 






void GuardarRango(uint32_t id, uint64_t desplazamiento, uint32_t pedido, const uint8_t* datos,
                  size_t bytes) {
  if (!bytes) {
    return;
  }
  {
    std::lock_guard lock(g_rangos_mutex);
    if (g_rangos_sin_memoria) {
      return;
    }
     
    if (EsBarridoYAnotar(id, desplazamiento, pedido)) {
      g_rangos_secuenciales.fetch_add(1, std::memory_order_relaxed);
      g_rangos_secuenciales_mb.fetch_add(bytes, std::memory_order_relaxed);
      return;
    }
  }

  std::shared_ptr<std::vector<uint8_t>> copia;
  try {
    copia = std::make_shared<std::vector<uint8_t>>(datos, datos + bytes);
  } catch (const std::bad_alloc&) {
     

    uint64_t tenia = 0;
    {
      std::lock_guard lock(g_rangos_mutex);
      tenia = g_rangos_bytes >> 20;
      g_rangos_sin_memoria = true;
      g_rangos.clear();
      g_rangos_bytes = 0;
    }
    g_rangos_entradas.store(0, std::memory_order_relaxed);
    g_rangos_bytes_vivos.store(0, std::memory_order_relaxed);
    REXLOG_WARN("[io] rangos-cache: sin memoria, se apaga (iba por {} MB). El juego sigue leyendo "
                "del disco como antes",
                tenia);
    return;
  }

  const size_t tope = size_t(REXCVAR_GET(nfsmw_io_rangos_mb)) * 1024u * 1024u;
  std::lock_guard lock(g_rangos_mutex);
  for (const auto& e : g_rangos) {
    if (e.id == id && e.desplazamiento == desplazamiento && e.pedido == pedido) {
      return;   
    }
  }
  EntradaRango& nueva = g_rangos.emplace_back();
  nueva.id = id;
  nueva.desplazamiento = desplazamiento;
  nueva.pedido = pedido;
  nueva.datos = std::move(copia);
  nueva.uso = ++g_rangos_uso;
  g_rangos_bytes += bytes;

   

  while (g_rangos_bytes > tope && g_rangos.size() > 1) {
    size_t viejo = 0;
    for (size_t i = 1; i < g_rangos.size(); ++i) {
      if (g_rangos[i].uso < g_rangos[viejo].uso) {
        viejo = i;
      }
    }
    g_rangos_bytes -= g_rangos[viejo].datos->size();
    g_rangos.erase(g_rangos.begin() + static_cast<ptrdiff_t>(viejo));
    g_rangos_expulsiones.fetch_add(1, std::memory_order_relaxed);
  }
  g_rangos_entradas.store(g_rangos.size(), std::memory_order_relaxed);
  g_rangos_bytes_vivos.store(g_rangos_bytes, std::memory_order_relaxed);
}
}   

EstadisticasRangos LeerEstadisticasRangos() {
  EstadisticasRangos e;
  e.aciertos = g_rangos_aciertos.load(std::memory_order_relaxed);
  e.fallos = g_rangos_fallos.load(std::memory_order_relaxed);
  e.bytes_ram = g_rangos_bytes_ram.load(std::memory_order_relaxed);
  e.bytes_disco = g_rangos_bytes_disco.load(std::memory_order_relaxed);
  e.entradas = g_rangos_entradas.load(std::memory_order_relaxed);
  e.bytes_vivos = g_rangos_bytes_vivos.load(std::memory_order_relaxed);
  e.expulsiones = g_rangos_expulsiones.load(std::memory_order_relaxed);
  e.bajo_suelo = g_rangos_bajo_suelo.load(std::memory_order_relaxed);
  e.sobre_techo = g_rangos_sobre_techo.load(std::memory_order_relaxed);
  e.secuenciales = g_rangos_secuenciales.load(std::memory_order_relaxed);
  e.secuenciales_bytes = g_rangos_secuenciales_mb.load(std::memory_order_relaxed);
  e.suelo_kb = uint64_t(SueloBytes() / 1024);
  const int32_t tope = REXCVAR_GET(nfsmw_io_rangos_mb);
  e.tope_mb = tope > 0 ? uint64_t(tope) : 0;
  {
    std::lock_guard lock(g_rangos_mutex);
    e.sin_memoria = g_rangos_sin_memoria;
  }
  return e;
}

EstadisticasVentana LeerEstadisticasVentana() {
  EstadisticasVentana e;
  e.aciertos = g_aciertos.load(std::memory_order_relaxed);
  e.rellenos = g_rellenos.load(std::memory_order_relaxed);
  e.directas = g_directas.load(std::memory_order_relaxed);
  e.bytes_ram = g_bytes_ram.load(std::memory_order_relaxed);
  int64_t vivas = g_ventanas_vivas.load(std::memory_order_relaxed);
  e.ventanas_vivas = vivas > 0 ? static_cast<uint64_t>(vivas) : 0;
  return e;
}

HostPathFile::HostPathFile(uint32_t file_access, HostPathEntry* entry,
                           std::unique_ptr<rex::filesystem::FileHandle> file_handle)
    : File(file_access, entry), file_handle_(std::move(file_handle)) {
   

  const int32_t kb = REXCVAR_GET(nfsmw_io_ventana_kb);
  const bool quiere_escribir =
      (file_access & (FileAccess::kGenericWrite | FileAccess::kFileWriteData |
                      FileAccess::kFileAppendData | FileAccess::kGenericAll)) != 0;
   








  if (file_handle_ && entry && entry->is_read_only() && !quiere_escribir &&
      (REXCVAR_GET(nfsmw_io_cache_mb) > 0 || REXCVAR_GET(nfsmw_io_rangos_mb) > 0)) {
    cache_id_ = IdDeRuta(entry->path());
  }
  if (file_handle_ && kb > 0 && entry && entry->is_read_only() && !quiere_escribir) {
    const int64_t max = REXCVAR_GET(nfsmw_io_ventanas_max);
    if (g_ventanas_vivas.fetch_add(1, std::memory_order_relaxed) < max) {
      ventana_tam_ = static_cast<size_t>(kb) * 1024u;
      ventana_activa_ = true;
      ventana_contada_ = true;
    } else {
      g_ventanas_vivas.fetch_sub(1, std::memory_order_relaxed);
    }
  }
}

HostPathFile::~HostPathFile() {
  if (ventana_contada_) {
    g_ventanas_vivas.fetch_sub(1, std::memory_order_relaxed);
  }
}

void HostPathFile::Destroy() {
  delete this;
}

 


X_STATUS HostPathFile::Flush() {
  if (!file_handle_) {
    return X_STATUS_SUCCESS;
  }
  file_handle_->Flush();
  return X_STATUS_SUCCESS;
}

bool HostPathFile::RellenarVentana(size_t byte_offset, size_t pedido, std::span<uint8_t> buffer,
                                   size_t* out_bytes_read, X_STATUS* out_status) {
  if (ventana_.size() != ventana_tam_) {
    ventana_.resize(ventana_tam_);
  }

  size_t leidos = 0;
  ++ventana_rellenos_;
  g_rellenos.fetch_add(1, std::memory_order_relaxed);
  if (!file_handle_->Read(byte_offset, ventana_.data(), ventana_tam_, &leidos)) {
     
    ventana_bytes_ = 0;
    ventana_activa_ = false;
    ventana_.clear();
    ventana_.shrink_to_fit();
    return false;
  }

   

  ventana_inicio_ = byte_offset;
  ventana_bytes_ = leidos;

  if (leidos < pedido) {
     






    if (++ventana_cortas_ >= 4) {
      ventana_activa_ = false;
      ventana_bytes_ = 0;
      ventana_.clear();
      ventana_.shrink_to_fit();
    }
    return false;
  }
  ventana_cortas_ = 0;

  std::memcpy(buffer.data(), ventana_.data(), pedido);
  *out_bytes_read = pedido;
  *out_status = X_STATUS_SUCCESS;
  g_bytes_ram.fetch_add(pedido, std::memory_order_relaxed);
  return true;
}

 





X_STATUS HostPathFile::LeerDirecta(std::span<uint8_t> buffer, size_t byte_offset,
                                   size_t* out_bytes_read) {
  const size_t pedido = buffer.size();
  const int32_t trozo_mb = REXCVAR_GET(nfsmw_io_trozo_mb);
  const size_t trozo = trozo_mb > 0 ? static_cast<size_t>(trozo_mb) * 1024u * 1024u : 0;

  if (!trozo || pedido <= trozo) {
    if (file_handle_->Read(byte_offset, buffer.data(), pedido, out_bytes_read)) {
      return X_STATUS_SUCCESS;
    }
    *out_bytes_read = 0;
    return X_STATUS_END_OF_FILE;
  }

  size_t total = 0;
  while (total < pedido) {
    const size_t n = std::min(trozo, pedido - total);
    size_t leidos = 0;
    if (!file_handle_->Read(byte_offset + total, buffer.data() + total, n, &leidos)) {
       
      if (total == 0) {
        *out_bytes_read = 0;
        return X_STATUS_END_OF_FILE;
      }
      break;
    }
    if (leidos == 0) {
       

      break;
    }
    total += leidos;
  }

  *out_bytes_read = total;
  return X_STATUS_SUCCESS;
}

X_STATUS HostPathFile::ReadSync(std::span<uint8_t> buffer, size_t byte_offset,
                                size_t* out_bytes_read) {
   
  if (!file_handle_) {
    return X_STATUS_FILE_IS_A_DIRECTORY;
  }
  if (!(file_access_ & (FileAccess::kGenericRead | FileAccess::kFileReadData))) {
    return X_STATUS_ACCESS_DENIED;
  }

  const size_t pedido = buffer.size();
  if (ventana_activa_ && pedido && pedido <= ventana_tam_ / kPeticionMaxFraccion) {
     
    if (ventana_bytes_ && byte_offset >= ventana_inicio_ &&
        byte_offset + pedido <= ventana_inicio_ + ventana_bytes_) {
      std::memcpy(buffer.data(), ventana_.data() + (byte_offset - ventana_inicio_), pedido);
      *out_bytes_read = pedido;
      ++ventana_aciertos_;
      g_aciertos.fetch_add(1, std::memory_order_relaxed);
      g_bytes_ram.fetch_add(pedido, std::memory_order_relaxed);
      return X_STATUS_SUCCESS;
    }

    X_STATUS estado = X_STATUS_SUCCESS;
    const bool servida = RellenarVentana(byte_offset, pedido, buffer, out_bytes_read, &estado);

     





    if (ventana_activa_ && ventana_rellenos_ >= 8 && ventana_aciertos_ < ventana_rellenos_) {
      ventana_activa_ = false;
      ventana_bytes_ = 0;
      ventana_.clear();
      ventana_.shrink_to_fit();
    }

    if (servida) {
      return estado;
    }
     
  }

   






  const bool rango_elegible = cache_id_ && RangoElegible(pedido);
  if (rango_elegible) {
     

    if (auto datos = BuscarRango(cache_id_, byte_offset, uint32_t(pedido))) {
      const size_t n = std::min(datos->size(), pedido);
      std::memcpy(buffer.data(), datos->data(), n);
      *out_bytes_read = n;
      g_rangos_aciertos.fetch_add(1, std::memory_order_relaxed);
      g_rangos_bytes_ram.fetch_add(n, std::memory_order_relaxed);
      return X_STATUS_SUCCESS;
    }
  }

   

  if (cache_id_ && pedido) {
    size_t leidos = 0;
    if (LeerConCache(file_handle_.get(), cache_id_, buffer, byte_offset, &leidos)) {
      *out_bytes_read = leidos;
      return X_STATUS_SUCCESS;
    }
  }

  g_directas.fetch_add(1, std::memory_order_relaxed);
  const X_STATUS estado = LeerDirecta(buffer, byte_offset, out_bytes_read);

   




  if (rango_elegible && estado == X_STATUS_SUCCESS && *out_bytes_read) {
    g_rangos_fallos.fetch_add(1, std::memory_order_relaxed);
    g_rangos_bytes_disco.fetch_add(*out_bytes_read, std::memory_order_relaxed);
    GuardarRango(cache_id_, byte_offset, uint32_t(pedido), buffer.data(), *out_bytes_read);
  }
  return estado;
}

X_STATUS HostPathFile::WriteSync(std::span<const uint8_t> buffer, size_t byte_offset,
                                 size_t* out_bytes_written) {
  if (!file_handle_) {
    return X_STATUS_FILE_IS_A_DIRECTORY;
  }
  if (!(file_access_ &
        (FileAccess::kGenericWrite | FileAccess::kFileWriteData | FileAccess::kFileAppendData))) {
    return X_STATUS_ACCESS_DENIED;
  }

   

  ventana_activa_ = false;
  ventana_bytes_ = 0;

  if (file_handle_->Write(byte_offset, buffer.data(), buffer.size(), out_bytes_written)) {
    return X_STATUS_SUCCESS;
  } else {
    return X_STATUS_END_OF_FILE;
  }
}

X_STATUS HostPathFile::SetLength(size_t length) {
  if (!file_handle_) {
    return X_STATUS_FILE_IS_A_DIRECTORY;
  }
  if (!(file_access_ & (FileAccess::kGenericWrite | FileAccess::kFileWriteData))) {
    return X_STATUS_ACCESS_DENIED;
  }

  ventana_activa_ = false;
  ventana_bytes_ = 0;

  if (file_handle_->SetLength(length)) {
    return X_STATUS_SUCCESS;
  } else {
    return X_STATUS_END_OF_FILE;
  }
}

}   
