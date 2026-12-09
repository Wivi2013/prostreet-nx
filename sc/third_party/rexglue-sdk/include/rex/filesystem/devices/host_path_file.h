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

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include <rex/filesystem.h>
#include <rex/filesystem/file.h>

namespace rex::filesystem {

class HostPathEntry;

 







struct EstadisticasVentana {
  uint64_t aciertos = 0;
  uint64_t rellenos = 0;
  uint64_t directas = 0;
  uint64_t bytes_ram = 0;
  uint64_t ventanas_vivas = 0;
};
EstadisticasVentana LeerEstadisticasVentana();

 














struct EstadisticasRangos {
  uint64_t aciertos = 0;
  uint64_t fallos = 0;
  uint64_t bytes_ram = 0;
  uint64_t bytes_disco = 0;
  uint64_t entradas = 0;
  uint64_t bytes_vivos = 0;
  uint64_t expulsiones = 0;
  uint64_t tope_mb = 0;   

  uint64_t bajo_suelo = 0;           
  uint64_t sobre_techo = 0;          
  uint64_t secuenciales = 0;         
  uint64_t secuenciales_bytes = 0;
  uint64_t suelo_kb = 0;
  bool sin_memoria = false;
};
EstadisticasRangos LeerEstadisticasRangos();

class HostPathFile : public File {
 public:
  HostPathFile(uint32_t file_access, HostPathEntry* entry,
               std::unique_ptr<rex::filesystem::FileHandle> file_handle);
  ~HostPathFile() override;

  void Destroy() override;

  X_STATUS ReadSync(std::span<uint8_t> buffer, size_t byte_offset, size_t* out_bytes_read) override;
  X_STATUS WriteSync(std::span<const uint8_t> buffer, size_t byte_offset,
                     size_t* out_bytes_written) override;
  X_STATUS SetLength(size_t length) override;
  X_STATUS Flush() override;

 private:
   


































  bool RellenarVentana(size_t byte_offset, size_t pedido, std::span<uint8_t> buffer,
                       size_t* out_bytes_read, X_STATUS* out_status);

   
  X_STATUS LeerDirecta(std::span<uint8_t> buffer, size_t byte_offset, size_t* out_bytes_read);

  std::unique_ptr<rex::filesystem::FileHandle> file_handle_;

  std::vector<uint8_t> ventana_;
  size_t ventana_inicio_ = 0;
  size_t ventana_bytes_ = 0;
  size_t ventana_tam_ = 0;
  uint32_t ventana_cortas_ = 0;
   
  uint32_t ventana_rellenos_ = 0;
  uint32_t ventana_aciertos_ = 0;
  bool ventana_activa_ = false;
  bool ventana_contada_ = false;
   

  uint32_t cache_id_ = 0;
};

}   
