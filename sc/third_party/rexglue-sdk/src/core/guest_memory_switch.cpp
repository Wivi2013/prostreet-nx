 

#if defined(__SWITCH__)

#include "guest_memory_switch.h"

#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <switch.h>

#include <algorithm>
#include <map>
#include <set>
#include <atomic>
#include <mutex>
#include <vector>

namespace {

constexpr size_t kPageSize  = 0x1000;
 



constexpr size_t kBlockSize = 0x200000;
constexpr size_t kPhysicalStart = 0x100000000ull;
constexpr size_t kPhysicalEnd = 0x120000000ull;
constexpr size_t kPhysicalChunk = 0x400000;

constexpr size_t AlignDown(size_t v, size_t a) { return v & ~(a - 1); }
constexpr size_t AlignUp(size_t v, size_t a) { return (v + a - 1) & ~(a - 1); }

 
struct Chunk {
    size_t offset;       
    size_t length;
    void*  backing;      
    void*  shadow;       
};

 
struct View {
    uint8_t* base;
    size_t   offset;
    size_t   length;
};

 
struct Tramo {
    size_t   win_off;
    uint8_t* src;
    size_t   len;
};

 










std::atomic<size_t> g_size_rapido{0};

 





std::atomic<uint8_t*> g_base_rapido{nullptr};

struct State {
     















    std::mutex mutex;
    uint8_t* base = nullptr;
    size_t   size = 0;
    VirtmemReservation* reservation = nullptr;

    std::vector<View> views;
     
    std::map<size_t, Chunk> chunks;
     





    std::map<size_t, RexGmAccess> protection;
     





    std::set<std::pair<size_t, size_t>> view_mapped;

