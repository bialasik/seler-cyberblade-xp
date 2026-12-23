/*
 * scan PLIK...    na Macu: co apiscan.h znajdzie w plikach gry (docs-pl/43, sekcja 3), tak jak rules.c na Tecrze.
 *   cc -O2 -o build/scan scan.c
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include "../apiscan.h"

int main(int argc, char **argv)
{
    static const char *const what[] = { "-", "Direct3D", "OpenGL" };
    int i, k, ids, r;

    for (i = 1; i < argc; i++) {
        FILE *f = fopen(argv[i], "rb");
        const char *name = strrchr(argv[i], '/') ? strrchr(argv[i], '/') + 1 : argv[i];
        char low[64];
        unsigned char *b;
        unsigned iid[16], at = 0;
        long n;

        if (!f || fseek(f, 0, SEEK_END) || (n = ftell(f)) <= 0 || !(b = malloc((size_t)n)))
            continue;
        rewind(f);
        for (k = 0; k < 63 && name[k]; k++)
            low[k] = (char)tolower((unsigned char)name[k]);
        low[k] = 0;
        n = (long)fread(b, 1, (size_t)n, f);
        fclose(f);
        for (ids = 0; (r = api_scan(b, (unsigned)n, &at)) == API_IID; at++)
            if (ids < 16)
                iid[ids++] = at;
        if (!r && ids) {
            for (k = 0; k < ids; k++)
                if (!(iid[k] = api_va(b, (unsigned)n, iid[k])))
                    r = API_D3D;
            if (!r && api_refs(b, (unsigned)n, iid, ids))
                r = API_D3D;
        }
        printf("%-9s %2d identyfikatorów  %s%s\n", what[r], ids, argv[i], api_scan_skip(low) ? "  (pomijany)" : "");
        free(b);
    }
    return 0;
}
