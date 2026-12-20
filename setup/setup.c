/*
 * SETUP.EXE: installer for Seler Driver for Trident CyberBlade XP (Windows 98).
 *
 * The package contains no Trident or Toshiba files. The user downloads the Toshiba display
 * driver package T820VID8.EXE and places it next to SETUP.EXE:
 *
 * 1. Toshiba driver not installed (no display class key with drv=trid9910.drv, or no
 *    TRID9910.DLL in the system folder): SETUP.EXE runs T820VID8.EXE, the user finishes the
 *    Toshiba installer, and SETUP.EXE /continue runs once after the restart (RunOnce).
 * 2. Toshiba driver installed: the original HAL TRID9910.DLL is kept as TRI9910O.DLL (only
 *    when the installed file is the original, i.e. does not name tri9910o.dll), our proxy
 *    replaces TRID9910.DLL at the next start (WININIT.INI, the HAL is loaded while Windows
 *    runs), TRIDGL.DLL and TRIDCFG.DLL are copied (or replaced at start when in use),
 *    C:\TRIDTEST\HAL.INI gets mode=new when it has no mode, and the ICD and the "3D Driver"
 *    tab are registered.
 *
 * SETUP.EXE /u: restores the original HAL at the next start, removes the registry entries and
 * deletes TRIDGL.DLL and TRIDCFG.DLL (at the next start when in use).
 *
 * No C runtime (like the HAL and the tab): Win32 API only, memcpy/memset from hal/crt.c.
 */
#include <windows.h>

#define TITLE "Seler Driver for Trident CyberBlade XP"
#define TOSHIBA_PKG "T820VID8.EXE"
#define TOSHIBA_SIZE 2275256u   /* t820vid8.exe 6.50.6046-003.22, SHA-256 5fccacbe... */
#define TAB_CLSID "{D5E78A86-66B1-4374-8E41-E5184092E057}"
#define TAB_NAME "3D Driver"
#define DISPLAY_CLASS "System\\CurrentControlSet\\Services\\Class\\Display"
#define OPENGL_KEY "Software\\Microsoft\\Windows\\CurrentVersion\\OpenGLdrivers"
#define RUNONCE_KEY "Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce"
#define TEST_DIR "C:\\TRIDTEST"
#define HAL_INI TEST_DIR "\\HAL.INI"

static char g_sys[MAX_PATH], g_src[MAX_PATH], g_err[512];

static void path(char *out, const char *dir, const char *name)
{
    lstrcpyA(out, dir);
    if (out[0] && out[lstrlenA(out) - 1] != '\\')
        lstrcatA(out, "\\");
    lstrcatA(out, name);
}

static int exists(const char *p)
{
    return GetFileAttributesA(p) != 0xFFFFFFFFu;
}

static int msg(UINT type, const char *text)
{
    return MessageBoxA(NULL, text, TITLE, type | MB_SETFOREGROUND);
}

static int fail(const char *what)
{
    wsprintfA(g_err, "%s\n\nError %lu. Nothing more was changed.", what, GetLastError());
    msg(MB_ICONERROR, g_err);
    return 1;
}

/* WININIT.EXE replaces DEST with SOURCE at the next start; it only accepts 8.3 paths. */
static int at_restart(const char *dest, const char *source)
{
    char d[MAX_PATH], s[MAX_PATH], ini[MAX_PATH];
    if (!GetShortPathNameA(dest, d, sizeof d) || !GetShortPathNameA(source, s, sizeof s))
        return 0;
    CharUpperA(d);
    CharUpperA(s);
    GetWindowsDirectoryA(ini, sizeof ini);
    path(ini, ini, "WININIT.INI");
    if (!WritePrivateProfileStringA("rename", d, s, ini))
        return 0;
    WritePrivateProfileStringA(NULL, NULL, NULL, ini);
    return 1;
}

/* Copies a package file into the system folder; when the target is in use, copies it under
 * TEMPNAME and replaces the target at the next start. Returns 1 when a restart is needed. */
static int install_file(const char *name, const char *tempname, int *restart)
{
    char from[MAX_PATH], to[MAX_PATH], tmp[MAX_PATH];
    path(from, g_src, name);
    path(to, g_sys, name);
    if (CopyFileA(from, to, FALSE))
        return 1;
    path(tmp, g_sys, tempname);
    if (!CopyFileA(from, tmp, FALSE) || !at_restart(to, tmp))
        return 0;
    *restart = 1;
    return 1;
}

