 







#include <rex/platform.h>

#if REX_PLATFORM_SWITCH

#include "threading_switch.h"

 





#include <switch.h>

#include <errno.h>
#include <sched.h>

#include <mutex>
#include <unordered_map>

namespace {

 









struct Registro {
  std::mutex m;
  std::unordered_map<uintptr_t, RexSwitchHandle> mapa;
};

Registro& registro() {
  static Registro r;
  return r;
}

}   

extern "C" {

void RexSwitchRegisterCurrentThread(void) {
  auto& r = registro();
  std::lock_guard<std::mutex> lock(r.m);
  r.mapa[reinterpret_cast<uintptr_t>(pthread_self())] = threadGetCurHandle();
}

void RexSwitchUnregisterCurrentThread(void) {
  auto& r = registro();
  std::lock_guard<std::mutex> lock(r.m);
  r.mapa.erase(reinterpret_cast<uintptr_t>(pthread_self()));
}

RexSwitchHandle RexSwitchHandleFor(pthread_t thread) {
  if (pthread_equal(thread, pthread_self()))
    return threadGetCurHandle();

  auto& r = registro();
  std::lock_guard<std::mutex> lock(r.m);
  auto it = r.mapa.find(reinterpret_cast<uintptr_t>(thread));
  return it == r.mapa.end() ? REX_SWITCH_INVALID_HANDLE : it->second;
}

 

int pthread_getaffinity_np(pthread_t thread, size_t size, cpu_set_t* set) {
  if (set == nullptr || size < sizeof(cpu_set_t))
    return EINVAL;

  RexSwitchHandle h = RexSwitchHandleFor(thread);
  if (h == REX_SWITCH_INVALID_HANDLE)
    return ESRCH;

  s32 preferido = 0;
  u64 mascara = 0;
  if (R_FAILED(svcGetThreadCoreMask(&preferido, &mascara, h)))
    return EINVAL;

  set->bits = mascara;
  return 0;
}

int pthread_setaffinity_np(pthread_t thread, size_t size, const cpu_set_t* set) {
  if (set == nullptr || size < sizeof(cpu_set_t))
    return EINVAL;

  RexSwitchHandle h = RexSwitchHandleFor(thread);
  if (h == REX_SWITCH_INVALID_HANDLE)
    return ESRCH;

   




  s32 preferido = -1;
  for (int i = 0; i < 4; i++) {
    if (set->bits & (1ull << i)) { preferido = i; break; }
  }
  if (preferido < 0)
    return EINVAL;   

   



  const u32 mascara = static_cast<u32>(set->bits & 0xF);

  if (R_FAILED(svcSetThreadCoreMask(h, preferido, mascara)))
    return EPERM;
  return 0;
}

 










int pthread_getschedparam(pthread_t thread, int* policy, struct sched_param* param) {
  RexSwitchHandle h = RexSwitchHandleFor(thread);
  if (h == REX_SWITCH_INVALID_HANDLE)
    return ESRCH;

  s32 prio = 0;
  if (R_FAILED(svcGetThreadPriority(&prio, h)))
    return EINVAL;

  if (policy) *policy = SCHED_FIFO;
  if (param) param->sched_priority = prio;
  return 0;
}

int pthread_setschedparam(pthread_t thread, int policy, const struct sched_param* param) {
  (void)policy;
  if (param == nullptr)
    return EINVAL;

  RexSwitchHandle h = RexSwitchHandleFor(thread);
  if (h == REX_SWITCH_INVALID_HANDLE)
    return ESRCH;

  if (R_FAILED(svcSetThreadPriority(h, static_cast<u32>(param->sched_priority))))
    return EPERM;
  return 0;
}

int pthread_attr_setschedpolicy(pthread_attr_t* attr, int policy) {
  (void)attr;
  (void)policy;
   
  return 0;
}

 

int pthread_mutexattr_setrobust(pthread_mutexattr_t* attr, int robustness) {
  (void)attr;
   




  if (robustness != PTHREAD_MUTEX_STALLED && robustness != PTHREAD_MUTEX_ROBUST)
    return EINVAL;
  return 0;
}

int pthread_mutex_consistent(pthread_mutex_t* mutex) {
  (void)mutex;
  return 0;
}

int pthread_mutexattr_getrobust(const pthread_mutexattr_t* attr, int* robustness) {
  (void)attr;
  if (robustness) *robustness = PTHREAD_MUTEX_STALLED;
  return 0;
}

 













int RexSwitchPauseThread(pthread_t thread) {
  RexSwitchHandle h = RexSwitchHandleFor(thread);
  if (h == REX_SWITCH_INVALID_HANDLE)
    return ESRCH;
  if (pthread_equal(thread, pthread_self()))
    return EDEADLK;   
  return R_SUCCEEDED(svcSetThreadActivity(h, ThreadActivity_Paused)) ? 0 : EPERM;
}

int RexSwitchResumeThread(pthread_t thread) {
  RexSwitchHandle h = RexSwitchHandleFor(thread);
  if (h == REX_SWITCH_INVALID_HANDLE)
    return ESRCH;
  return R_SUCCEEDED(svcSetThreadActivity(h, ThreadActivity_Runnable)) ? 0 : EPERM;
}

 

uint32_t RexSwitchCurrentThreadId(void) {
   
  return static_cast<uint32_t>(threadGetCurHandle());
}

 









bool RexSwitchSetCurrentThreadPriorityOk(int priority) {
  Thread* yo = threadGetSelf();
  Handle h = (yo != nullptr) ? yo->handle : CUR_THREAD_HANDLE;
  if (R_SUCCEEDED(svcSetThreadPriority(h, static_cast<u32>(priority)))) {
    return true;
  }
  if (h != CUR_THREAD_HANDLE) {
    return R_SUCCEEDED(svcSetThreadPriority(CUR_THREAD_HANDLE, static_cast<u32>(priority)));
  }
  return false;
}

void RexSwitchSetCurrentThreadPriority(int priority) {
  (void)RexSwitchSetCurrentThreadPriorityOk(priority);
}

 















bool RexSwitchSetCurrentThreadCore(int core) {
  Thread* yo = threadGetSelf();
  Handle h = (yo != nullptr) ? yo->handle : CUR_THREAD_HANDLE;
  s32 preferido = 0;
  u64 mascara = 0;
  if (R_FAILED(svcGetThreadCoreMask(&preferido, &mascara, h))) {
    if (h == CUR_THREAD_HANDLE ||
        R_FAILED(svcGetThreadCoreMask(&preferido, &mascara, CUR_THREAD_HANDLE))) {
      return false;
    }
    h = CUR_THREAD_HANDLE;
  }
  if (core >= 0 && (mascara & (u64(1) << core)) == 0) {
    return false;   
  }
  return R_SUCCEEDED(svcSetThreadCoreMask(h, core, mascara));
}

 









bool RexSwitchPinCurrentThreadToCore(int core) {
  if (core < 0) {
    return false;
  }
  Thread* yo = threadGetSelf();
  Handle h = (yo != nullptr) ? yo->handle : CUR_THREAD_HANDLE;
  s32 preferido = 0;
  u64 mascara = 0;
  if (R_FAILED(svcGetThreadCoreMask(&preferido, &mascara, h))) {
    if (h == CUR_THREAD_HANDLE ||
        R_FAILED(svcGetThreadCoreMask(&preferido, &mascara, CUR_THREAD_HANDLE))) {
      return false;
    }
    h = CUR_THREAD_HANDLE;
  }
  const u64 solo_ese = u64(1) << core;
  if ((mascara & solo_ese) == 0) {
    return false;   
  }
  return R_SUCCEEDED(svcSetThreadCoreMask(h, core, solo_ese));
}

 




int RexSwitchCurrentCore(void) { return int(svcGetCurrentProcessorNumber()); }

}   

#endif   
