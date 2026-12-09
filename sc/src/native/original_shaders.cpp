#include "original_shaders.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <mutex>
#include <xxhash.h>
extern "C" void* RexGmShadowFor(uint64_t address);

namespace nfsps::native {
namespace {
constexpr size_t kLimit = 4 * 1024 * 1024;
 

constexpr size_t kCount = 4096;
struct Entry { OriginalShader original; uint32_t object, raw; uint64_t hash; };
std::mutex mutex;
std::vector<Entry> entries;
size_t stored_bytes = 0;
std::atomic<uint32_t> calls[2]{}, rejected{0};
std::atomic<bool> track_patched{false};
std::atomic<uint64_t> generation{0};
struct Owner { uint32_t destination, bytes, variant, object, descriptor; uint64_t container_hash; };
struct Patched { uint64_t hash; uint32_t bytes; PatchedShaderIdentity identity; bool ambiguous; };
std::vector<Owner> owners;
std::vector<Patched> patched;
uint32_t BE(const uint8_t* p) {
  return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}
bool Read(uint8_t* base, uint32_t guest, void* output, size_t size) {
  if (!guest || uint64_t(guest) + size > 0x100000000ull) return false;
  auto* dest = static_cast<uint8_t*>(output);
  while (size) {
    const uint64_t address = reinterpret_cast<uint64_t>(base) + guest;
    const void* shadow = RexGmShadowFor(address);
    if (!shadow) return false;
    const size_t part = std::min(size, size_t(4096 - (address & 4095)));
    std::memcpy(dest, shadow, part);
    dest += part; guest += uint32_t(part); size -= part;
  }
  return true;
}
}

void EnablePatchedShaderTracking(bool enabled) { track_patched.store(enabled); }
uint64_t ShaderTablesGeneration() { return generation.load(std::memory_order_acquire); }
bool PatchedShaderTrackingEnabled() { return track_patched.load(); }

namespace {
void RememberCode(uint8_t* base, const Owner& owner) {
  std::vector<uint8_t> code(owner.bytes);
  if (!Read(base, owner.destination, code.data(), code.size())) return;
  const auto hash = XXH3_64bits(code.data(), code.size());
  for (auto& item : patched) {
    if (item.hash != hash || item.bytes != owner.bytes) continue;
    if ((item.identity.container_hash != owner.container_hash ||
         item.identity.variant != owner.variant) && !item.ambiguous) {
      item.ambiguous = true;
      generation.fetch_add(1, std::memory_order_release);
    }
    return;
  }
   
  if (patched.size() == 16384) return;
  patched.push_back({hash, owner.bytes, {owner.container_hash, owner.variant}, false});
  generation.fetch_add(1, std::memory_order_release);
}
}

void RememberPatchedVertexShader(uint8_t* base, uint32_t object,
                                uint32_t destination, uint32_t variant) {
  if (!track_patched.load() || !destination) return;
  std::lock_guard lock(mutex);
  auto existing = std::find_if(owners.begin(), owners.end(), [&](const auto& item) {
    return item.destination == destination;
  });
   

  if(existing!=owners.end())existing->bytes=0;
  if(variant>1)return;
  auto it = std::find_if(entries.begin(), entries.end(), [&](const auto& entry) {
    return entry.object == object && entry.original.stage == 0;
  });
  if (it == entries.end()) return;
  const auto& original = it->original;
  const uint32_t desc = BE(original.bytes.data() + 24 + variant * 8);
  if (desc < 36 || desc > original.metadata || original.metadata - desc < 24) return;
  const uint32_t offset = BE(original.bytes.data() + desc);
  const uint32_t bytes = BE(original.bytes.data() + desc + 4);
  if (!bytes || bytes % 12 || bytes > 65536 || offset > original.microcode ||
      bytes > original.microcode - offset || uint64_t(destination) + bytes > 0x100000000ull) return;
  const uint64_t descriptor=uint64_t(object)+0x368+desc;
  if(descriptor>UINT32_MAX)return;
  Owner owner{destination, bytes, variant, object, uint32_t(descriptor), it->hash};
  if (existing != owners.end()) *existing = owner;
  else if (owners.size() < 4096) owners.push_back(owner);
  RememberCode(base, owner);
}

void RefreshPatchedVertexShader(uint8_t* base, uint32_t destination,uint32_t descriptor) {
  if (!track_patched.load()) return;
  std::lock_guard lock(mutex);
  for (auto& owner : owners) {
    if(owner.destination!=destination)continue;
    if(!owner.bytes||owner.descriptor!=descriptor){owner.bytes=0;return;}
    auto entry=std::find_if(entries.begin(),entries.end(),[&](const auto& item){
      return item.object==owner.object&&item.original.stage==0;
    });
    if(entry==entries.end()||entry->hash!=owner.container_hash){owner.bytes=0;return;}
    RememberCode(base,owner);return;
  }
}

bool FindPatchedVertexShader(uint64_t program_hash, uint32_t program_bytes,
                            PatchedShaderIdentity& identity) {
  std::lock_guard lock(mutex);
  for (const auto& item : patched) {
    if (item.hash == program_hash && item.bytes == program_bytes) {
      if (item.ambiguous) return false;
      identity = item.identity; return true;
    }
  }
  return false;
}

bool FindOriginalProgram(uint32_t stage,uint32_t physical_address,uint64_t program_hash,
                         uint32_t program_bytes,PatchedShaderIdentity& identity) {
  std::lock_guard lock(mutex);
  bool found=false;PatchedShaderIdentity result{};
  for(const auto& entry:entries) {
    if(entry.original.stage!=stage)continue;
    uint32_t raw=entry.raw;
    if(raw<0x20000000){}  
    else if(raw>=0xA0000000&&raw<0xE0000000)raw&=0x1FFFFFFF;
    else if(raw>=0xE0000000&&raw<0xFFD00000)raw=raw-0xE0000000+0x1000;
    else continue;
    const auto& original=entry.original;
    const uint32_t desc=BE(original.bytes.data()+24);
    if(desc<36||desc>original.metadata||original.metadata-desc<24)continue;
    const uint32_t offset=BE(original.bytes.data()+desc),bytes=BE(original.bytes.data()+desc+4);
    if(bytes!=program_bytes||offset>original.microcode||bytes>original.microcode-offset||
        uint64_t(raw)+offset!=physical_address)continue;
    if(XXH3_64bits(original.bytes.data()+original.metadata+offset,bytes)!=program_hash)continue;
    if(found&&result.container_hash!=entry.hash)return false;
    found=true;result={entry.hash,0};
  }
  if(found)identity=result;return found;
}

OriginalShader PrepareOriginalShader(uint8_t* base, uint32_t guest, uint32_t stage) {
  if (stage > 1) return {};
  ++calls[stage];
  {
    std::lock_guard lock(mutex);
    if (entries.size() >= kCount || stored_bytes >= kLimit) { ++rejected; return {}; }
  }
  std::array<uint8_t, 12> header;
  if (!Read(base, guest, header.data(), header.size())) { ++rejected; return {}; }
  const uint32_t tag = BE(header.data());
  const uint32_t metadata = BE(header.data() + 4), microcode = BE(header.data() + 8);
  const uint64_t total = uint64_t(metadata) + microcode;
   


  if ((tag & ~0x21u) != 0x102A1100 || (tag & 1) != (stage == 0 ? 1u : 0u) ||
      metadata < 36 || !microcode || total > 65536 || total < metadata ||
      uint64_t(guest) + total > 0x100000000ull) { ++rejected; return {}; }
  OriginalShader result{stage, guest, metadata, microcode, std::vector<uint8_t>(size_t(total))};
  if (!Read(base, guest, result.bytes.data(), size_t(total))) { ++rejected; return {}; }
  return result;
}

void RememberOriginalShader(uint8_t* base, uint32_t object, OriginalShader candidate) {
  if (candidate.bytes.empty()) return;
   

  std::array<uint8_t, 4> pointer;
  const uint32_t member = candidate.stage == 0 ? 0x20 : 0x18;
  if (!object || object > UINT32_MAX - member ||
      !Read(base, object + member, pointer.data(), pointer.size())) { ++rejected; return; }
  const uint32_t raw = BE(pointer.data());
  if (!raw || uint64_t(raw) + candidate.microcode > 0x100000000ull) { ++rejected; return; }
  const uint64_t hash = XXH3_64bits(candidate.bytes.data(), candidate.bytes.size());
  std::lock_guard lock(mutex);
  for (auto& entry : entries) {
    if (entry.object == object && entry.original.stage == candidate.stage) {
      if (candidate.bytes.size() > kLimit - (stored_bytes - entry.original.bytes.size())) {
        ++rejected; return;
      }
      stored_bytes = stored_bytes - entry.original.bytes.size() + candidate.bytes.size();
      entry = {std::move(candidate), object, raw, hash};
      generation.fetch_add(1, std::memory_order_release);
      return;
    }
  }
  if (entries.size() >= kCount || candidate.bytes.size() > kLimit - stored_bytes) {
    ++rejected; return;
  }
  stored_bytes += candidate.bytes.size();
  entries.push_back({std::move(candidate), object, raw, hash});
  generation.fetch_add(1, std::memory_order_release);
}

void AppendOriginalShaders(CaptureStream& stream) {
  std::lock_guard lock(mutex);
  if (rejected || entries.empty()) stream.Mark(MissingIdentity);
  const uint32_t stats[] = {calls[0].load(), calls[1].load(), rejected.load(),
                           uint32_t(entries.size()), uint32_t(stored_bytes)};
  stream.Words(Event::IdentityStats, stats);
  for (const auto& entry : entries) {
    const auto& original = entry.original;
    const uint32_t meta[] = {original.stage, entry.object, original.guest, entry.raw,
        original.metadata, original.microcode, uint32_t(entry.hash), uint32_t(entry.hash >> 32)};
    stream.Record(Event::OriginalShader,
        {reinterpret_cast<const uint8_t*>(meta), sizeof(meta)}, original.bytes);
  }
}
}
