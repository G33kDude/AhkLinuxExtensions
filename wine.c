#include <dlfcn.h>
#include <ffi.h>
#include <stdint.h>
#include <windows.h>

// Forward declarations from x11loop.c
int linux_x11_thread(HWND hwnd);
void linux_enqueue_command(
    int type, intptr_t arg1, intptr_t arg2, intptr_t arg3);

/**
 * Wrapper to convert x11loop.c linux call to WINAPI call, as x11loop.c cannot
 * import both X11 and WINAPI headers
 */
void linux_PostMessageA(
    void* hwnd, unsigned int msg, uintptr_t wparam, intptr_t lparam)
{
    PostMessageA((HWND)hwnd, msg, wparam, lparam);
}

/**
 * Wrapper to convert WINAPI call to linux call, as CreateThread requires a
 * WINAPI call.
 */
static unsigned int WINAPI winapi_x11_thread(void* hwnd)
{
    return linux_x11_thread((HWND)hwnd);
}

/**
 * Starts the
 *
 * DLLEXPORT
 */
HANDLE WINAPI winapi_start_x11_thread(HWND hwnd)
{
    return CreateThread(NULL, // default security
        0, // default stack
        winapi_x11_thread, // thread function
        (LPVOID)hwnd, // pass HWND
        0, // run immediately
        NULL // thread ID out
    );
}

/**
 * DLLEXPORT
 */
intptr_t WINAPI winapi_enqueue_command(
    int type, intptr_t callback, intptr_t arg1, intptr_t arg2)
{
    linux_enqueue_command(type, callback, arg1, arg2);
    return 0;
}

/**
 * DLLEXPORT
 */
void* WINAPI winapi_proxy_open_so(const char* path)
{
    dlerror();
    return dlopen(path, RTLD_NOW | RTLD_LOCAL);
}

typedef union arg_u {
    uintptr_t p;
    int i32;
    long l;
    double d;
    float f;
    char c;
    short s;
} arg_u;

static ffi_type* parse_ffi_type(char t)
{
    switch (t) {
    case 'p':
        return &ffi_type_pointer;
    case 'i':
        return &ffi_type_sint32;
    case 'l':
        return &ffi_type_slong;
    case 'd':
        return &ffi_type_double;
    case 'f':
        return &ffi_type_float;
    case 'c':
        return &ffi_type_sint8;
    case 's':
        return &ffi_type_sint16;
    default:
        return NULL;
    }
}

static void fill_arg_union(arg_u* u, char t, intptr_t raw)
{
    switch (t) {
    case 'p':
        u->p = (uintptr_t)raw;
        break;
    case 'i':
        u->i32 = (int)raw;
        break;
    case 'l':
        u->l = (long)raw;
        break;
    case 'd': {
        double tmp;
        memcpy(&tmp, &raw, sizeof(double));
        u->d = tmp;
        break;
    }
    case 'f': {
        float tmp;
        memcpy(&tmp, &raw, sizeof(float));
        u->f = tmp;
        break;
    }
    case 'c':
        u->c = (char)raw;
        break;
    case 's':
        u->s = (short)raw;
        break;
    default:
        u->p = (uintptr_t)raw;
        break;
    }
}

static int do_call(void* sym, const char* argtypes, intptr_t* args, int argc,
    ffi_type* ret_type, void* ret_storage)
{
    ffi_cif cif;
    ffi_type** arg_types = NULL;
    void** arg_values = NULL;
    arg_u* conv = NULL;
    uint64_t result = S_OK;

    if (argc > 0) {
        arg_types = (ffi_type**)calloc(argc, sizeof(ffi_type*));
        arg_values = (void**)calloc(argc, sizeof(void*));
        conv = (arg_u*)calloc(argc, sizeof(arg_u));
        if (!arg_types || !arg_values || !conv) {
            result = E_OUTOFMEMORY;
            goto end;
        }
    }

    for (int i = 0; i < argc; ++i) {
        char t = argtypes ? argtypes[i] : 'p';
        ffi_type* ft = parse_ffi_type(t);
        if (!ft) {
            result = E_INVALIDARG;
            goto end;
        }
        arg_types[i] = ft;
        fill_arg_union(&conv[i], t, args ? args[i] : 0);
        arg_values[i] = &conv[i];
    }

    if (ffi_prep_cif(&cif, FFI_DEFAULT_ABI, argc,
            ret_type ? ret_type : &ffi_type_pointer, arg_types)
        != FFI_OK) {
        result = E_FAIL;
        goto end;
    }

    ffi_call(&cif, FFI_FN(sym), ret_storage, arg_values);

end:
    free(arg_types);
    free(arg_values);
    free(conv);
    return result;
}

/**
 * DLLEXPORT
 */
int WINAPI winapi_proxy_call_so(void* handle, const char* symbol,
    const char* argtypes, intptr_t* args, int argc, intptr_t* out_ret)
{
    if (!handle || !symbol) {
        return E_INVALIDARG;
    }

    // Search for the specified symbol
    void* h = handle;
    dlerror();
    void* sym = dlsym(h, symbol);
    if (!sym) {
        return E_INVALIDARG;
    }

    // Allocate memory to hold the result of calling that symbol
    void* result_storage = malloc(sizeof(void*));
    if (!result_storage) {
        return E_OUTOFMEMORY;
    }

    // Call the symbol
    int rc
        = do_call(sym, argtypes, args, argc, &ffi_type_pointer, result_storage);
    if (rc) {
        free(result_storage);
        return rc;
    }

    // If needed, return the result by reference
    if (out_ret) {
        *out_ret = *(intptr_t*)result_storage;
    }

    free(result_storage);
    return S_OK;
}
