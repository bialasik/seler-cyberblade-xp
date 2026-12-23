/*
 * Strona „Glide”: które gry widzą Glide (docs-pl/43, sekcja 3) i opcje bibliotek Glide. Wszystko jest w
 * C:\TRIDTEST\GLIDE.INI, które biblioteki czytają przy starcie gry; zapis dopiero przy „Zastosuj”.
 * Lista gier to [auto] (programy, które już szukały Glide, z powodem decyzji) i [games] (wybory).
 */
#include "tridcfg.h"
#include "../setup/filehas.h"
#include <commdlg.h>

#define ID_MODE0    100
#define ID_LIST     110
#define ID_CHOICE   111
#define ID_ADD      112
#define ID_REMOVE   113
#define ID_OPT0     120
#define ID_GAMMA    130
#define ID_HELP     140
#define ID_DEFAULTS 141
#define ID_STATE    142
#define ID_REPAIR   143
#define NEL(a) (int)(sizeof (a) / sizeof (a)[0])

static const struct { int rules; const WCHAR *label, *help; } k_mode[] = {
    { 1, L"Games without OpenGL and Direct3D (recommended)",
      L"Games that can use OpenGL or Direct3D see no 3dfx card and pick those. Games made only "
      L"for Glide get a Voodoo 3. (rules=1)" },
    { 0, L"All games",
      L"Every game finds a Voodoo 3. Games with several renderers may then pick Glide. (rules=0)" },
    { 2, L"No games",
      L"No game finds a 3dfx card, except those set to Show Glide in the list. (rules=2)" },
};

static const struct opt k_opt[] = {
    { F_GLIDE, "glide", "vsync", 1, 0, 1, L"Vsync",
      L"Waits for the screen refresh when the game asks for it. Off: more fps, possible tearing. "
      L"(vsync)" },
    { F_GLIDE, "glide", "bufs", 3, 2, 3, L"Triple buffering",
      L"The next frame starts without waiting for the screen to switch. Need for Speed II SE: "
      L"28.6 -> 40.4 fps. (bufs=3)" },
    { F_GLIDE, "glide", "dither", 1, 0, 0, L"Hardware dithering",
      L"A fine pattern instead of colour banding, when the game asks for it. (dither)" },
    { F_GLIDE, "glide", "log", 1, 0, 0, L"Log to GLIDE.LOG",
      L"Writes diagnostics to C:\\TRIDTEST\\GLIDE.LOG. (log)" },
};

static const struct { int v; const char *label; } k_gamma[] = {
    { 100, "1.0" }, { 130, "1.3 (Voodoo 3)" }, { 150, "1.5" }, { 170, "1.7 (3dfx demos)" }, { 200, "2.0" },
};
#define GAMMA_DEF 130

enum { AUTO, SHOW, HIDE };
static const char *const k_choice[] = { "Automatic", "Show Glide", "Hide Glide" };

struct game {
    char path[MAX_PATH];                /* klucz w INI: pełna ścieżka albo sama nazwa programu */
    char why[MAX_PATH + 16];            /* powód z [auto] */
    signed char found;                  /* wynik z [auto]: 1 widoczne, 0 ukryte, -1 jeszcze nie sprawdzany */
    BYTE choice, saved, gone;
};
#define MAX_GAMES 128
struct page {
    int n;
    struct game g[MAX_GAMES];
};

static struct page *page_of(HWND dlg) { return (struct page *)GetWindowLongA(dlg, DWL_USER); }

static void help(HWND dlg, const WCHAR *s) { set_text(GetDlgItem(dlg, ID_HELP), s); }
static void changed(HWND dlg) { SendMessageA(GetParent(dlg), PSM_CHANGED, (WPARAM)dlg, 0); }

/* -------------------------------------------------------------- lista gier */

static struct game *game_at(struct page *p, const char *path)
{
    struct game *g;
    int i;

    for (i = 0; i < p->n; i++)
        if (!p->g[i].gone && !lstrcmpiA(p->g[i].path, path))
            return &p->g[i];
    if (p->n == MAX_GAMES || lstrlenA(path) >= MAX_PATH)
        return NULL;
    g = &p->g[p->n++];
    ZeroMemory(g, sizeof *g);
    lstrcpyA(g->path, path);
    g->found = -1;
    return g;
}

