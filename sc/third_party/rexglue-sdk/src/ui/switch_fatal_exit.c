 

#include <stdatomic.h>
#include <stdlib.h>
#include <switch.h>

extern u32 __nx_applet_exit_mode;
NX_NORETURN void __libnx_exit(int rc);
void RexSwitchCrashLog(const char* reason, const ThreadExceptionDump* ctx, u64 stack, u64 pc);
void RexSwitchRelojesAlFallar(void);

NX_NORETURN void RexSwitchFatalExit(const char* reason, const ThreadExceptionDump* ctx,
                                  u64 stack, u64 pc) {
    static atomic_flag exiting = ATOMIC_FLAG_INIT;
    if (!atomic_flag_test_and_set_explicit(&exiting, memory_order_acq_rel)) {
         

        RexSwitchCrashLog(reason, ctx, stack, pc);
        RexSwitchRelojesAlFallar();

         



        Service* self = appletGetServiceSession_SelfController();
        if (self && serviceIsActive(self) && R_SUCCEEDED(serviceDispatch(self, 0))) {
            for (;;) svcSleepThread(1000000000);
        }

         


        __nx_applet_exit_mode = 1;
        __libnx_exit(EXIT_FAILURE);
    }
    for (;;) svcSleepThread(1000000000);
}

NX_NORETURN void RexSwitchFatalError(const char* reason) {
    RexSwitchFatalExit(reason, NULL, (u64)__builtin_frame_address(0),
                       (u64)__builtin_return_address(0));
}
