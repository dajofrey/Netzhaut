// LICENSE NOTICE ==================================================================================

/**
 * Netzhaut - Web Browser Engine
 * Copyright (C) 2022  Dajo Frey
 * Published under GNU LGPL. See Netzhaut/LICENSE.LGPL file.
 */

// INCLUDES ========================================================================================

#include "nh-core.h"

#include "../nh-core/Loader/Loader.h"
#include "../nh-core/System/Thread.h"
#include "../nh-core/Util/File.h"
#include "../nh-core/Config/Updater.h"
#include "../nh-core/Common/Terminate.h"
#include "../nh-core/Common/Platform.h"

#include <unistd.h>
#include <dlfcn.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(NH_PLATFORM_MACOS)
    #include <mach-o/dyld.h>
#endif

// DATA ============================================================================================

nh_core_Loader *LOADER_P = NULL;
static void *CORE_P  = NULL;
#if defined(NH_PLATFORM_MACOS)
static bool NH_WAIT_INITIALIZED;
static int (*NH_RUN_ONCE_F)(int *);
static void (*NH_SET_MAIN_WAKE_F)(void (*)(void));
static NH_API_RESULT (*NH_WAIT_COCOA_F)(int, bool *);
#endif

typedef void  *(*nh_core_initialize_f)( 
    char *path_p, char *config_p, int length 
); 

typedef int (*nh_core_run_f)( 
);
typedef void (*nh_core_dump_f)( 
    char *node_p
);
typedef void (*nh_api_setLogCallback_f)(
    void *Logger_p, nh_api_logCallback_f logCallback_f
);

// FUNCTIONS =======================================================================================

#if defined(NH_STATIC_LINK) && defined(__ANDROID__)
// Android apps load their native code as a shared library, so dlopen(NULL) would return app_process.
// Resolve the soname of the library that statically contains Netzhaut instead.
static char *nh_api_getOwnLibraryName()
{
    Dl_info Info;
    if (!dladdr((void*)nh_api_getOwnLibraryName, &Info) || !Info.dli_fname) {return NULL;}
    char *name_p = strrchr(Info.dli_fname, '/');
    return name_p ? name_p + 1 : (char*)Info.dli_fname;
}
#endif

static void *nh_api_openCoreLibrary(
    char *path_p)
{
#if defined(NH_STATIC_LINK)
    #if defined(__ANDROID__)
        path_p = nh_api_getOwnLibraryName();
        if (!path_p) {return NULL;}
    #else
    path_p = NULL;
    #endif
#endif
#if defined(__unix__) || defined(__APPLE__)
    char *error_p;
    dlerror();

    void *dl_p = dlopen(path_p, RTLD_NOW | RTLD_GLOBAL);

    if ((error_p = dlerror()) != NULL) { 
        fprintf(stderr, "%s\n", error_p);
        return NULL;
    }

    return dl_p;
#endif
}

static void *nh_api_closeCoreLibrary()
{
#if defined(__unix__) || defined(__APPLE__)
    dlclose(CORE_P);
#endif
}

static NH_API_RESULT nh_api_getExeDir(
    char *buffer_p, size_t size)
{
#if defined(__unix__)
    if (readlink("/proc/self/exe", buffer_p, 1024) == -1 
    &&  readlink("/proc/curproc/file", buffer_p, 1024) == -1
    &&  readlink("/proc/self/path/a.out", buffer_p, 1024) == -1) {return NH_API_ERROR_BAD_STATE;}
#elif defined(NH_PLATFORM_MACOS)
    if (_NSGetExecutablePath(buffer_p, &size) != 0) {
        return NH_API_ERROR_BAD_STATE;
    }
#endif

    int i;
    for (i = strlen(buffer_p); i > -1 && buffer_p[i] != '/'; --i) {}
    if (i == -1) {return NH_API_ERROR_BAD_STATE;}

    buffer_p[i] = '\0'; // remove exe name
    return NH_API_SUCCESS;
}