static void load_section(struct page *p, const char *sec, int own)
{
    char *b = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 32768), *k, *v, *e, *next;
    struct game *g;

    if (!b)
        return;
    GetPrivateProfileSectionA(sec, b, 32767, GLIDE_INI);
    for (k = b; *k; k = next) {
        next = k + lstrlenA(k) + 1;
        for (v = k; *v && *v != '='; v++)
            ;
        if (*k == ';' || !*v)
            continue;
        for (e = v++; e > k && e[-1] == ' '; e--)
            ;
        *e = 0;
        while (*v == ' ')
            v++;
        if ((*v != '0' && *v != '1') || !(g = game_at(p, k)))
            continue;
        if (own)
            g->choice = g->saved = *v == '1' ? SHOW : HIDE;
        else {
            g->found = *v == '1';
            lstrcpynA(g->why, v[1] == ' ' ? v + 2 : "", sizeof g->why);
        }
    }
    HeapFree(GetProcessHeap(), 0, b);
}

static struct game *row_game(HWND dlg, int row)
{
    LVITEMA it;

    ZeroMemory(&it, sizeof it);
    it.mask = LVIF_PARAM;
    it.iItem = row;
    if (row < 0 || !ListView_GetItem(GetDlgItem(dlg, ID_LIST), &it))
        return NULL;
    return &page_of(dlg)->g[it.lParam];
}

static int mode_now(HWND dlg)
{
    int i;

    for (i = 1; i < NEL(k_mode); i++)
        if (IsDlgButtonChecked(dlg, ID_MODE0 + i) == BST_CHECKED)
            return k_mode[i].rules;
    return 1;
}

/* Kolumny „Glide” i „Why” przy obecnych ustawieniach strony. */
static void row_show(HWND dlg, int row)
{
    HWND lv = GetDlgItem(dlg, ID_LIST);
    struct game *g = row_game(dlg, row);
    int mode = mode_now(dlg), vis;
    char *why;

    if (!g)
        return;
    if (g->choice != AUTO)
        vis = g->choice == SHOW, why = "your choice";
    else if (mode != 1)
        vis = mode == 0, why = mode ? "no games" : "all games";
    else if (g->found < 0)
        vis = -1, why = "checked when it starts";
    else
        vis = g->found, why = g->why;
    ListView_SetItemText(lv, row, 1, vis < 0 ? "?" : vis ? "Shown" : "Hidden");
    ListView_SetItemText(lv, row, 2, why);
}

static void rows_show(HWND dlg)
{
    int i, n = ListView_GetItemCount(GetDlgItem(dlg, ID_LIST));

    for (i = 0; i < n; i++)
        row_show(dlg, i);
}

/* Najpierw nazwa programu, potem katalog, bo kolumna obcina koniec. */
static int row_add(HWND dlg, const struct game *g)
{
    char t[MAX_PATH + 24];
    const char *n = g->path + lstrlenA(g->path);
    LVITEMA it;
    int row;

    while (n > g->path && n[-1] != '\\')
        n--;
    lstrcpyA(t, n);
    lstrcatA(t, "  (");
    if (n == g->path)
        lstrcatA(t, "any folder");
    else
        lstrcpynA(t + lstrlenA(t), g->path, (int)(n - g->path));
    lstrcatA(t, ")");
    ZeroMemory(&it, sizeof it);
    it.mask = LVIF_TEXT | LVIF_PARAM;
    it.pszText = t;
    it.lParam = g - page_of(dlg)->g;
    row = ListView_InsertItem(GetDlgItem(dlg, ID_LIST), &it);
    row_show(dlg, row);
    return row;
}

static int row_selected(HWND dlg)
{
    return ListView_GetNextItem(GetDlgItem(dlg, ID_LIST), -1, LVNI_SELECTED);
}

static void selection(HWND dlg)
{
    struct game *g = row_game(dlg, row_selected(dlg));

    EnableWindow(GetDlgItem(dlg, ID_CHOICE), g != NULL);
    EnableWindow(GetDlgItem(dlg, ID_REMOVE), g != NULL);
    SendDlgItemMessageA(dlg, ID_CHOICE, CB_SETCURSEL, g ? g->choice : (WPARAM)-1, 0);
}

