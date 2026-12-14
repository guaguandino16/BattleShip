/* MURO Projection — glue for the built-in Windows build (see port/muro/mpmuro.c).
 *
 * On Windows the engine's global data is not exported, so MURO can't run as a
 * loadable mod there. Instead mpmuro.c is compiled into ssb64_game and this file
 * hooks the engine functions it needs by *address* with funchook, so it never
 * depends on the export table or on debug symbols. The decomp C headers are not
 * visible from port/*.cpp, so the functions are declared here with dummy
 * prototypes: only their addresses are taken. */
#if defined(_WIN32) && !defined(DISABLE_SCRIPTING) && !defined(BATTLESHIP_UWP)
#include <funchook.h>

extern "C" {
void port_log(const char* fmt, ...);
void muroBuiltinInit(void);

void grCommonSetupInitAll();
void grWallpaperMakeDecideKind();
void gcMakeDefaultCameraGObj();
void grWallpaperRunProcessAll();
void gmCameraRunFuncCamera();
void gmCameraLookAtFuncMatrix();
void osContGetReadData();

/* Order must match the MURO_T_* enum in mpmuro.c. */
void* muroTarget(int which) {
    switch (which) {
        case 0: return (void*)&grCommonSetupInitAll;
        case 1: return (void*)&grWallpaperMakeDecideKind;
        case 2: return (void*)&gcMakeDefaultCameraGObj;
        case 3: return (void*)&grWallpaperRunProcessAll;
        case 4: return (void*)&gmCameraRunFuncCamera;
        case 5: return (void*)&gmCameraLookAtFuncMatrix;
        case 6: return (void*)&osContGetReadData;
        default: return nullptr;
    }
}

/* 0 on success; *original receives the trampoline that calls the real function. */
int muroHookAddress(void* target, void* replacement, void** original) {
    if (target == nullptr || replacement == nullptr || original == nullptr) {
        return -1;
    }
    funchook_t* fh = funchook_create();
    if (fh == nullptr) {
        port_log("[MURO] funchook_create failed\n");
        return -1;
    }
    void* fn = target;
    if (funchook_prepare(fh, &fn, replacement) != 0 || funchook_install(fh, 0) != 0) {
        port_log("[MURO] hook at %p failed: %s\n", target, funchook_error_message(fh));
        funchook_destroy(fh);
        return -1;
    }
    *original = fn;
    return 0;
}

void muroStart(void) {
    port_log("[MURO] built-in (Windows)\n");
    muroBuiltinInit();
}
}
#endif