    size_t   committed = 0;
    size_t   mapped = 0;
    uint32_t last_result = 0;
};

State& S() {
    static State s;
    return s;
}

Handle Proc() { return envGetOwnProcessHandle(); }

 

void* FindAlignedAddress(size_t size, size_t alignment, bool code) {
    const size_t search_size = size + alignment - kPageSize;
    void* raw = code ? virtmemFindCodeMemory(search_size, kPageSize)
                     : virtmemFindAslr(search_size, kPageSize);
    return raw ? reinterpret_cast<void*>(AlignUp(reinterpret_cast<size_t>(raw), alignment))
               : nullptr;
}

bool MappingFailure(State& s, const char* stage, uint32_t result, size_t offset, size_t length) {
    s.last_result = result;
    u64 handle = 0;
    s64 used = -1, limit = -1;
    if (R_SUCCEEDED(svcGetInfo(&handle, InfoType_ResourceLimit, CUR_PROCESS_HANDLE, 0))) {
        svcGetResourceLimitCurrentValue(&used, static_cast<Handle>(handle), LimitableResource_Memory);
        svcGetResourceLimitLimitValue(&limit, static_cast<Handle>(handle), LimitableResource_Memory);
        svcCloseHandle(static_cast<Handle>(handle));
    }
    fprintf(stderr, "[guest-memory] stage=%s result=0x%08x offset=0x%zx size=0x%zx "
                    "backing=%zu mapped=%zu chunks=%zu view_chunks=%zu resource_used=%lld resource_limit=%lld\n",
            stage, result, offset, length, s.committed, s.mapped, s.chunks.size(),
            s.view_mapped.size(), static_cast<long long>(used), static_cast<long long>(limit));
    return false;
}

bool Intersect(size_t a, size_t al, size_t b, size_t bl, size_t* lo, size_t* hi) {
    const size_t l = a > b ? a : b;
    const size_t ea = a + al, eb = b + bl;
    const size_t h = ea < eb ? ea : eb;
    if (l >= h) return false;
    *lo = l;
    *hi = h;
    return true;
}

 
Chunk* ChunkAt(State& s, size_t offset) {
    auto it = s.chunks.upper_bound(offset);
    if (it == s.chunks.begin()) return nullptr;
    --it;
    Chunk& c = it->second;
    return (offset >= c.offset && offset < c.offset + c.length) ? &c : nullptr;
}

 
const View* ViewFor(State& s, uint64_t addr) {
    for (const View& v : s.views) {
        const uint64_t lo = reinterpret_cast<uint64_t>(v.base);
        if (addr >= lo && addr < lo + v.length) return &v;
    }
    return nullptr;
}

RexGmAccess AccessOf(State& s, size_t page_off) {
    auto it = s.protection.find(page_off);
    return it == s.protection.end() ? REX_GM_WRITE : it->second;
}

 
bool IsCommittedWindowAddress(State& s, uint64_t addr) {
    const View* v = ViewFor(s, addr);
    if (!v) return false;
    const size_t off = v->offset + static_cast<size_t>(addr - reinterpret_cast<uint64_t>(v->base));
    return ChunkAt(s, off) != nullptr;
}

 








 





















enum class SoloLectura { kSinProbar, kSi, kNo };
SoloLectura g_solo_lectura = SoloLectura::kSinProbar;

 
bool ProtegerConPermisos(uint8_t* pagina, bool solo_lectura) {
    if (g_solo_lectura == SoloLectura::kNo) return false;

    const Result rc = svcSetProcessMemoryPermission(
        Proc(), reinterpret_cast<u64>(pagina), kPageSize, solo_lectura ? Perm_R : Perm_Rw);
    if (R_FAILED(rc)) {
        if (g_solo_lectura == SoloLectura::kSinProbar) {
            g_solo_lectura = SoloLectura::kNo;   
        }
        return false;
    }
    g_solo_lectura = SoloLectura::kSi;
    return true;
}
void UnmapWindowRange(State& s, size_t win_off, uint8_t* src, size_t len) {
    if (g_solo_lectura == SoloLectura::kSi) {
         
        if (R_SUCCEEDED(svcUnmapProcessMemory(s.base + win_off, Proc(),
                                              reinterpret_cast<u64>(src), len))) {
            s.mapped -= len;
        }
        return;
    }
    const size_t end = win_off + len;
    size_t cur = win_off;
    auto it = s.protection.lower_bound(cur);
    while (cur < end) {
        if (it != s.protection.end() && it->first == cur) {
            cur += kPageSize;
            ++it;
            continue;
        }
        const size_t stop = (it != s.protection.end() && it->first < end) ? it->first : end;
        if (R_SUCCEEDED(svcUnmapProcessMemory(s.base + cur, Proc(),
                                              reinterpret_cast<u64>(src + (cur - win_off)),
                                              stop - cur))) {
            s.mapped -= stop - cur;
        }
        cur = stop;
    }
}

 




bool MapWindowRangeSoloLectura(State& s, size_t win_off, uint8_t* src, size_t len) {
    const Result rc =
        svcMapProcessMemory(s.base + win_off, Proc(), reinterpret_cast<u64>(src), len);
    if (R_FAILED(rc)) {
        return MappingFailure(s, "view-map-readonly", rc, win_off, len);
    }
    s.mapped += len;
    for (auto it = s.protection.lower_bound(win_off);
         it != s.protection.end() && it->first < win_off + len; ++it) {
        ProtegerConPermisos(s.base + it->first, true);
    }
    return true;
}

 




bool MapWindowRange(State& s, size_t win_off, uint8_t* src, size_t len) {
    if (g_solo_lectura == SoloLectura::kSi) {
        return MapWindowRangeSoloLectura(s, win_off, src, len);
    }
    const size_t end = win_off + len;
    size_t cur = win_off;
    auto it = s.protection.lower_bound(cur);
    while (cur < end) {
        if (it != s.protection.end() && it->first == cur) {
            cur += kPageSize;
            ++it;
            continue;
        }
        const size_t stop = (it != s.protection.end() && it->first < end) ? it->first : end;
        const Result rc = svcMapProcessMemory(s.base + cur, Proc(),
                                              reinterpret_cast<u64>(src + (cur - win_off)),
                                              stop - cur);
        if (R_FAILED(rc)) {
            MappingFailure(s, "view-map", rc, cur, stop - cur);
             



            UnmapWindowRange(s, win_off, src, cur - win_off);
            return false;
        }
        s.mapped += stop - cur;
        cur = stop;
    }
    return true;
}

 









bool ViewIndexFor(State& s, uint64_t addr, size_t* out) {
    for (size_t i = 0; i < s.views.size(); i++) {
        const uint64_t lo = reinterpret_cast<uint64_t>(s.views[i].base);
        if (addr >= lo && addr < lo + s.views[i].length) { *out = i; return true; }
    }
    return false;
}

 
bool MapChunkIntoView(State& s, size_t view_index, const Chunk& c) {
    const View& v = s.views[view_index];
    size_t lo, hi;
    if (!Intersect(c.offset, c.length, v.offset, v.length, &lo, &hi)) return false;
    const size_t win_off = static_cast<size_t>(v.base - s.base) + (lo - v.offset);
    uint8_t* src = static_cast<uint8_t*>(c.shadow) + (lo - c.offset);
    if (!MapWindowRange(s, win_off, src, hi - lo)) return false;
    s.view_mapped.insert({view_index, c.offset});
    return true;
}

void UnmapChunkFromViews(State& s, const Chunk& c) {
    for (size_t i = 0; i < s.views.size(); i++) {
        auto it = s.view_mapped.find({i, c.offset});
        if (it == s.view_mapped.end()) continue;   
        const View& v = s.views[i];
        size_t lo, hi;
        if (!Intersect(c.offset, c.length, v.offset, v.length, &lo, &hi)) continue;
        const size_t win_off = static_cast<size_t>(v.base - s.base) + (lo - v.offset);
        uint8_t* src = static_cast<uint8_t*>(c.shadow) + (lo - c.offset);
        UnmapWindowRange(s, win_off, src, hi - lo);
        s.view_mapped.erase(it);
    }
}

void ReleaseChunk(const Chunk& c) {
    svcUnmapProcessCodeMemory(Proc(), reinterpret_cast<u64>(c.shadow),
                              reinterpret_cast<u64>(c.backing), c.length);
    free(c.backing);
}

}   