static void add_game(HWND dlg)
{
    HWND lv = GetDlgItem(dlg, ID_LIST);
    char path[MAX_PATH] = "";
    OPENFILENAMEA of;
    struct game *g;
    int i, n;

    ZeroMemory(&of, sizeof of);
    of.lStructSize = FIELD_OFFSET(OPENFILENAMEA, lpTemplateName) + sizeof of.lpTemplateName;   /* Win98: 76 B */
    of.hwndOwner = dlg;
    of.lpstrFilter = "Programs (*.exe)\0*.exe\0";
    of.lpstrFile = path;
    of.nMaxFile = sizeof path;
    of.lpstrTitle = "Add a game";
    of.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameA(&of) || !(g = game_at(page_of(dlg), path)))
        return;
    n = ListView_GetItemCount(lv);
    for (i = 0; i < n && row_game(dlg, i) != g; i++)
        ;
    if (i == n) {
        g->choice = SHOW;
        i = row_add(dlg, g);
        changed(dlg);
    }
    ListView_SetItemState(lv, i, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    ListView_EnsureVisible(lv, i, FALSE);
}

/* --------------------------------------------------------------- strona */

static void load_options(HWND dlg, int defaults)
{
    HWND cb = GetDlgItem(dlg, ID_GAMMA);
    int i, rules = 1, gamma = GAMMA_DEF, sel = -1;
    char t[32];

    if (!defaults) {
        rules = GetPrivateProfileIntA("glide", "rules", 1, GLIDE_INI);
        gamma = GetPrivateProfileIntA("glide", "gamma", GAMMA_DEF, GLIDE_INI);
    }
    for (i = 0; i < NEL(k_mode); i++)
        CheckDlgButton(dlg, ID_MODE0 + i, k_mode[i].rules == rules ? BST_CHECKED : BST_UNCHECKED);
    for (i = 0; i < NEL(k_opt); i++)
        CheckDlgButton(dlg, ID_OPT0 + i, (defaults ? k_opt[i].def == k_opt[i].on : opt_read(&k_opt[i]))
                                         ? BST_CHECKED : BST_UNCHECKED);
    SendMessageA(cb, CB_RESETCONTENT, 0, 0);
    for (i = 0; i <= NEL(k_gamma); i++) {
        int v = i < NEL(k_gamma) ? k_gamma[i].v : gamma, at;
        if (i == NEL(k_gamma)) {        /* wartość wpisana ręcznie */
            if (sel >= 0)
                break;
            wsprintfA(t, "%d.%02d (GLIDE.INI)", v / 100, v % 100);
        }
        at = (int)SendMessageA(cb, CB_ADDSTRING, 0, (LPARAM)(i < NEL(k_gamma) ? k_gamma[i].label : t));
        SendMessageA(cb, CB_SETITEMDATA, at, v);
        if (v == gamma)
            sel = at;
    }
    SendMessageA(cb, CB_SETCURSEL, sel, 0);
}

static void save(HWND dlg)
{
    struct page *p = page_of(dlg);
    HWND cb = GetDlgItem(dlg, ID_GAMMA);
    struct game *g;
    int i;

    ini_write(GLIDE_INI, "glide", "rules", mode_now(dlg), 1);
    for (i = 0; i < NEL(k_opt); i++)
        opt_write(&k_opt[i], IsDlgButtonChecked(dlg, ID_OPT0 + i) == BST_CHECKED);
    ini_write(GLIDE_INI, "glide", "gamma",
              (int)SendMessageA(cb, CB_GETITEMDATA, SendMessageA(cb, CB_GETCURSEL, 0, 0), 0), GAMMA_DEF);
    for (g = p->g; g < p->g + p->n; g++)
        if (g->gone) {
            WritePrivateProfileStringA("games", g->path, NULL, GLIDE_INI);
            WritePrivateProfileStringA("auto", g->path, NULL, GLIDE_INI);
        } else if (g->choice != g->saved) {
            WritePrivateProfileStringA("games", g->path, g->choice == AUTO ? NULL : g->choice == SHOW ? "1" : "0",
                                       GLIDE_INI);
            g->saved = g->choice;
        }
    WritePrivateProfileStringA(NULL, NULL, NULL, GLIDE_INI);    /* Win98 trzyma INI w pamięci */
}

