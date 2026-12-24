/*
 * SETUP.EXE: installer for Seler Driver for Trident CyberBlade XP (Windows 98).
 *
 * The ZIP includes the original Toshiba package T820VID8.EXE beside SETUP.EXE.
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
 * 3. GLIDE2X.DLL, GLIDE3X.DLL and GLIDE.DLL go to SYSTEM\SELER, and KnownDLLs makes Windows
 *    load them from there: before any copy in the game folder and out of reach of game
 *    installers. A second copy in the system folder is for programs that look for the file
 *    there; a library of another origin is kept as SELER\NAME.OLD and comes back when Seler
 *    Driver is removed.
 *
 * 4. The display adapter gets the name ADAPTER_NAME, with the version of this package, in Device
 *    Manager and Display Properties.
 *
 * SETUP.EXE /u: restores the original HAL at the next start, removes the registry entries, gives
 * the adapter its old name back and deletes TRIDGL.DLL, TRIDCFG.DLL and the Glide libraries (at the next start when in use).
 *
 * No C runtime (like the HAL and the tab): Win32 API only, memcpy/memset from hal/crt.c.
 */
#include <windows.h>
#include "filehas.h"
#include "version.h"     /* build/, from make VERSION=v1.2.3 */

#define TITLE "Seler Driver for Trident CyberBlade XP"
#define TOSHIBA_PKG "T820VID8.EXE"
#define TOSHIBA_SIZE 2275256u   /* t820vid8.exe 6.50.6046-003.22, SHA-256 5fccacbe... */
#define TAB_CLSID "{D5E78A86-66B1-4374-8E41-E5184092E057}"
#define TAB_NAME "3D Driver"
#define DISPLAY_CLASS "System\\CurrentControlSet\\Services\\Class\\Display"
#define ENUM_PCI "Enum\\PCI"
#define ADAPTER_ID "VEN_1023&DEV_9910"
#define ADAPTER_OURS "Seler Driver"  /* how our name starts, in every version */
#define ADAPTER_NAME ADAPTER_OURS DRIVER_VERSION " for Cyberblade XP"   /* the monitor list cuts it at the end */
#define TOSHIBA_NAME "Trident CyberBlade XP (22)"   /* String1 in TRID22.INF */
#define OLD_NAME "SelerOldDesc"     /* the name before ours, in the display class key */
#define OPENGL_KEY "Software\\Microsoft\\Windows\\CurrentVersion\\OpenGLdrivers"
#define RUNONCE_KEY "Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce"
#define TEST_DIR "C:\\TRIDTEST"
#define HAL_INI TEST_DIR "\\HAL.INI"
#define KNOWN_KEY "System\\CurrentControlSet\\Control\\SessionManager\\KnownDLLs"
#define OWN_DIR "SELER"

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

/* WININIT.EXE replaces DEST with SOURCE at the next start; it only accepts 8.3 paths. SOURCE
 * NULL cancels an earlier request for DEST. */
static int at_restart(const char *dest, const char *source)
{
    char d[MAX_PATH], s[MAX_PATH] = "", ini[MAX_PATH];
    if (!GetShortPathNameA(dest, d, sizeof d) || (source && !GetShortPathNameA(source, s, sizeof s)))
        return 0;
    CharUpperA(d);
    CharUpperA(s);
    GetWindowsDirectoryA(ini, sizeof ini);
    path(ini, ini, "WININIT.INI");
    if (!WritePrivateProfileStringA("rename", d, source ? s : NULL, ini))
        return 0;
    WritePrivateProfileStringA(NULL, NULL, NULL, ini);
    return 1;
}

/* Like CopyFile, also over a read-only file, and without passing that attribute on: files that
 * come from a CD are read-only. */
static int copy(const char *from, const char *to)
{
    SetFileAttributesA(to, FILE_ATTRIBUTE_NORMAL);
    if (!CopyFileA(from, to, FALSE))
        return 0;
    SetFileAttributesA(to, FILE_ATTRIBUTE_NORMAL);
    return 1;
}

/* Copies a package file to DEST in the system folder; when the target is in use, copies it
 * under TEMPNAME and replaces the target at the next start. Returns 0 on failure. */
static int install_file(const char *name, const char *dest, const char *tempname)
{
    char from[MAX_PATH], to[MAX_PATH], tmp[MAX_PATH];
    path(from, g_src, name);
    path(to, g_sys, dest);
    if (copy(from, to))
        return 1;
    path(tmp, g_sys, tempname);
    return copy(from, tmp) && at_restart(to, tmp);
}

/* Deletes a file of ours from the system folder; when it is in use, WININIT.EXE moves it aside
 * at the next start (to TEMPNAME). */