extern "C" {

uint8_t* RexGmInit(size_t size) {
    State& s = S();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (s.base) return s.base;

    virtmemLock();
    s.base = static_cast<uint8_t*>(FindAlignedAddress(size, kBlockSize, false));
    if (s.base) s.reservation = virtmemAddReservation(s.base, size);
    virtmemUnlock();

    if (!s.base || !s.reservation) {
        s.base = nullptr;
        return nullptr;
    }
    s.size = size;
    g_size_rapido.store(size, std::memory_order_release);
    g_base_rapido.store(s.base, std::memory_order_release);
    return s.base;
}

void RexGmShutdown(void) {
    State& s = S();
    std::lock_guard<std::mutex> lock(s.mutex);

    for (auto& kv : s.chunks) {
        UnmapChunkFromViews(s, kv.second);
        ReleaseChunk(kv.second);
    }
    s.chunks.clear();
    s.views.clear();
    s.protection.clear();
    s.committed = 0;
    s.mapped = 0;

    if (s.reservation) {
        virtmemLock();
        virtmemRemoveReservation(s.reservation);
        virtmemUnlock();
        s.reservation = nullptr;
    }
    s.base = nullptr;
    s.size = 0;
     



    g_base_rapido.store(nullptr, std::memory_order_release);
    g_size_rapido.store(0, std::memory_order_release);
}

uint8_t* RexGmBase(void) { return g_base_rapido.load(std::memory_order_acquire); }

size_t RexGmSize(void) { return g_size_rapido.load(std::memory_order_acquire); }

bool RexGmWindowToOffset(uint64_t window_address, size_t* offset_out) {
    State& s = S();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!s.base) return false;
    const View* v = ViewFor(s, window_address);
    if (!v) return false;
    if (offset_out) {
        *offset_out =
            v->offset + static_cast<size_t>(window_address - reinterpret_cast<uint64_t>(v->base));
    }
    return true;
}

size_t RexGmCommittedBytes(void) {
    State& s = S();
    std::lock_guard<std::mutex> lock(s.mutex);
    return s.committed;
}

size_t RexGmMappedBytes(void) {
    State& s = S();
    std::lock_guard<std::mutex> lock(s.mutex);
    return s.mapped;
}

int RexGmModoProteccion(void) {
    switch (g_solo_lectura) {
        case SoloLectura::kSi: return 1;
        case SoloLectura::kNo: return 2;
        default: return 0;
    }
}

uint32_t RexGmLastResult(void) {
    State& s = S();
    std::lock_guard<std::mutex> lock(s.mutex);
    return s.last_result;
}

bool RexGmAddView(uint8_t* base, size_t offset, size_t length) {
    State& s = S();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!s.base) return false;
    if (base < s.base || static_cast<size_t>(base - s.base) + length > s.size)
        return false;   

    const View v{base, offset, length};

     



    s.views.push_back(v);
    return true;
}