static int same_file(const char *a, const char *b)
{
    static BYTE x[4096], y[4096];
    HANDLE f = CreateFileA(a, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    HANDLE g = CreateFileA(b, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD n = 0, m = 0, i;
    int same = f != INVALID_HANDLE_VALUE && g != INVALID_HANDLE_VALUE;

    while (same) {
        same = ReadFile(f, x, sizeof x, &n, NULL) && ReadFile(g, y, sizeof y, &m, NULL) && n == m;
        for (i = 0; same && i < n; i++)
            same = x[i] == y[i];
        if (!n)
            break;
    }
    if (f != INVALID_HANDLE_VALUE)
        CloseHandle(f);
    if (g != INVALID_HANDLE_VALUE)
        CloseHandle(g);
    return same;
}

/* Biblioteka i: 0 brak wpisu z glide.reg albo pliku, na który wskazuje (ten trafia do own), 1 w porządku,
 * 2 w SYSTEM (plik sys) leży inny plik tej nazwy. Biorą go gry, które ładują bibliotekę bez ".DLL" albo z pełną
 * ścieżką, bo KnownDLLs wtedy nie działa (Carmageddon 2), a instalatory gier potrafią ten plik nadpisać. */
static int library(int i, char *own, char *sys)
{
    char v[64] = "";
    DWORD type, n = sizeof v - 1;
    HKEY k;

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "System\\CurrentControlSet\\Control\\SessionManager\\KnownDLLs", 0,
                      KEY_READ, &k))
        return 0;
    if (RegQueryValueExA(k, k_glide_lib[i], NULL, &type, (BYTE *)v, &n) || type != REG_SZ)
        v[0] = 0;
    RegCloseKey(k);
    if (!v[0] || !GetSystemDirectoryA(own, MAX_PATH - sizeof v - 1))
        return 0;
    wsprintfA(sys, "%s\\%s.DLL", own, k_glide_lib[i]);
    lstrcatA(own, "\\");
    lstrcatA(own, v);
    return GetFileAttributesA(own) == 0xFFFFFFFFu ? 0 : same_file(own, sys) ? 1 : 2;
}

static const WCHAR k_replaced[] = L"Another program replaced a Glide library in the system folder, so some games find "
                                  L"no 3dfx card. Repair library puts ours back.";

/* Napis o stanie albo w jego miejscu przycisk naprawy; zwraca stan najgorszej biblioteki. */
static int show_library(HWND dlg)
{
    char own[MAX_PATH], sys[MAX_PATH];
    int i, one, st = 1;

    for (i = 0; i < GLIDE_LIBS && st; i++)
        if ((one = library(i, own, sys)) != 1)
            st = one;
    set_text(GetDlgItem(dlg, ID_STATE), st ? L"Libraries installed." : L"Not installed: run SETUP.EXE.");
    ShowWindow(GetDlgItem(dlg, ID_STATE), st == 2 ? SW_HIDE : SW_SHOW);
    ShowWindow(GetDlgItem(dlg, ID_REPAIR), st == 2 ? SW_SHOW : SW_HIDE);
    return st;
}

/* Obcą bibliotekę zachowuje tam, gdzie SETUP.EXE, który oddaje ją przy odinstalowaniu. */
static void repair(HWND dlg)
{
    char own[MAX_PATH], sys[MAX_PATH], old[MAX_PATH];
    int i;

    for (i = 0; i < GLIDE_LIBS; i++) {
        if (library(i, own, sys) != 2)
            continue;
        lstrcpyA(old, own);
        lstrcpyA(old + lstrlenA(old) - 3, "OLD");
        if (file_has(sys, GLIDE_MARK) == 0)
            CopyFileA(sys, old, FALSE);
        SetFileAttributesA(sys, FILE_ATTRIBUTE_NORMAL);
        CopyFileA(own, sys, FALSE);
    }
    help(dlg, show_library(dlg) == 2 ? L"The library is in use or write protected. Close the game and try again."
                                     : L"Games find our card again.");
}

