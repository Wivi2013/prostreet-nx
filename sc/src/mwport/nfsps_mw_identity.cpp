 



#include "nfsps_mw_identity.h"

#include <atomic>
#include <mutex>
#include <unordered_map>
#include <vector>

#include <rex/logging.h>
#include <xxhash.h>

#include "nfsmw_nativo_shaders.h"

namespace nfsps::mwport {
namespace {

using nfsmw::nativo::EntradaShader;

uint32_t BE(const uint8_t* p) {
  return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}

struct Vertex {   
  const EntradaShader* entry;
  uint32_t bytes, descriptor;   
};
struct Located {   
  const EntradaShader* entry;
  uint32_t bytes;
};
struct Owner {   
  uint32_t object, bytes, descriptor;   
  const EntradaShader* entry;
};
struct Patched {
  const EntradaShader* entry;
  bool ambiguous;
};

constexpr size_t kMaxPatched = 16384;
constexpr size_t kMaxOwners = 4096;

std::mutex g_mutex;
std::atomic<bool> g_active{false};   
std::atomic<uint64_t> g_generation{1};
std::unordered_map<uint32_t, Vertex> g_vertex;     
std::unordered_map<uint64_t, Located> g_located;   
std::unordered_map<uint32_t, Owner> g_owners;      
std::unordered_map<uint64_t, Patched> g_patched;   

std::atomic<uint64_t> g_by_patch{0}, g_by_address{0}, g_ambiguous{0}, g_unknown{0};
uint32_t g_notes = 0;   

uint64_t PatchedKey(uint64_t hash, uint32_t bytes) {
  return hash ^ (uint64_t(bytes) * 0x9E3779B97F4A7C15ull);
}

uint64_t Hash(std::span<const uint32_t> host) {
  return XXH3_64bits(host.data(), host.size() * sizeof(uint32_t));
}

 
bool Physical(uint32_t raw, uint32_t& physical) {
  if (raw < 0x20000000u) {
    physical = raw;
  } else if (raw >= 0xA0000000u && raw < 0xE0000000u) {
    physical = raw & 0x1FFFFFFFu;
  } else if (raw >= 0xE0000000u && raw < 0xFFD00000u) {
    physical = raw - 0xE0000000u + 0x1000u;
  } else {
    return false;
  }
  return true;
}

 
void RememberCode(const uint8_t* base, uint32_t destination, const Owner& owner) {
  if (!owner.bytes || !owner.entry || uint64_t(destination) + owner.bytes > (uint64_t(1) << 32)) {
    return;
  }
  std::vector<uint32_t> host(owner.bytes / 4);
  for (size_t i = 0; i < host.size(); ++i) {
    host[i] = BE(base + destination + i * 4);
  }
  const uint64_t key = PatchedKey(Hash(host), owner.bytes);
  const auto it = g_patched.find(key);
  if (it != g_patched.end()) {
    if (it->second.entry != owner.entry && !it->second.ambiguous) {
      it->second.ambiguous = true;
      g_generation.fetch_add(1, std::memory_order_release);
    }
    return;
  }
  if (g_patched.size() >= kMaxPatched) {
    return;
  }
  g_patched.emplace(key, Patched{owner.entry, false});
  g_generation.fetch_add(1, std::memory_order_release);
}

}   

ShaderCode ReadShaderCode(const uint8_t* base, uint32_t container) {
  ShaderCode code;
  if (!container || container > UINT32_MAX - 36) {
    return code;
  }
  const uint8_t* c = base + container;
  const uint32_t virtual_bytes = BE(c + 4), physical_bytes = BE(c + 8);
  const uint32_t header = BE(c + 24);
  if (virtual_bytes < 36 || virtual_bytes > 65536 || physical_bytes > 65536 || header < 36 ||
      header > virtual_bytes - 8) {
    return code;
  }
  const uint32_t offset = BE(c + header), bytes = BE(c + header + 4);
  if (!bytes || bytes % 12 || offset > physical_bytes || bytes > physical_bytes - offset) {
    return code;
  }
  code.offset = offset;
  code.bytes = bytes;
  code.descriptor = header;
  return code;
}

void RememberShaderAddress(const uint8_t* base, uint32_t object, const ShaderCode& code,
                           const EntradaShader* entry, bool vertex) {
  if (!entry && !g_active.load(std::memory_order_relaxed)) {
    return;   
  }
  g_active.store(true, std::memory_order_relaxed);
  if (!object || object > UINT32_MAX - 0x24) {
    return;
  }
   
  const uint32_t raw = BE(base + object + (vertex ? 0x20 : 0x18));
  uint32_t physical = 0;
  const bool located = entry && code.bytes && raw && Physical(raw, physical) &&
                       uint64_t(physical) + code.offset + code.bytes <= 0x20000000ull;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (vertex) {
     
    if (entry && code.bytes) {
      g_vertex.insert_or_assign(object, Vertex{entry, code.bytes, code.descriptor});
    } else {
      g_vertex.erase(object);
    }
  }
  if (located) {
    g_located.insert_or_assign((uint64_t(physical + code.offset) << 1) | (vertex ? 0u : 1u),
                               Located{entry, code.bytes});
  }
  g_generation.fetch_add(1, std::memory_order_release);
}

void RememberPatchedVertex(const uint8_t* base, uint32_t object, uint32_t destination, uint32_t variant) {
  if (!g_active.load(std::memory_order_relaxed) || !destination) {
    return;
  }
  std::lock_guard<std::mutex> lock(g_mutex);
   
  Owner owner{object, 0, 0, nullptr};
  const auto vs = g_vertex.find(object);
   

  if (variant == 0 && vs != g_vertex.end() && uint64_t(object) + 0x368 + vs->second.descriptor <= UINT32_MAX) {
    owner = Owner{object, vs->second.bytes, object + 0x368 + vs->second.descriptor, vs->second.entry};
  }
  const auto it = g_owners.find(destination);
  if (it != g_owners.end()) {
    it->second = owner;
  } else if (g_owners.size() < kMaxOwners) {
    g_owners.emplace(destination, owner);
  }
  RememberCode(base, destination, owner);
}

void RefreshPatchedVertex(const uint8_t* base, uint32_t destination, uint32_t descriptor) {
  if (!g_active.load(std::memory_order_relaxed)) {
    return;
  }
  std::lock_guard<std::mutex> lock(g_mutex);
  const auto it = g_owners.find(destination);
  if (it == g_owners.end()) {
    return;
  }
  Owner& owner = it->second;
  if (!owner.bytes || owner.descriptor != descriptor) {
    owner.bytes = 0;
    return;
  }
  const auto vs = g_vertex.find(owner.object);
  if (vs == g_vertex.end() || vs->second.entry != owner.entry) {   
    owner.bytes = 0;
    return;
  }
  RememberCode(base, destination, owner);
}

const EntradaShader* IdentidadProStreet(uint32_t tipo, uint32_t fisica, std::span<const uint32_t> host) {
  if (tipo > 1 || host.empty() || !g_active.load(std::memory_order_relaxed)) {
    return nullptr;
  }
  const uint32_t bytes = uint32_t(host.size() * sizeof(uint32_t));
  std::lock_guard<std::mutex> lock(g_mutex);
  if (tipo == 0) {
    const auto it = g_patched.find(PatchedKey(Hash(host), bytes));
    if (it != g_patched.end()) {
      if (it->second.ambiguous) {
        g_ambiguous.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
      }
      g_by_patch.fetch_add(1, std::memory_order_relaxed);
      return it->second.entry;
    }
  }
  if (fisica) {
    const auto it = g_located.find((uint64_t(fisica) << 1) | tipo);
    if (it != g_located.end() && it->second.bytes == bytes) {
      g_by_address.fetch_add(1, std::memory_order_relaxed);
      if (g_notes < 8) {
        ++g_notes;
        REXLOG_INFO("[nativo] C5a ProStreet: {} en {:08X} ({} palabras) identificado por su direccion: n{} (el "
                    "contenido no coincide con el contenedor)",
                    tipo == 0 ? "VS" : "PS", fisica, host.size(), it->second.entry->numero);
      }
      return it->second.entry;
    }
  }
  g_unknown.fetch_add(1, std::memory_order_relaxed);
  return nullptr;
}

uint64_t GeneracionIdentidadProStreet() {
  return g_generation.load(std::memory_order_acquire);
}

void InformeIdentidadProStreet() {
  size_t vertex, located, owners, patched;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    vertex = g_vertex.size();
    located = g_located.size();
    owners = g_owners.size();
    patched = g_patched.size();
  }
  REXLOG_INFO("[nativo] C5a ProStreet identidad: por parcheador {} por direccion {} ambiguas {} desconocidas {}; "
              "tablas: VS {} direcciones {} destinos {} codigos parcheados {}",
              g_by_patch.load(std::memory_order_relaxed), g_by_address.load(std::memory_order_relaxed),
              g_ambiguous.load(std::memory_order_relaxed), g_unknown.load(std::memory_order_relaxed), vertex, located,
              owners, patched);
}

}   
