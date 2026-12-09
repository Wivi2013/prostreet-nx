 

#include <stdlib.h>
#include <switch.h>
extern u32 __nx_applet_exit_mode;
NX_NORETURN void __libnx_exit(int rc);
NX_NORETURN void NfspsPipelineProbeExit(void) {
  Service* self=appletGetServiceSession_SelfController();
  if(self && serviceIsActive(self) && R_SUCCEEDED(serviceDispatch(self,0))) {
    for(;;)svcSleepThread(1000000000);
  }
  __nx_applet_exit_mode=1;
  __libnx_exit(EXIT_SUCCESS);
}
