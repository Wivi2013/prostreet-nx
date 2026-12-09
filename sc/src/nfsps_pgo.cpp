 











#if defined(NFSPS_PGO_GENERATE) && defined(__SWITCH__)

#include <switch.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <sys/stat.h>

extern "C" {
FILE* __real_fopen(const char* path, const char* mode);
void __gcov_dump(void);
void __gcov_reset(void);

FILE* __wrap_fopen(const char* path, const char* mode) {
  static constexpr char kPrefix[] = NFSPS_PGO_DIR;
  if (path && std::strncmp(path, kPrefix, sizeof(kPrefix) - 1) == 0) {
    const char* rest = path + sizeof(kPrefix) - 1;
    while (*rest == '\\' || *rest == '/') {
      ++rest;
    }
    std::string redirected = "sdmc:/switch/NFSPS/pgo/";
    for (; *rest; ++rest) {
      redirected += (*rest == '\\') ? '/' : *rest;
    }
    return __real_fopen(redirected.c_str(), mode);
  }
  return __real_fopen(path, mode);
}
}

namespace {
Thread g_pgo_thread;

void PgoThread(void*) {
  for (int dump = 1;; ++dump) {
    svcSleepThread(180LL * 1000 * 1000 * 1000);
    mkdir("sdmc:/switch/NFSPS/pgo", 0777);
    const u64 start = armGetSystemTick();
    __gcov_dump();
    __gcov_reset();
    const double ms = double(armTicksToNs(armGetSystemTick() - start)) / 1e6;
    if (FILE* f = __real_fopen("sdmc:/switch/NFSPS/pgo/dumps.txt", "a")) {
      std::fprintf(f, "dump %d: %.0f ms\n", dump, ms);
      std::fclose(f);
    }
  }
}

__attribute__((constructor)) void StartPgo() {
   
  if (R_SUCCEEDED(threadCreate(&g_pgo_thread, PgoThread, nullptr, nullptr, 64 * 1024, 0x3B, -2))) {
    threadStart(&g_pgo_thread);
  }
}
}   

#endif