/* Does the file contain the text (ASCII, case ignored)? Our proxy names tri9910o.dll. */
static int file_has(const char *p, const char *text)
{
    HANDLE f = CreateFileA(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, 0, NULL);
    DWORD size, got = 0, i, j, n = (DWORD)lstrlenA(text);
    unsigned char *buf;
    int found = 0;
    if (f == INVALID_HANDLE_VALUE)
        return -1;
    size = GetFileSize(f, NULL);
    buf = HeapAlloc(GetProcessHeap(), 0, size + 1);
    if (buf && ReadFile(f, buf, size, &got, NULL))
        for (i = 0; !found && i + n <= got; i++) {
            for (j = 0; j < n; j++) {
                unsigned char c = buf[i + j];
                if (c >= 'A' && c <= 'Z')
                    c += 32;
                if (c != (unsigned char)text[j])
                    break;
            }
            found = j == n;
        }
    if (buf)
        HeapFree(GetProcessHeap(), 0, buf);
    CloseHandle(f);
    return found;
}

/* Display class subkey (e.g. "0001") whose DEFAULT\drv is trid9910.drv. */
static int find_display_key(char *sub)
{
    char name[16], key[128], drv[64];
    DWORD i, len, type;
    HKEY h;
    for (i = 0;; i++) {
        len = sizeof name;
        {
            HKEY cls;
            LONG r;
            if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, DISPLAY_CLASS, 0, KEY_READ, &cls))
                return 0;
            r = RegEnumKeyExA(cls, i, name, &len, NULL, NULL, NULL, NULL);
            RegCloseKey(cls);
            if (r)
                return 0;
        }
        wsprintfA(key, DISPLAY_CLASS "\\%s\\DEFAULT", name);
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_READ, &h))
            continue;
        len = sizeof drv;
        drv[0] = 0;
        if (!RegQueryValueExA(h, "drv", NULL, &type, (BYTE *)drv, &len) && type == REG_SZ &&
            !lstrcmpiA(drv, "trid9910.drv")) {
            RegCloseKey(h);
            lstrcpyA(sub, name);
            return 1;
        }
        RegCloseKey(h);
    }
}

static int set_value(HKEY root, const char *key, const char *name, const char *value)
{
    HKEY h;
    LONG r;
    if (RegCreateKeyExA(root, key, 0, NULL, 0, KEY_WRITE, NULL, &h, NULL))
        return 0;
    r = RegSetValueExA(h, name, 0, REG_SZ, (const BYTE *)value, (DWORD)lstrlenA(value) + 1);
    RegCloseKey(h);
    return r == 0;
}

static void delete_value(HKEY root, const char *key, const char *name)
{
    HKEY h;
    if (!RegOpenKeyExA(root, key, 0, KEY_WRITE, &h)) {
        RegDeleteValueA(h, name);
        RegCloseKey(h);
    }
}

static void restart_prompt(const char *text)
{
    HANDLE tok;
    TOKEN_PRIVILEGES tp;
    if (msg(MB_YESNO | MB_ICONQUESTION, text) != IDYES)
        return;
    /* Windows 98 has no privileges; on NT this would be needed (and fails harmlessly on 98). */
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &tok)) {
        LookupPrivilegeValueA(NULL, "SeShutdownPrivilege", &tp.Privileges[0].Luid);
        tp.PrivilegeCount = 1;
        tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        AdjustTokenPrivileges(tok, FALSE, &tp, 0, NULL, NULL);
        CloseHandle(tok);
    }
    ExitWindowsEx(EWX_REBOOT, 0);
}

