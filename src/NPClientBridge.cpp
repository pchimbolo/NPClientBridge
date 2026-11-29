// NPClientBridge: drop-in proxy for NaturalPoint NPClient64.dll.
//
// Games (MSFS 2024 included) load NPClient64.dll once at startup and perform a
// one-shot handshake with TrackIR5.exe. If TrackIR5 is not running at that
// moment the handshake fails and the game never retries.
//
// This proxy sits in place of NPClient64.dll, forwards every call to the real
// DLL (renamed NPClient64_NP.dll), always reports the handshake as successful,
// remembers what the game asked for, and replays the handshake whenever
// TrackIR5.exe (re)appears. Head data itself is passed through untouched.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

#pragma pack(push, 1)
struct tir_data {
    short status;
    short frame;
    unsigned int cksum;
    float roll, pitch, yaw;
    float tx, ty, tz;
    float padding[9];
};
struct tir_signature {
    char DllSignature[200];
    char AppSignature[200];
};
#pragma pack(pop)

typedef int NPRESULT;
enum { NP_OK = 0, NP_ERR_DLL_NOT_FOUND = 4 };

typedef NPRESULT (*fn_void)(void);
typedef NPRESULT (*fn_hwnd)(HWND);
typedef NPRESULT (*fn_ushort)(unsigned short);
typedef NPRESULT (*fn_pushort)(unsigned short *);
typedef NPRESULT (*fn_data)(tir_data *);
typedef NPRESULT (*fn_sig)(tir_signature *);
typedef NPRESULT (*fn_getparam)(DWORD *, DWORD *);
typedef NPRESULT (*fn_setparam)(DWORD, DWORD);
typedef INT_PTR (*fn_generic)(INT_PTR, INT_PTR, INT_PTR, INT_PTR);

#define CONFIG_DIR "C:\\ProgramData\\NPClientBridge"
#define CONFIG_FILE CONFIG_DIR "\\NPClientBridge.ini"
#define LOG_FILE CONFIG_DIR "\\NPClientBridge.log"
#define LOG_MAX_BYTES (1024 * 1024)

// ---------------------------------------------------------------- state

static HMODULE g_self = NULL;
static CRITICAL_SECTION g_lock;

static struct Real {
    HMODULE mod;
    fn_sig GetSignature;
    fn_pushort QueryVersion;
    fn_void ReCenter;
    fn_hwnd RegisterWindowHandle;
    fn_void UnregisterWindowHandle;
    fn_ushort RegisterProgramProfileID;
    fn_ushort RequestData;
    fn_data GetData;
    fn_generic GetDataEX;
    fn_getparam GetParameter;
    fn_setparam SetParameter;
    fn_void StopCursor;
    fn_void StartCursor;
    fn_void StartDataTransmission;
    fn_void StopDataTransmission;
    fn_generic Priv_ClientNotify;
    fn_generic Priv_GetLastError;
    fn_generic Priv_SetData;
    fn_generic Priv_SetLastError;
    fn_generic Priv_SetParameter;
    fn_generic Priv_SetSignature;
    fn_generic Priv_SetVersion;
    fn_generic GetThreadExeName;
} R;

// What the game asked for, so the handshake can be replayed later.
static struct Game {
    bool hwndSet;
    HWND hwnd;
    bool profileSet;
    unsigned short profileId;
    bool flagsSet;
    unsigned short flags;
    bool cursorStopped;
    bool transmitting;
} G;

// Settings (re-read from the INI on every retry tick, so edits apply live).
static struct Cfg {
    int enabled;
    int log;
    int retryMs;
    int reloadAfter;
    char processName[MAX_PATH];
} C = { 1, 1, 2000, 5, "TrackIR5.exe" };

static bool g_connected = false;
static HANDLE g_trackirProc = NULL;
static ULONGLONG g_lastTick = 0;
static int g_replayFailures = 0;

// ---------------------------------------------------------------- logging

static void logf(const char *fmt, ...)
{
    if (!C.log) return;
    FILE *f = NULL;
    if (fopen_s(&f, LOG_FILE, "a") != 0 || !f) return;
    if (_ftelli64(f) > LOG_MAX_BYTES) {
        fclose(f);
        if (fopen_s(&f, LOG_FILE, "w") != 0 || !f) return;
    }
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d.%03d [%lu] ", t.wYear, t.wMonth, t.wDay,
            t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, GetCurrentProcessId());
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static void loadConfig()
{
    C.enabled = GetPrivateProfileIntA("Bridge", "Enabled", 1, CONFIG_FILE);
    C.log = GetPrivateProfileIntA("Bridge", "Log", 1, CONFIG_FILE);
    C.retryMs = GetPrivateProfileIntA("Bridge", "RetryMs", 2000, CONFIG_FILE);
    if (C.retryMs < 250) C.retryMs = 250;
    C.reloadAfter = GetPrivateProfileIntA("Bridge", "ReloadAfterFailures", 5, CONFIG_FILE);
    GetPrivateProfileStringA("Bridge", "TrackIRProcess", "TrackIR5.exe", C.processName,
                             sizeof(C.processName), CONFIG_FILE);
}