static void *nh_api_loadCoreFunction(
    const char *functionName_p)
{
#if defined(__unix__) || defined(__APPLE__)
    char *error_p;
    dlerror();

    void *function_p = dlsym(CORE_P, functionName_p); 
    if ((error_p = dlerror()) != NULL) {
        fprintf(stderr, "%s\n", error_p);
        return NULL;
    }

    return function_p;
#endif
}

NH_API_RESULT nh_api_initialize(
    char *path_p, char *config_p, int length)
{
    if (CORE_P != NULL || LOADER_P != NULL) {return NH_API_ERROR_BAD_STATE;}

#if defined(__unix__)
    CORE_P = nh_api_openCoreLibrary("libnh-core.so");
#elif defined(__APPLE__)
    CORE_P = nh_api_openCoreLibrary("libnh-core.dylib");
#endif

    bool fallback = !CORE_P && path_p != NULL;
    if (fallback) {CORE_P = nh_api_openCoreLibrary(path_p);}

    if (!CORE_P) {return NH_API_ERROR_BAD_STATE;}

    nh_core_initialize_f initialize_f = nh_api_loadCoreFunction("nh_core_initialize");
    LOADER_P = !initialize_f ? NULL : initialize_f(path_p, config_p, length);

    return LOADER_P ? NH_API_SUCCESS : NH_API_ERROR_BAD_STATE;
}
 
NH_API_RESULT nh_api_terminate()
{
    if (CORE_P == NULL || LOADER_P == NULL) {return NH_API_ERROR_BAD_STATE;}

#if defined(NH_PLATFORM_MACOS)
    if (NH_WAIT_INITIALIZED) NH_SET_MAIN_WAKE_F(NULL);
    NH_WAIT_INITIALIZED = false;
    NH_RUN_ONCE_F = NULL;
    NH_SET_MAIN_WAKE_F = NULL;
    NH_WAIT_COCOA_F = NULL;
#endif
    nh_core_terminate_f terminate_f = nh_api_loadCoreFunction("nh_core_terminate");
    if (terminate_f) {terminate_f(LOADER_P);}

    nh_api_closeCoreLibrary();

    LOADER_P = NULL;
    CORE_P = NULL;

    return NH_API_SUCCESS;
}

int nh_api_run()
{
    nh_core_run_f run_f = nh_api_loadCoreFunction("nh_core_run");
    return run_f ? run_f() : -1;
}

int nh_api_runOnce(int *waitMs_p)
{
    typedef int (*Function)(int *);
    if (!waitMs_p || !CORE_P || !LOADER_P) {
        fprintf(stderr, "Netzhaut: scheduler pass requires initialization and a deadline output\n");
        return -1;
    }
    Function function = nh_api_loadCoreFunction("nh_core_runOnce");
    return function ? function(waitMs_p) : -1;
}

NH_API_RESULT nh_api_setMainWakeCallback(void (*callback_f)(void))
{
    typedef void (*Function)(void (*)(void));
    if (!CORE_P || !LOADER_P) {
        fprintf(stderr, "Netzhaut: wake callback requires initialization\n");
        return NH_API_ERROR_BAD_STATE;
    }
    Function function = nh_api_loadCoreFunction("nh_core_setMainWakeCallback");
    if (!function) return NH_API_ERROR_BAD_STATE;
    function(callback_f);
    return NH_API_SUCCESS;
}