static int install_toshiba(void)
{
    char pkg[MAX_PATH], cmd[MAX_PATH + 32];
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    HANDLE f;
    DWORD size;
    path(pkg, g_src, TOSHIBA_PKG);
    if (!exists(pkg)) {
        msg(MB_ICONINFORMATION,
            "The Toshiba Trident display driver is not installed.\n\n"
            "Download the Toshiba Tecra 8200 display driver package T820VID8.EXE "
            "(Trident CyberBlade XP, version 6.50.6046) from Toshiba, put it in the same "
            "folder as SETUP.EXE and run SETUP.EXE again.\n\n"
            "This package does not contain Trident or Toshiba files: they are not ours to "
            "distribute.");
        return 1;
    }
    f = CreateFileA(pkg, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    size = f == INVALID_HANDLE_VALUE ? 0 : GetFileSize(f, NULL);
    if (f != INVALID_HANDLE_VALUE)
        CloseHandle(f);
    if (size != TOSHIBA_SIZE &&
        msg(MB_YESNO | MB_ICONWARNING,
            "T820VID8.EXE is not the expected version (6.50.6046, 2,275,256 bytes). "
            "Seler Driver was tested only with that version.\n\nContinue anyway?") != IDYES)
        return 1;
    if (msg(MB_OKCANCEL | MB_ICONINFORMATION,
            "Step 1 of 2: the Toshiba Trident display driver.\n\n"
            "SETUP.EXE now starts T820VID8.EXE. Follow the Toshiba installer and let it "
            "restart Windows. After the restart, Seler Driver setup continues automatically.")
        != IDOK)
        return 1;
    GetModuleFileNameA(NULL, cmd + 1, MAX_PATH);
    cmd[0] = '"';
    lstrcatA(cmd, "\" /continue");
    if (!set_value(HKEY_LOCAL_MACHINE, RUNONCE_KEY, "SelerDriverSetup", cmd))
        return fail("Could not schedule the second step (RunOnce).");
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    wsprintfA(cmd, "\"%s\"", pkg);
    if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, g_src, &si, &pi)) {
        delete_value(HKEY_LOCAL_MACHINE, RUNONCE_KEY, "SelerDriverSetup");
        return fail("Could not start T820VID8.EXE.");
    }
    CloseHandle(pi.hThread);
    WaitForSingleObject(pi.hProcess, INFINITE);
    CloseHandle(pi.hProcess);
    return 0;
}

static int install(void)
{
    char cur[MAX_PATH], orig[MAX_PATH], sub[16], key[160];
    int proxy, dummy = 0;
    if (!find_display_key(sub) || (path(cur, g_sys, "TRID9910.DLL"), !exists(cur)))
        return install_toshiba();
    path(orig, g_sys, "TRI9910O.DLL");
    proxy = file_has(cur, "tri9910o.dll");
    if (proxy < 0)
        return fail("Could not read TRID9910.DLL in the system folder.");
    if (!proxy) {
        if (!CopyFileA(cur, orig, FALSE))
            return fail("Could not keep the original HAL as TRI9910O.DLL.");
    } else if (!exists(orig)) {
        msg(MB_ICONERROR, "TRID9910.DLL is already the Seler Driver proxy, but the original "
                          "HAL (TRI9910O.DLL) is missing. Reinstall the Toshiba driver first.");
        return 1;
    }
    {
        char from[MAX_PATH], tmp[MAX_PATH];
        path(from, g_src, "TRID9910.DLL");
        path(tmp, g_sys, "SELERHAL.DLL");
        if (!CopyFileA(from, tmp, FALSE) || !at_restart(cur, tmp))
            return fail("Could not schedule the new TRID9910.DLL for the next start.");
    }
    if (!install_file("TRIDGL.DLL", "SELERGL.DLL", &dummy) ||
        !install_file("TRIDCFG.DLL", "SELERCFG.DLL", &dummy))
        return fail("Could not copy TRIDGL.DLL or TRIDCFG.DLL to the system folder.");
    CreateDirectoryA(TEST_DIR, NULL);
    {
        char mode[16];
        GetPrivateProfileStringA("hal", "mode", "", mode, sizeof mode, HAL_INI);
        if (!mode[0] && !WritePrivateProfileStringA("hal", "mode", "new", HAL_INI))
            return fail("Could not write C:\\TRIDTEST\\HAL.INI.");
    }
    wsprintfA(key, DISPLAY_CLASS "\\%s\\shellex\\PropertySheetHandlers\\" TAB_NAME, sub);
    if (!set_value(HKEY_LOCAL_MACHINE, OPENGL_KEY, "trid9910", "tridgl.dll") ||
        !set_value(HKEY_CLASSES_ROOT, "CLSID\\" TAB_CLSID, NULL, "3D Driver (tridcfg)") ||
        !set_value(HKEY_CLASSES_ROOT, "CLSID\\" TAB_CLSID "\\InProcServer32", NULL, "TRIDCFG.DLL") ||
        !set_value(HKEY_CLASSES_ROOT, "CLSID\\" TAB_CLSID "\\InProcServer32", "ThreadingModel",
                   "Apartment") ||
        !set_value(HKEY_LOCAL_MACHINE, key, NULL, TAB_CLSID))
        return fail("Could not write the registry entries.");
    restart_prompt("Seler Driver is installed. It takes effect after Windows restarts.\n\n"
                       "Settings: Display Properties > Settings > Advanced > 3D Driver.\n\n"
                       "Restart Windows now?");
    return 0;
}