static void init(HWND dlg)
{
    static char *const head[] = { "Game", "Glide", "Why" };
    static const int part[] = { 47, 18, 35 };
    HWND lv = GetDlgItem(dlg, ID_LIST);
    struct page *p = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof *p);
    LVCOLUMNA c;
    RECT rc;
    int i;

    SetWindowLongA(dlg, DWL_USER, (LONG)p);
    load_options(dlg, 0);
    for (i = 0; i < NEL(k_choice); i++)
        SendDlgItemMessageA(dlg, ID_CHOICE, CB_ADDSTRING, 0, (LPARAM)k_choice[i]);
    ListView_SetExtendedListViewStyle(lv, LVS_EX_FULLROWSELECT);
    GetClientRect(lv, &rc);
    ZeroMemory(&c, sizeof c);
    c.mask = LVCF_TEXT | LVCF_WIDTH;
    for (i = 0; i < NEL(head); i++) {
        c.pszText = head[i];
        c.cx = (rc.right - GetSystemMetrics(SM_CXVSCROLL)) * part[i] / 100;
        ListView_InsertColumn(lv, i, &c);
    }
    if (p) {
        load_section(p, "auto", 0);
        load_section(p, "games", 1);
        for (i = 0; i < p->n; i++)
            row_add(dlg, &p->g[i]);
    }
    EnableWindow(GetDlgItem(dlg, ID_ADD), p != NULL);
    selection(dlg);
    if (show_library(dlg) == 2)                 /* opis dopiero po tym, który ustawi pierwszy fokus */
        PostMessageA(dlg, WM_APP, 0, 0);
}

static void command(HWND dlg, int id, int code)
{
    struct game *g = row_game(dlg, row_selected(dlg));

    if (id >= ID_MODE0 && id < ID_MODE0 + NEL(k_mode)) {
        if (code == BN_CLICKED) {
            rows_show(dlg);
            changed(dlg);
        }
        if (code == BN_CLICKED || code == BN_SETFOCUS)
            help(dlg, k_mode[id - ID_MODE0].help);
    } else if (id >= ID_OPT0 && id < ID_OPT0 + NEL(k_opt)) {
        if (code == BN_CLICKED)
            changed(dlg);
        if (code == BN_CLICKED || code == BN_SETFOCUS)
            help(dlg, k_opt[id - ID_OPT0].help);
    } else if (id == ID_GAMMA) {
        if (code == CBN_SELCHANGE)
            changed(dlg);
        if (code == CBN_SETFOCUS)
            help(dlg, L"Brightness curve a game starts with; higher is brighter. A game can set its own. (gamma)");
    } else if (id == ID_CHOICE) {
        if (code == CBN_SELCHANGE && g) {
            g->choice = (BYTE)SendDlgItemMessageA(dlg, ID_CHOICE, CB_GETCURSEL, 0, 0);
            row_show(dlg, row_selected(dlg));
            changed(dlg);
        }
        if (code == CBN_SETFOCUS)
            help(dlg, L"What the selected game sees. Show Glide and Hide Glide win over the setting at the top.");
    } else if (id == ID_ADD && code == BN_CLICKED) {
        help(dlg, L"Adds a game before its first start.");
        add_game(dlg);
    } else if (id == ID_REMOVE && code == BN_CLICKED && g) {
        help(dlg, L"The game comes back to the list, checked again, the next time it looks for Glide.");
        g->gone = 1;
        ListView_DeleteItem(GetDlgItem(dlg, ID_LIST), row_selected(dlg));
        selection(dlg);
        changed(dlg);
    } else if (id == ID_REPAIR && code == BN_CLICKED) {
        repair(dlg);
    } else if (id == ID_DEFAULTS && code == BN_CLICKED) {
        load_options(dlg, 1);
        rows_show(dlg);
        changed(dlg);
    }
}