bool RexGmCommit(size_t offset, size_t length, RexGmAccess access) {
     









    (void)access;
    if (length == 0) return true;

    State& s = S();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!s.base) return false;

    size_t begin = AlignDown(offset, kPageSize);
    size_t end   = AlignUp(offset + length, kPageSize);
    const bool physical = begin >= kPhysicalStart && end <= kPhysicalEnd;
    if (physical) {
         



        begin = AlignDown(begin, kPhysicalChunk);
        end = AlignUp(end, kPhysicalChunk);
    }

    size_t cur = begin;
    while (cur < end) {
        if (Chunk* existente = ChunkAt(s, cur)) {
            cur = existente->offset + existente->length;
            continue;
        }

         
        size_t hueco_fin = end;
        if (physical && cur + kPhysicalChunk < hueco_fin)
            hueco_fin = cur + kPhysicalChunk;
        auto sig = s.chunks.upper_bound(cur);
        if (sig != s.chunks.end() && sig->second.offset < hueco_fin)
            hueco_fin = sig->second.offset;

        const size_t tam = hueco_fin - cur;
        const size_t align = (tam >= kBlockSize && (cur & (kBlockSize - 1)) == 0)
                                 ? kBlockSize : kPageSize;

        void* backing = memalign(align, tam);
        if (!backing) {
            return MappingFailure(s, "backing-allocate", REX_GM_ERR_NOMEM, cur, tam);
        }
        memset(backing, 0, tam);

        virtmemLock();
        void* shadow = FindAlignedAddress(tam, align, true);
        Result rc = shadow ? svcMapProcessCodeMemory(Proc(), reinterpret_cast<u64>(shadow),
                                                     reinterpret_cast<u64>(backing), tam)
                           : 0;
        virtmemUnlock();

        if (!shadow) {
            free(backing);
            return MappingFailure(s, "shadow-address", REX_GM_ERR_NOCODEVA, cur, tam);
        }
        if (R_FAILED(rc)) {
            free(backing);
            return MappingFailure(s, "shadow-map", rc, cur, tam);
        }

         
        rc = svcSetProcessMemoryPermission(Proc(), reinterpret_cast<u64>(shadow), tam, Perm_Rw);
        if (R_FAILED(rc)) {
            svcUnmapProcessCodeMemory(Proc(), reinterpret_cast<u64>(shadow),
                                      reinterpret_cast<u64>(backing), tam);
            free(backing);
            return MappingFailure(s, "shadow-permission", rc, cur, tam);
        }

         




        const Chunk c{cur, tam, backing, shadow};
        s.chunks[cur] = c;
        s.committed += tam;

        cur = hueco_fin;
    }
    return true;
}

bool RexGmFaultIn(uint64_t window_address) {
    State& s = S();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!s.base) return false;

    size_t vi = 0;
    if (!ViewIndexFor(s, window_address, &vi)) return false;

     





    const size_t win_off =
        static_cast<size_t>(window_address - reinterpret_cast<uint64_t>(s.base));
    if (s.protection.find(AlignDown(win_off, kPageSize)) != s.protection.end()) return false;

    const size_t off = s.views[vi].offset +
                       static_cast<size_t>(window_address -
                                           reinterpret_cast<uint64_t>(s.views[vi].base));
    Chunk* c = ChunkAt(s, off);
    if (!c) return false;                                        
    if (s.view_mapped.count({vi, c->offset}) != 0) return false;  
    return MapChunkIntoView(s, vi, *c);
}

bool RexGmDecommit(size_t offset, size_t length) {
    State& s = S();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!s.base) return false;

    const size_t begin = AlignDown(offset, kPageSize);
    const size_t end   = AlignUp(offset + length, kPageSize);

    for (auto it = s.chunks.begin(); it != s.chunks.end();) {
        const Chunk c = it->second;
         




        if (c.offset >= begin && c.offset + c.length <= end) {
            UnmapChunkFromViews(s, c);
            ReleaseChunk(c);
            s.committed -= c.length;
            it = s.chunks.erase(it);
        } else {
            ++it;
        }
    }
    return true;
}