static int uninstall(void)
{
    char cur[MAX_PATH], orig[MAX_PATH], sub[16], key[160], p[MAX_PATH];
    const char *dlls[2] = { "TRIDGL.DLL", "TRIDCFG.DLL" };
    int i;
    if (msg(MB_OKCANCEL | MB_ICONQUESTION,
            "Remove Seler Driver and go back to the original Toshiba Trident driver?") != IDOK)
        return 1;
    path(cur, g_sys, "TRID9910.DLL");
    path(orig, g_sys, "TRI9910O.DLL");
    if (exists(orig) && file_has(cur, "tri9910o.dll") == 1 && !at_restart(cur, orig))
        return fail("Could not schedule the original TRID9910.DLL for the next start.");
    delete_value(HKEY_LOCAL_MACHINE, OPENGL_KEY, "trid9910");
    if (find_display_key(sub)) {
        wsprintfA(key, DISPLAY_CLASS "\\%s\\shellex\\PropertySheetHandlers\\" TAB_NAME, sub);
        RegDeleteKeyA(HKEY_LOCAL_MACHINE, key);
    }
    RegDeleteKeyA(HKEY_CLASSES_ROOT, "CLSID\\" TAB_CLSID "\\InProcServer32");
    RegDeleteKeyA(HKEY_CLASSES_ROOT, "CLSID\\" TAB_CLSID);
    for (i = 0; i < 2; i++) {
        path(p, g_sys, dlls[i]);
        if (exists(p) && !DeleteFileA(p)) {
            /* In use: WININIT.EXE moves it aside at the next start (to SELER*.OLD). */
            char tmp[MAX_PATH];
            path(tmp, g_sys, i ? "SELERCFG.OLD" : "SELERGL.OLD");
            CopyFileA(p, tmp, FALSE);
            at_restart(tmp, p);
        }
    }
    restart_prompt("Seler Driver is removed. The original driver comes back after Windows "
                   "restarts. C:\\TRIDTEST (settings) was left in place.\n\n"
                   "Restart Windows now?");
    return 0;
}

static int run(void)
{
    const char *cmd = GetCommandLineA();
    char *slash;
    int i, quoted = 0, un = 0, cont = 0;
    GetSystemDirectoryA(g_sys, sizeof g_sys);
    GetModuleFileNameA(NULL, g_src, sizeof g_src);
    slash = g_src + lstrlenA(g_src);
    while (slash > g_src && slash[-1] != '\\')
        slash--;
    *slash = 0;
    /* Arguments after the program name. */
    for (i = 0; cmd[i] && (quoted || cmd[i] != ' '); i++)
        if (cmd[i] == '"')
            quoted = !quoted;
    for (; cmd[i]; i++)
        if (cmd[i] == '/' && (cmd[i + 1] == 'u' || cmd[i + 1] == 'U'))
            un = 1;
        else if (cmd[i] == '/' && (cmd[i + 1] == 'c' || cmd[i + 1] == 'C'))
            cont = 1;
    if (un)
        return uninstall();
    if (!cont && msg(MB_OKCANCEL | MB_ICONINFORMATION,
            TITLE "\n\nInstalls the Seler Driver (hardware OpenGL, faster DirectDraw/Direct3D) "
            "for the Trident CyberBlade XP in the Toshiba Tecra 8200 under Windows 98.\n\n"
            "To remove it later, run SETUP.EXE /u.") != IDOK)
        return 1;
    if (cont && msg(MB_OKCANCEL | MB_ICONINFORMATION,
                    "Step 2 of 2: Seler Driver.\n\nThe Toshiba driver is installed. "
                    "Continue with Seler Driver?") != IDOK)
        return 1;
    return install();
}

void __stdcall start(void)
{
    ExitProcess((UINT)run());
}