INT_PTR CALLBACK glide_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp)
{
    const NMHDR *h = (const NMHDR *)lp;

    switch (msg) {
    case WM_INITDIALOG:
        init(dlg);
        return TRUE;
    case WM_APP:
        help(dlg, k_replaced);
        return TRUE;
    case WM_COMMAND:
        if (page_of(dlg))
            command(dlg, LOWORD(wp), HIWORD(wp));
        return TRUE;
    case WM_NOTIFY:
        if (h->idFrom == ID_LIST) {
            if (h->code == (UINT)LVN_ITEMCHANGED && page_of(dlg)
                && ((((const NMLISTVIEW *)lp)->uNewState ^ ((const NMLISTVIEW *)lp)->uOldState) & LVIS_SELECTED))
                selection(dlg);
            if (h->code == (UINT)NM_SETFOCUS)
                help(dlg, L"Programs that have looked for Glide. Select one to change what it sees from its next "
                          L"start. Settings: C:\\TRIDTEST\\GLIDE.INI");
        } else if (h->code == (UINT)PSN_APPLY) {
            if (page_of(dlg))
                save(dlg);
            SetWindowLongA(dlg, DWL_MSGRESULT, PSNRET_NOERROR);
            return TRUE;
        }
        return FALSE;
    case WM_DESTROY:
        if (page_of(dlg))
            HeapFree(GetProcessHeap(), 0, page_of(dlg));
        SetWindowLongA(dlg, DWL_USER, 0);
        return FALSE;
    }
    return FALSE;
}

LPCDLGTEMPLATE glide_template(void)
{
    static WORD tpl[1536];
    int i;

    tpl_begin(tpl, L"Glide");
    tpl_item(BS_GROUPBOX, 6, 4, 240, 47, NO_ID, CLS_BUTTON, L"Show a Voodoo 3 to");
    for (i = 0; i < NEL(k_mode); i++)
        tpl_item(BS_AUTORADIOBUTTON | BS_NOTIFY | (i ? 0 : WS_TABSTOP | WS_GROUP), 12, 15 + 11 * i, 228, 10,
                 ID_MODE0 + i, CLS_BUTTON, k_mode[i].label);
    tpl_item(BS_GROUPBOX | WS_GROUP, 6, 54, 240, 98, NO_ID, CLS_BUTTON, L"Games");
    tpl_class(LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_SORTASCENDING | WS_BORDER | WS_TABSTOP,
              12, 65, 228, 64, ID_LIST, L"SysListView32");
    tpl_item(SS_LEFT, 12, 136, 50, 8, NO_ID, CLS_STATIC, L"Selected game:");
    tpl_item(CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 64, 134, 74, 60, ID_CHOICE, CLS_COMBO, L"");
    tpl_item(BS_PUSHBUTTON | WS_TABSTOP, 144, 134, 46, 13, ID_ADD, CLS_BUTTON, L"&Add...");
    tpl_item(BS_PUSHBUTTON | WS_TABSTOP, 194, 134, 46, 13, ID_REMOVE, CLS_BUTTON, L"&Remove");
    tpl_item(BS_GROUPBOX, 6, 155, 114, 67, NO_ID, CLS_BUTTON, L"Options");
    for (i = 0; i < NEL(k_opt); i++)
        tpl_item(BS_AUTOCHECKBOX | BS_NOTIFY | WS_TABSTOP, 12, 165 + 10 * i, 102, 10, ID_OPT0 + i, CLS_BUTTON,
                 k_opt[i].label);
    tpl_item(SS_LEFT, 12, 208, 26, 8, NO_ID, CLS_STATIC, L"Gamma:");
    tpl_item(CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 40, 206, 74, 80, ID_GAMMA, CLS_COMBO, L"");
    tpl_item(BS_GROUPBOX, 126, 155, 120, 48, NO_ID, CLS_BUTTON, L"Description");
    tpl_item(SS_LEFT, 132, 164, 110, 37, ID_HELP, CLS_STATIC, L"");
    tpl_item(SS_LEFT, 126, 207, 58, 16, ID_STATE, CLS_STATIC, L"");
    tpl_item(BS_PUSHBUTTON | WS_TABSTOP, 126, 208, 56, 14, ID_REPAIR, CLS_BUTTON, L"Repair &library");
    tpl_item(BS_PUSHBUTTON | WS_TABSTOP, 186, 208, 60, 14, ID_DEFAULTS, CLS_BUTTON, L"&Defaults");
    return (LPCDLGTEMPLATE)tpl;
}