static void remove_file(const char *name, const char *tempname)
{
    char p[MAX_PATH], tmp[MAX_PATH];
    path(p, g_sys, name);
    if (!exists(p) || DeleteFileA(p))
        return;
    path(tmp, g_sys, tempname);
    copy(p, tmp);
    at_restart(tmp, p);
}

/* Installing again before the restart: what remove_file left for WININIT.EXE would take the
 * new files away. */
static void forget_removals(void)
{
    static const char *const name[] = { "SELERGL.OLD", "SELERCFG.OLD", "SELERG2X.OLD", "SELERG2Y.OLD",
                                        "SELERG3X.OLD", "SELERG3Y.OLD", "SELERG1X.OLD", "SELERG1Y.OLD" };
    char p[MAX_PATH];
    unsigned i;
    for (i = 0; i < sizeof name / sizeof name[0]; i++) {
        path(p, g_sys, name[i]);
        if (exists(p) && at_restart(p, NULL))
            DeleteFileA(p);
    }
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

static int get_value(HKEY root, const char *key, const char *name, char *out, DWORD size)
{
    DWORD type, len = size - 1;
    HKEY h;
    LONG r;
    out[0] = 0;
    if (RegOpenKeyExA(root, key, 0, KEY_READ, &h))
        return 0;
    r = RegQueryValueExA(h, name, NULL, &type, (BYTE *)out, &len);
    RegCloseKey(h);
    out[r || type != REG_SZ ? 0 : len] = 0;
    return out[0] != 0;
}

/* Name of subkey I of KEY. */
static int sub_key(const char *key, DWORD i, char *out, DWORD size)
{
    HKEY h;
    LONG r;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_READ, &h))
        return 0;
    r = RegEnumKeyExA(h, i, out, &size, NULL, NULL, NULL, NULL);
    RegCloseKey(h);
    return r == 0;
}

static int is_ours(const char *name)
{
    char start[sizeof ADAPTER_OURS];
    lstrcpynA(start, name, sizeof start);
    return !lstrcmpA(start, ADAPTER_OURS);
}

/* Gives the adapter our name, or the one it had before (OURS 0; a name that is not ours stays: the
 * Toshiba driver was installed again since). Windows keeps it twice: DriverDesc in the display
 * class key and DeviceDesc of the PCI device that uses this key. Only a label, so an error does
 * not stop the installation. */
static void name_adapter(const char *sub, int ours)
{
    char cls[80], key[300], id[128], inst[128], cur[128], old[128], drv[32], want[32];
    const char *name = ADAPTER_NAME;
    DWORD i, j;
    wsprintfA(cls, DISPLAY_CLASS "\\%s", sub);
    get_value(HKEY_LOCAL_MACHINE, cls, "DriverDesc", cur, sizeof cur);
    if (ours) {
        if (cur[0] && !is_ours(cur))
            set_value(HKEY_LOCAL_MACHINE, cls, OLD_NAME, cur);
    } else {
        name = get_value(HKEY_LOCAL_MACHINE, cls, OLD_NAME, old, sizeof old) ? old : TOSHIBA_NAME;
        delete_value(HKEY_LOCAL_MACHINE, cls, OLD_NAME);
    }
    if (ours || is_ours(cur))
        set_value(HKEY_LOCAL_MACHINE, cls, "DriverDesc", name);
    wsprintfA(want, "DISPLAY\\%s", sub);
    for (i = 0; sub_key(ENUM_PCI, i, id, sizeof id); i++) {
        lstrcpynA(cur, id, sizeof ADAPTER_ID);
        if (lstrcmpiA(cur, ADAPTER_ID))
            continue;
        wsprintfA(key, ENUM_PCI "\\%s", id);
        for (j = 0; sub_key(key, j, inst, sizeof inst); j++) {
            wsprintfA(key, ENUM_PCI "\\%s\\%s", id, inst);
            get_value(HKEY_LOCAL_MACHINE, key, "Driver", drv, sizeof drv);
            get_value(HKEY_LOCAL_MACHINE, key, "DeviceDesc", cur, sizeof cur);
            if (!lstrcmpiA(drv, want) && (ours || is_ours(cur)))
                set_value(HKEY_LOCAL_MACHINE, key, "DeviceDesc", name);
            wsprintfA(key, ENUM_PCI "\\%s", id);
        }
    }
}

/* File names for one Glide library; WININIT.EXE needs the temporary ones in 8.3 form. */
struct glide_names {
    const char *lib;                            /* KnownDLLs value, GLIDE2X */
    char file[16], own[24], own_new[24], own_old[24], tmp[16], gone[16], own_gone[16];
};