// ---------------------------------------------------------------- real DLL

static void unloadReal()
{
    if (R.mod) FreeLibrary(R.mod);
    memset(&R, 0, sizeof(R));
}

static bool loadReal()
{
    if (R.mod) return true;

    char path[MAX_PATH];
    DWORD n = GetModuleFileNameA(g_self, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return false;
    char *slash = strrchr(path, '\\');
    if (!slash) return false;
    slash[1] = 0;
    if (strcat_s(path, MAX_PATH, "NPClient64_NP.dll") != 0) return false;

    HMODULE m = LoadLibraryExA(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!m) {
        logf("ERROR: cannot load real DLL %s (error %lu)", path, GetLastError());
        return false;
    }
    R.mod = m;
#define BIND(field, type, name) R.field = (type)GetProcAddress(m, name)
    BIND(GetSignature, fn_sig, "NP_GetSignature");
    BIND(QueryVersion, fn_pushort, "NP_QueryVersion");
    BIND(ReCenter, fn_void, "NP_ReCenter");
    BIND(RegisterWindowHandle, fn_hwnd, "NP_RegisterWindowHandle");
    BIND(UnregisterWindowHandle, fn_void, "NP_UnregisterWindowHandle");
    BIND(RegisterProgramProfileID, fn_ushort, "NP_RegisterProgramProfileID");
    BIND(RequestData, fn_ushort, "NP_RequestData");
    BIND(GetData, fn_data, "NP_GetData");
    BIND(GetDataEX, fn_generic, "NP_GetDataEX");
    BIND(GetParameter, fn_getparam, "NP_GetParameter");
    BIND(SetParameter, fn_setparam, "NP_SetParameter");
    BIND(StopCursor, fn_void, "NP_StopCursor");
    BIND(StartCursor, fn_void, "NP_StartCursor");
    BIND(StartDataTransmission, fn_void, "NP_StartDataTransmission");
    BIND(StopDataTransmission, fn_void, "NP_StopDataTransmission");
    BIND(Priv_ClientNotify, fn_generic, "NPPriv_ClientNotify");
    BIND(Priv_GetLastError, fn_generic, "NPPriv_GetLastError");
    BIND(Priv_SetData, fn_generic, "NPPriv_SetData");
    BIND(Priv_SetLastError, fn_generic, "NPPriv_SetLastError");
    BIND(Priv_SetParameter, fn_generic, "NPPriv_SetParameter");
    BIND(Priv_SetSignature, fn_generic, "NPPriv_SetSignature");
    BIND(Priv_SetVersion, fn_generic, "NPPriv_SetVersion");
    BIND(GetThreadExeName, fn_generic, "GetThreadExeName");
#undef BIND
    logf("Loaded real DLL %s", path);
    return true;
}

// ---------------------------------------------------------------- TrackIR process

static void closeTrackIRHandle()
{
    if (g_trackirProc) CloseHandle(g_trackirProc);
    g_trackirProc = NULL;
}

// Returns true if the TrackIR process is running. Keeps a handle to it so the
// "still alive" check is a cheap wait instead of a process snapshot.
static bool trackIRRunning()
{
    if (g_trackirProc) {
        if (WaitForSingleObject(g_trackirProc, 0) == WAIT_TIMEOUT) return true;
        closeTrackIRHandle();
        return false;
    }

    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32 pe;
    pe.dwSize = sizeof(pe);
    bool found = false;
    DWORD pid = 0;
    if (Process32First(snap, &pe)) {
        do {
            if (_stricmp(pe.szExeFile, C.processName) == 0) {
                found = true;
                pid = pe.th32ProcessID;
                break;
            }
        } while (Process32Next(snap, &pe));
    }
    CloseHandle(snap);
    if (found) g_trackirProc = OpenProcess(SYNCHRONIZE, FALSE, pid);
    return found;
}

// ---------------------------------------------------------------- handshake replay

static bool replayHandshake()
{
    if (!R.mod || !G.hwndSet) return false;

    if (R.UnregisterWindowHandle) R.UnregisterWindowHandle();
    NPRESULT r = R.RegisterWindowHandle ? R.RegisterWindowHandle(G.hwnd) : NP_ERR_DLL_NOT_FOUND;
    logf("Replay: RegisterWindowHandle(%p) = %d", (void *)G.hwnd, r);
    if (r != NP_OK) return false;

    if (G.flagsSet && R.RequestData) logf("Replay: RequestData(0x%04x) = %d", G.flags, R.RequestData(G.flags));
    if (G.profileSet && R.RegisterProgramProfileID)
        logf("Replay: RegisterProgramProfileID(%u) = %d", G.profileId, R.RegisterProgramProfileID(G.profileId));
    if (G.cursorStopped && R.StopCursor) logf("Replay: StopCursor = %d", R.StopCursor());
    if (G.transmitting && R.StartDataTransmission) {
        r = R.StartDataTransmission();
        logf("Replay: StartDataTransmission = %d", r);
        if (r != NP_OK) return false;
    }
    return true;
}

// Called from NP_GetData (every game frame); does real work only every RetryMs.
static void tick()
{
    ULONGLONG now = GetTickCount64();
    if (now - g_lastTick < (ULONGLONG)C.retryMs) return;
    g_lastTick = now;
    loadConfig();
    if (!C.enabled || !G.hwndSet) return;

    bool running = trackIRRunning();
    if (g_connected) {
        if (!running) {
            g_connected = false;
            g_replayFailures = 0;
            logf("TrackIR process gone; waiting for it to come back");
        }
        return;
    }
    if (!running) return;

    if (!loadReal()) return;
    if (replayHandshake()) {
        g_connected = true;
        g_replayFailures = 0;
        logf("Connected to TrackIR (handshake replayed)");
        return;
    }
    if (++g_replayFailures >= C.reloadAfter && C.reloadAfter > 0) {
        logf("Replay failed %d times; reloading real DLL", g_replayFailures);
        unloadReal();
        g_replayFailures = 0;
    }
}

// Result the game sees for handshake calls: success when the bridge is enabled.
static NPRESULT handshakeResult(NPRESULT real)
{
    return C.enabled ? NP_OK : real;
}

struct Lock {
    Lock() { EnterCriticalSection(&g_lock); }
    ~Lock() { LeaveCriticalSection(&g_lock); }
};

// ---------------------------------------------------------------- exports

extern "C" {

NPRESULT NP_GetSignature(tir_signature *sig)
{
    Lock l;
    if (!loadReal() || !R.GetSignature) return NP_ERR_DLL_NOT_FOUND;
    NPRESULT r = R.GetSignature(sig);
    logf("NP_GetSignature = %d", r);
    return r;
}

NPRESULT NP_QueryVersion(unsigned short *version)
{
    Lock l;
    if (!loadReal() || !R.QueryVersion) return NP_ERR_DLL_NOT_FOUND;
    NPRESULT r = R.QueryVersion(version);
    logf("NP_QueryVersion = %d (0x%04x)", r, version ? *version : 0);
    return r;
}

NPRESULT NP_ReCenter(void)
{
    Lock l;
    if (!loadReal() || !R.ReCenter) return NP_ERR_DLL_NOT_FOUND;
    return R.ReCenter();
}

NPRESULT NP_RegisterWindowHandle(HWND hwnd)
{
    Lock l;
    loadConfig();
    G.hwnd = hwnd;
    G.hwndSet = true;
    if (!loadReal() || !R.RegisterWindowHandle) return handshakeResult(NP_ERR_DLL_NOT_FOUND);
    NPRESULT r = R.RegisterWindowHandle(hwnd);
    g_connected = (r == NP_OK) && trackIRRunning();
    g_lastTick = GetTickCount64();
    logf("NP_RegisterWindowHandle(%p) = %d, connected=%d", (void *)hwnd, r, g_connected);
    return handshakeResult(r);
}

NPRESULT NP_UnregisterWindowHandle(void)
{
    Lock l;
    G.hwndSet = false;
    g_connected = false;
    if (!R.mod || !R.UnregisterWindowHandle) return NP_OK;
    NPRESULT r = R.UnregisterWindowHandle();
    logf("NP_UnregisterWindowHandle = %d", r);
    return handshakeResult(r);
}

NPRESULT NP_RegisterProgramProfileID(unsigned short id)
{
    Lock l;
    G.profileId = id;
    G.profileSet = true;
    if (!loadReal() || !R.RegisterProgramProfileID) return handshakeResult(NP_ERR_DLL_NOT_FOUND);
    NPRESULT r = R.RegisterProgramProfileID(id);
    logf("NP_RegisterProgramProfileID(%u) = %d", id, r);
    return handshakeResult(r);
}

NPRESULT NP_RequestData(unsigned short flags)
{
    Lock l;
    G.flags = flags;
    G.flagsSet = true;
    if (!loadReal() || !R.RequestData) return handshakeResult(NP_ERR_DLL_NOT_FOUND);
    NPRESULT r = R.RequestData(flags);
    logf("NP_RequestData(0x%04x) = %d", flags, r);
    return handshakeResult(r);
}

NPRESULT NP_GetData(tir_data *data)
{
    Lock l;
    tick();
    if (!R.mod && !loadReal()) return NP_ERR_DLL_NOT_FOUND;
    if (!R.GetData) return NP_ERR_DLL_NOT_FOUND;
    return R.GetData(data);
}

INT_PTR NP_GetDataEX(INT_PTR a, INT_PTR b, INT_PTR c, INT_PTR d)
{
    Lock l;
    tick();
    if (!loadReal() || !R.GetDataEX) return NP_ERR_DLL_NOT_FOUND;
    return R.GetDataEX(a, b, c, d);
}

NPRESULT NP_GetParameter(DWORD *a, DWORD *b)
{
    Lock l;
    if (!loadReal() || !R.GetParameter) return NP_ERR_DLL_NOT_FOUND;
    return R.GetParameter(a, b);
}

NPRESULT NP_SetParameter(DWORD a, DWORD b)
{
    Lock l;
    if (!loadReal() || !R.SetParameter) return NP_ERR_DLL_NOT_FOUND;
    return R.SetParameter(a, b);
}

NPRESULT NP_StopCursor(void)
{
    Lock l;
    G.cursorStopped = true;
    if (!loadReal() || !R.StopCursor) return handshakeResult(NP_ERR_DLL_NOT_FOUND);
    NPRESULT r = R.StopCursor();
    logf("NP_StopCursor = %d", r);
    return handshakeResult(r);
}

NPRESULT NP_StartCursor(void)
{
    Lock l;
    G.cursorStopped = false;
    if (!loadReal() || !R.StartCursor) return handshakeResult(NP_ERR_DLL_NOT_FOUND);
    NPRESULT r = R.StartCursor();
    logf("NP_StartCursor = %d", r);
    return handshakeResult(r);
}

NPRESULT NP_StartDataTransmission(void)
{
    Lock l;
    G.transmitting = true;
    if (!loadReal() || !R.StartDataTransmission) return handshakeResult(NP_ERR_DLL_NOT_FOUND);
    NPRESULT r = R.StartDataTransmission();
    if (r != NP_OK) g_connected = false;
    logf("NP_StartDataTransmission = %d, connected=%d", r, g_connected);
    return handshakeResult(r);
}

NPRESULT NP_StopDataTransmission(void)
{
    Lock l;
    G.transmitting = false;
    if (!R.mod || !R.StopDataTransmission) return NP_OK;
    NPRESULT r = R.StopDataTransmission();
    logf("NP_StopDataTransmission = %d", r);
    return handshakeResult(r);
}

// Private NaturalPoint functions: not used by games, passed straight through.
#define PASSTHRU(exportName, field)                                        \
    INT_PTR exportName(INT_PTR a, INT_PTR b, INT_PTR c, INT_PTR d)         \
    {                                                                      \
        Lock l;                                                            \
        if (!loadReal() || !R.field) return NP_ERR_DLL_NOT_FOUND;          \
        return R.field(a, b, c, d);                                        \
    }
PASSTHRU(NPPriv_ClientNotify, Priv_ClientNotify)
PASSTHRU(NPPriv_GetLastError, Priv_GetLastError)
PASSTHRU(NPPriv_SetData, Priv_SetData)
PASSTHRU(NPPriv_SetLastError, Priv_SetLastError)
PASSTHRU(NPPriv_SetParameter, Priv_SetParameter)
PASSTHRU(NPPriv_SetSignature, Priv_SetSignature)
PASSTHRU(NPPriv_SetVersion, Priv_SetVersion)
PASSTHRU(GetThreadExeName, GetThreadExeName)
#undef PASSTHRU

} // extern "C"

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = inst;
        DisableThreadLibraryCalls(inst);
        InitializeCriticalSection(&g_lock);
    } else if (reason == DLL_PROCESS_DETACH) {
        // Do not FreeLibrary or touch other DLLs here (loader lock).
        DeleteCriticalSection(&g_lock);
    }
    return TRUE;
}