bool RexGmProtect(uint8_t* address, size_t length, RexGmAccess access, RexGmAccess* out_old) {
    State& s = S();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!s.base) return false;

    const uint64_t addr  = reinterpret_cast<uint64_t>(address);
    const uint64_t wbase = reinterpret_cast<uint64_t>(s.base);
    if (addr < wbase || addr + length > wbase + s.size) return false;

    const size_t begin = AlignDown(static_cast<size_t>(addr - wbase), kPageSize);
    const size_t end   = AlignUp(static_cast<size_t>(addr - wbase) + length, kPageSize);

    if (out_old) *out_old = AccessOf(s, begin);

    const bool debe_estar = (access == REX_GM_WRITE);

     





    if (debe_estar) {
        auto it = s.protection.lower_bound(begin);
        if (it == s.protection.end() || it->first >= end) return true;
    }

    for (size_t p = begin; p < end; p += kPageSize) {
        const bool estaba = (AccessOf(s, p) == REX_GM_WRITE);

        if (estaba != debe_estar) {
             



            if (const View* v = ViewFor(s, wbase + p)) {
                const size_t off_mapeo =
                    v->offset + (p - static_cast<size_t>(v->base - s.base));
                size_t vi = 0;
                Chunk* c = ChunkAt(s, off_mapeo);
                 




                const bool en_vista = c != nullptr && ViewIndexFor(s, wbase + p, &vi) &&
                                      s.view_mapped.count({vi, c->offset}) != 0;
                if (en_vista) {
                    const u64 src = reinterpret_cast<u64>(
                        static_cast<uint8_t*>(c->shadow) + (off_mapeo - c->offset));
                     




                    if (!ProtegerConPermisos(s.base + p, estaba)) {
                        const Result rc =
                            estaba ? svcUnmapProcessMemory(s.base + p, Proc(), src, kPageSize)
                                   : svcMapProcessMemory(s.base + p, Proc(), src, kPageSize);
                        if (R_FAILED(rc)) {
                            s.last_result = rc;
                            return false;
                        }
                        if (estaba) s.mapped -= kPageSize;
                        else s.mapped += kPageSize;
                    }
                }
                 



            }
        }

        if (debe_estar) s.protection.erase(p);
        else s.protection[p] = access;
    }
    return true;
}

bool RexGmQueryProtect(uint8_t* address, size_t* length, RexGmAccess* out_access) {
    State& s = S();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!s.base) return false;

    const uint64_t addr  = reinterpret_cast<uint64_t>(address);
    const uint64_t wbase = reinterpret_cast<uint64_t>(s.base);
    if (addr < wbase || addr >= wbase + s.size) return false;

    const size_t begin = AlignDown(static_cast<size_t>(addr - wbase), kPageSize);

     








    if (!IsCommittedWindowAddress(s, wbase + begin)) {
        if (out_access) *out_access = REX_GM_NONE;
        if (length) *length = kPageSize;
        return true;
    }

    const RexGmAccess a = AccessOf(s, begin);
    if (out_access) *out_access = a;

     



    size_t maximo = (length && *length) ? *length : kPageSize;
    if (begin + maximo > s.size) maximo = s.size - begin;

    size_t p = begin;
    const size_t tope = begin + maximo;
    while (p < tope && AccessOf(s, p) == a && IsCommittedWindowAddress(s, wbase + p))
        p += kPageSize;
    if (length) *length = p - begin;
    return true;
}

void* RexGmShadowFor(uint64_t window_address) {
    State& s = S();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!s.base) return nullptr;

    const View* v = ViewFor(s, window_address);
    if (!v) return nullptr;

    const size_t off_mapeo =
        v->offset + static_cast<size_t>(window_address - reinterpret_cast<uint64_t>(v->base));
    Chunk* c = ChunkAt(s, off_mapeo);
    if (!c) return nullptr;

    return static_cast<uint8_t*>(c->shadow) + (off_mapeo - c->offset);
}

 

bool RexGmVisitShadow(uint64_t address, size_t length,
                     void (*visit)(void*, const uint8_t*, size_t), void* context) {
    State& s = S();
    while (length) {
        std::lock_guard<std::mutex> lock(s.mutex);
        if (!s.base) return false;
        const View* view = ViewFor(s, address);
        if (!view) return false;
        const auto view_offset = size_t(address - reinterpret_cast<uint64_t>(view->base));
        const auto offset = view->offset + view_offset;
        const Chunk* chunk = ChunkAt(s, offset);
        if (!chunk) return false;
        const auto chunk_offset = offset - chunk->offset;
        const auto count = std::min({length, view->length - view_offset, chunk->length - chunk_offset});
        visit(context, static_cast<const uint8_t*>(chunk->shadow) + chunk_offset, count);
        address += count;
        length -= count;
    }
    return true;
}

}   

#endif  
