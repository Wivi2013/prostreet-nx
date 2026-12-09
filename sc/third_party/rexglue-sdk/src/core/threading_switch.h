 































#pragma once

#if defined(__SWITCH__)

 








#include <pthread.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

 
typedef uint32_t RexSwitchHandle;
#define REX_SWITCH_INVALID_HANDLE ((RexSwitchHandle)0)

 

 



#define CPU_SETSIZE 64

typedef struct {
    uint64_t bits;
} cpu_set_t;

static inline void CPU_ZERO(cpu_set_t* s) { s->bits = 0; }
static inline void CPU_SET(int cpu, cpu_set_t* s) {
    if (cpu >= 0 && cpu < CPU_SETSIZE) s->bits |= (uint64_t)1 << cpu;
}
static inline void CPU_CLR(int cpu, cpu_set_t* s) {
    if (cpu >= 0 && cpu < CPU_SETSIZE) s->bits &= ~((uint64_t)1 << cpu);
}
static inline int CPU_ISSET(int cpu, const cpu_set_t* s) {
    return (cpu >= 0 && cpu < CPU_SETSIZE) && ((s->bits >> cpu) & 1);
}
static inline int CPU_COUNT(const cpu_set_t* s) {
    return __builtin_popcountll(s->bits);
}

 

#ifndef SA_RESTART
#define SA_RESTART 0
#endif

 



#ifndef PTHREAD_MUTEX_STALLED
#define PTHREAD_MUTEX_STALLED 0
#endif
#ifndef PTHREAD_MUTEX_ROBUST
#define PTHREAD_MUTEX_ROBUST 1
#endif

int pthread_mutexattr_setrobust(pthread_mutexattr_t* attr, int robustness);
int pthread_mutexattr_getrobust(const pthread_mutexattr_t* attr, int* robustness);
int pthread_attr_setschedpolicy(pthread_attr_t* attr, int policy);
 



int pthread_mutex_consistent(pthread_mutex_t* mutex);

 

int pthread_getaffinity_np(pthread_t thread, size_t size, cpu_set_t* set);
int pthread_setaffinity_np(pthread_t thread, size_t size, const cpu_set_t* set);
int pthread_getschedparam(pthread_t thread, int* policy, struct sched_param* param);
int pthread_setschedparam(pthread_t thread, int policy, const struct sched_param* param);

 

 
void RexSwitchRegisterCurrentThread(void);
 
void RexSwitchUnregisterCurrentThread(void);
 
RexSwitchHandle RexSwitchHandleFor(pthread_t thread);

 

int RexSwitchPauseThread(pthread_t thread);
int RexSwitchResumeThread(pthread_t thread);

 










#define REX_SWITCH_PRIO_AUDIO   0x2B   
#define REX_SWITCH_PRIO_PRESENT 0x2C   
#define REX_SWITCH_PRIO_GUEST   0x3B   


 
uint32_t RexSwitchCurrentThreadId(void);

 
void RexSwitchSetCurrentThreadPriority(int priority);
 
bool RexSwitchSetCurrentThreadPriorityOk(int priority);

 




bool RexSwitchSetCurrentThreadCore(int core);

 




bool RexSwitchPinCurrentThreadToCore(int core);

 
int RexSwitchCurrentCore(void);

#ifdef __cplusplus
}
#endif

#endif   
