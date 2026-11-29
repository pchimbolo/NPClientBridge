// NPClientBridge-Reapply.exe
//
// Puts the NPClientBridge proxy back into the TrackIR5 folder after a TrackIR
// software update restores the original NPClient64.dll. Installed next to the
// staged proxy ({app}\bin\NPClient64.dll) and install.ini written by setup.
// Runs elevated (requireAdministrator manifest set by build.cmd).

#include <windows.h>
#include <string>
#include <vector>

static const wchar_t* kTitle = L"NPClientBridge";

// Launched elevated from the Start menu, Windows' foreground lock keeps the
// message hidden until the user clicks or presses a key. Showing it from an
// owner window that has been pulled to the foreground (by briefly sharing
// input with the current foreground thread) makes it appear immediately.
static const UINT kOnTop = MB_SETFOREGROUND | MB_TOPMOST;

static HWND MakeForegroundOwner()
{
    HWND owner = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"STATIC", kTitle, WS_POPUP,
                                 0, 0, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!owner) return nullptr;

    HWND fg = GetForegroundWindow();
    DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
    DWORD myThread = GetCurrentThreadId();
    bool attached = fgThread && fgThread != myThread && AttachThreadInput(myThread, fgThread, TRUE);

    ShowWindow(owner, SW_SHOWNORMAL);
    BringWindowToTop(owner);
    SetForegroundWindow(owner);

    if (attached) AttachThreadInput(myThread, fgThread, FALSE);
    return owner;
}

static int ShowMessage(const std::wstring& text, UINT icon)
{
    HWND owner = MakeForegroundOwner();
    int r = MessageBoxW(owner, text.c_str(), kTitle, MB_OK | icon | kOnTop);
    if (owner) DestroyWindow(owner);
    return r;
}

static std::wstring ParentDir(const std::wstring& path)
{
    size_t i = path.find_last_of(L"\\/");
    return i == std::wstring::npos ? L"" : path.substr(0, i);
}

static bool Exists(const std::wstring& path)
{
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

// Our proxy's version resource names NPClientBridge as the company.
// Anything else is treated as the genuine NaturalPoint DLL.
static bool IsOurProxy(const std::wstring& path)
{
    DWORD handle = 0;
    DWORD size = GetFileVersionInfoSizeW(path.c_str(), &handle);
    if (size == 0) return false;
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) return false;
    wchar_t* value = nullptr;
    UINT len = 0;
    if (!VerQueryValueW(data.data(), L"\\StringFileInfo\\040904b0\\CompanyName",
                        reinterpret_cast<LPVOID*>(&value), &len) || !value)
        return false;
    return wcsstr(value, L"NPClientBridge") != nullptr;
}

static bool IsGenuine(const std::wstring& path)
{
    return Exists(path) && !IsOurProxy(path);
}

// A DLL loaded by a running game cannot be opened for exclusive write.
static bool InUse(const std::wstring& path)
{
    if (!Exists(path)) return false;
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return true;
    CloseHandle(h);
    return false;
}

static int Fail(const std::wstring& message)
{
    ShowMessage(L"NPClientBridge Could Not Be Applied\n\n" + message, MB_ICONERROR);
    return 1;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    wchar_t self[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, self, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return Fail(L"Could not find the install folder.");
    const std::wstring appDir = ParentDir(self);

    wchar_t dirBuf[MAX_PATH];
    GetPrivateProfileStringW(L"Install", L"TrackIRDir", L"C:\\Program Files (x86)\\TrackIR5",
                             dirBuf, MAX_PATH, (appDir + L"\\install.ini").c_str());
    const std::wstring trackirDir = dirBuf;
    const std::wstring proxy  = trackirDir + L"\\NPClient64.dll";
    const std::wstring real   = trackirDir + L"\\NPClient64_NP.dll";
    const std::wstring staged = appDir + L"\\bin\\NPClient64.dll";

    if (!Exists(trackirDir + L"\\TrackIR5.exe"))
        return Fail(L"TrackIR5 was not found in " + trackirDir + L".");
    if (!IsOurProxy(staged))
        return Fail(L"The proxy DLL is missing from " + appDir + L"\\bin. If your antivirus "
                    L"quarantined it, restore it, or run the NPClientBridge setup again.");
    if (InUse(proxy))
        return Fail(L"NPClient64.dll is in use. Close the sim and any TrackIR games, then try again.");

    // A genuine NPClient64.dll means a TrackIR update put it back.
    // It becomes the new backup.
    const bool updated = IsGenuine(proxy);
    if (updated && !MoveFileExW(proxy.c_str(), real.c_str(), MOVEFILE_REPLACE_EXISTING))
        return Fail(L"Could not back up the original DLL to " + real + L".");

    if (!IsGenuine(real))
        return Fail(L"The original NaturalPoint DLL is missing from " + trackirDir +
                    L". Reinstall TrackIR5, then run this again.");

    if (!CopyFileW(staged.c_str(), proxy.c_str(), FALSE))
        return Fail(L"Could not copy the proxy DLL into " + trackirDir + L".");

    ShowMessage(updated ? L"NPClientBridge Applied\n\nThe proxy has been put back after the TrackIR update."
                        : L"NPClientBridge Is Already Applied\n\nThe proxy was refreshed. No TrackIR update was detected.",
                MB_ICONINFORMATION);
    return 0;
}