int nh_api_runWait(void)
{
#if defined(NH_PLATFORM_MACOS)
    if (!CORE_P || !LOADER_P) {
        fprintf(stderr, "Netzhaut: event wait requires initialization\n");
        return -1;
    }
    if (!NH_WAIT_INITIALIZED) {
        NH_RUN_ONCE_F = nh_api_loadCoreFunction("nh_core_runOnce");
        NH_SET_MAIN_WAKE_F = nh_api_loadCoreFunction("nh_core_setMainWakeCallback");
        NH_WAIT_COCOA_F = LOADER_P->loadSymbol_f(NH_MODULE_WSI, 0, "nh_wsi_waitCocoaInput");
        void (*wake_f)(void) = LOADER_P->loadSymbol_f(NH_MODULE_WSI, 0, "nh_wsi_wakeCocoa");
        if (!NH_RUN_ONCE_F || !NH_SET_MAIN_WAKE_F || !NH_WAIT_COCOA_F || !wake_f) {
            fprintf(stderr, "Netzhaut: could not initialize Cocoa event wait\n");
            return -1;
        }
        NH_SET_MAIN_WAKE_F(wake_f);
        NH_WAIT_INITIALIZED = true;
    }
    int waitMs;
    int count = NH_RUN_ONCE_F(&waitMs);
    if (count < 0) return -1;
    if (waitMs > 0) {
        bool idle;
        if (NH_WAIT_COCOA_F(waitMs, &idle) != NH_API_SUCCESS) return -1;
    }
    return count;
#else
    return nh_api_run();
#endif
}

NH_API_RESULT nh_api_setWorkloadIdleDelay(int milliseconds)
{
    typedef NH_API_RESULT (*Function)(int);
    Function function = nh_api_loadCoreFunction("nh_core_setWorkloadIdleDelay");
    return function ? function(milliseconds) : NH_API_ERROR_BAD_STATE;
}

nh_api_Workload *nh_api_currentWorkload(void)
{
    typedef nh_api_Workload *(*Function)(void);
    Function function = nh_api_loadCoreFunction("nh_core_currentWorkload");
    return function ? function() : NULL;
}

bool nh_api_keepRunning()
{
    typedef bool (*nh_core_keepRunning_f)();
    nh_core_keepRunning_f keepRunning_f = nh_api_loadCoreFunction("nh_core_keepRunning");
    return keepRunning_f ? keepRunning_f() : false;
}

void nh_api_setLogCallback(
    nh_api_logCallback_f logCallback_f)
{
    nh_api_setLogCallback_f setLogCallback_f = nh_api_loadCoreFunction("nh_core_setLogCallback");
    if (setLogCallback_f != NULL) {setLogCallback_f(NULL, logCallback_f);}
    return;
}

nh_api_Workload *nh_api_getWorkload(
    void *args_p)
{
    typedef nh_api_Workload *(*nh_core_getWorkload_f)(void *args_p);
    nh_core_getWorkload_f getWorkload_f = nh_api_loadCoreFunction("nh_core_getWorkload");
    return getWorkload_f ? getWorkload_f(args_p) : NULL;
}

char *nh_api_getFileData(
    const char* path_p, long *size_p)
{
    nh_core_getFileData_f getFileData_f = nh_api_loadCoreFunction("nh_core_getFileData");
    return getFileData_f ? getFileData_f(path_p, size_p) : NULL;
}

NH_API_RESULT nh_api_writeBytesToFile(
    char *filePath_p, char *bytes_p)
{
    nh_core_writeBytesToFile_f writeBytesToFile_f = nh_api_loadCoreFunction("nh_core_writeBytesToFile");
    return writeBytesToFile_f ? writeBytesToFile_f(filePath_p, bytes_p) : NH_API_ERROR_BAD_STATE;
}

NH_API_RESULT nh_api_registerConfig(
    char *absolutePath_p, int length)
{
    nh_core_registerConfig_f registerConfig_f = nh_api_loadCoreFunction("nh_core_registerConfig");
    return registerConfig_f ? registerConfig_f(absolutePath_p, length) : NH_API_ERROR_BAD_STATE;
}

NH_API_RESULT nh_api_loadConfig(
    char *data_p, int length)
{
    nh_core_loadConfig_f loadConfig_f = nh_api_loadCoreFunction("nh_core_loadConfig");
    return loadConfig_f ? loadConfig_f(data_p, length) : NH_API_ERROR_BAD_STATE;
}

void *nh_api_getLoader()
{
    return LOADER_P;
}

void *nh_api_dump(
    char *node_p)
{
    nh_core_dump_f dump_f = nh_api_loadCoreFunction("nh_core_dump");
    if (dump_f) {dump_f(node_p);}
    return NULL;
}