static void glide_names(struct glide_names *n, int i)
{
    char c = "231"[i];                          /* order of k_glide_lib */
    n->lib = k_glide_lib[i];
    wsprintfA(n->file, "%s.DLL", n->lib);
    wsprintfA(n->own, OWN_DIR "\\%s.DLL", n->lib);
    wsprintfA(n->own_new, OWN_DIR "\\%s.NEW", n->lib);
    wsprintfA(n->own_old, OWN_DIR "\\%s.OLD", n->lib);
    wsprintfA(n->tmp, "SELERG%cX.DLL", c);
    wsprintfA(n->gone, "SELERG%cX.OLD", c);     /* these two are in forget_removals too */
    wsprintfA(n->own_gone, "SELERG%cY.OLD", c);
}

static int install_glide(void)
{
    char plain[MAX_PATH], old[MAX_PATH];
    struct glide_names n;
    int i;
    path(old, g_sys, OWN_DIR);
    CreateDirectoryA(old, NULL);
    for (i = 0; i < GLIDE_LIBS; i++) {
        glide_names(&n, i);
        path(old, g_sys, n.own_old);
        path(plain, g_sys, n.file);
        if ((file_has(plain, GLIDE_MARK) == 0 && !copy(plain, old)) ||
            !install_file(n.file, n.own, n.own_new) || !install_file(n.file, n.file, n.tmp) ||
            !set_value(HKEY_LOCAL_MACHINE, KNOWN_KEY, n.lib, n.own))
            return 0;
    }
    return 1;
}

static void uninstall_glide(void)
{
    char plain[MAX_PATH], old[MAX_PATH];
    struct glide_names n;
    int i;
    for (i = 0; i < GLIDE_LIBS; i++) {
        glide_names(&n, i);
        delete_value(HKEY_LOCAL_MACHINE, KNOWN_KEY, n.lib);
        path(old, g_sys, n.own_old);
        path(plain, g_sys, n.file);
        if (file_has(plain, GLIDE_MARK) == 1) { /* otherwise a game has installed its own since */
            if (!exists(old))
                remove_file(n.file, n.gone);
            else if (!copy(old, plain) && at_restart(plain, old))
                old[0] = 0;
        }
        if (old[0])
            DeleteFileA(old);
        remove_file(n.own, n.own_gone);
    }
    path(old, g_sys, OWN_DIR);
    RemoveDirectoryA(old);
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
            "T820VID8.EXE is missing. Extract the entire release ZIP to one folder "
            "and run SETUP.EXE from that folder again.");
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
    int proxy;
    if (!find_display_key(sub) || (path(cur, g_sys, "TRID9910.DLL"), !exists(cur)))
        return install_toshiba();
    path(orig, g_sys, "TRI9910O.DLL");
    proxy = file_has(cur, "tri9910o.dll");
    if (proxy < 0)
        return fail("Could not read TRID9910.DLL in the system folder.");
    if (!proxy) {
        if (!copy(cur, orig))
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
        if (!copy(from, tmp) || !at_restart(cur, tmp))
            return fail("Could not schedule the new TRID9910.DLL for the next start.");
    }
    forget_removals();
    if (!install_file("TRIDGL.DLL", "TRIDGL.DLL", "SELERGL.DLL") ||
        !install_file("TRIDCFG.DLL", "TRIDCFG.DLL", "SELERCFG.DLL"))
        return fail("Could not copy TRIDGL.DLL or TRIDCFG.DLL to the system folder.");
    if (!install_glide())
        return fail("Could not install the Glide libraries.");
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
    name_adapter(sub, 1);
    restart_prompt("Seler Driver is installed. It takes effect after Windows restarts.\n\n"
                       "Settings: Display Properties > Settings > Advanced, pages 3D Driver and "
                       "Glide.\n\n"
                       "Restart Windows now?");
    return 0;
}

static int uninstall(void)
{
    char cur[MAX_PATH], orig[MAX_PATH], sub[16], key[160];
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
        name_adapter(sub, 0);
    }
    RegDeleteKeyA(HKEY_CLASSES_ROOT, "CLSID\\" TAB_CLSID "\\InProcServer32");
    RegDeleteKeyA(HKEY_CLASSES_ROOT, "CLSID\\" TAB_CLSID);
    remove_file("TRIDGL.DLL", "SELERGL.OLD");
    remove_file("TRIDCFG.DLL", "SELERCFG.OLD");
    uninstall_glide();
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
            TITLE "\n\nInstalls the Seler Driver (hardware OpenGL, Glide for 3dfx games, faster "
            "DirectDraw/Direct3D) for the Trident CyberBlade XP in the Toshiba Tecra 8200 under Windows 98.\n\n"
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
