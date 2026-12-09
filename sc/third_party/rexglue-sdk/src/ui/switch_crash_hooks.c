 






















#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <switch.h>

 
extern int __system_argc;
extern char** __system_argv;

 
static char g_rex_log_dir[FS_MAX_PATH] = "sdmc:/switch/";

const char* RexSwitchLogDir(void) {
    return g_rex_log_dir;
}

static void RexSwitchInitLogDir(void) {
    if (__system_argc < 1 || !__system_argv || !__system_argv[0]) {
        return;
    }
    const char* nro = __system_argv[0];
    const char* barra = strrchr(nro, '/');
    if (!barra) {
        return;
    }
     
    const char* dispositivo = strchr(nro, ':') ? "" : "sdmc:";
    char dir[FS_MAX_PATH];
    int n = snprintf(dir, sizeof(dir), "%s%.*slogs", dispositivo, (int)(barra - nro + 1), nro);
    if (n <= 0 || (size_t)n + sizeof("/rex/") > sizeof(dir)) {
        return;
    }
    mkdir(dir, 0777);
    strcat(dir, "/rex");
    mkdir(dir, 0777);
    struct stat st;
    if (stat(dir, &st) == 0 && S_ISDIR(st.st_mode)) {
        strcat(dir, "/");
        strcpy(g_rex_log_dir, dir);
    }
}

void RexSwitchCrashLog(const char* reason, const ThreadExceptionDump* ctx, u64 stack, u64 pc);
NX_NORETURN void RexSwitchFatalExit(const char* reason, const ThreadExceptionDump* ctx,
                                  u64 stack, u64 pc);

void abort(void) {
    RexSwitchFatalExit("abort()", NULL, (u64)__builtin_frame_address(0),
                      (u64)__builtin_return_address(0));
}

static void RexSwitchExitHook(void) {
    RexSwitchFatalExit("exit() outside orderly shutdown", NULL, (u64)__builtin_frame_address(0),
                      (u64)__builtin_return_address(0));
}

 




__attribute__((constructor(101)))
static void RexSwitchCrashHooksInit(void) {
    RexSwitchInitLogDir();
    char ruta[FS_MAX_PATH];
    snprintf(ruta, sizeof(ruta), "%srex_stderr.log", g_rex_log_dir);
    if (freopen(ruta, "w", stderr)) {
        setvbuf(stderr, NULL, _IONBF, 0);
    }
    atexit(RexSwitchExitHook);
}
