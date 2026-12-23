/* Shared by SETUP.EXE and the "Glide" page (cfg/glidepg.c): is this file ours? */
#ifndef FILEHAS_H
#define FILEHAS_H

#define GLIDE_MARK "tridtest\\glide.ini"        /* our glide2x.dll names its settings file */

/* Does the file contain the text (ASCII, case ignored)? Our HAL proxy names
 * tri9910o.dll. 1 yes, 0 no, -1 no such file. */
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

#endif
