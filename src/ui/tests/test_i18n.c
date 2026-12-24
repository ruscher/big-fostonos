/* test_i18n.c — o catálogo de idioma do cartão (core/i18n.c): os textos viram formato de printf,
 * então só vale uma entrada com as mesmas conversões do texto embutido.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "core/i18n.h"
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static int fails;

int main(int argc, char **argv)
{
    static const struct { bf_str_t id; const char *text; bool applied; } rows[] = {
        { S_PERFM_PAUSED_LIST, "Parado agora: %s",   true },
        { S_PERFM_PAUSED_LIST, "100%% parado: %s",   true },
        { S_PERFM_PAUSED_LIST, "Parado",             false },
        { S_PERFM_PAUSED_LIST, "Parado: %d",         false },
        { S_PERFM_PAUSED_LIST, "Parado: %s %s",      false },
        { S_PERFM_PAUSED_LIST, "Parado: %s %n",      false },
        { S_PERFM_PAUSED_LIST, "Parado: %s %",       false },
        { S_PERFM_PAUSED_LIST, "Parado: %1$s",       false },
        { S_DEV_BATTERY,       "Carga: %d %%",       true },
        { S_DEV_BATTERY,       "Carga: %ld %%",      false },
        { S_DEV_BATTERY,       "Carga: %*d %%",      false },
        { S_DEV_BATTERY,       "Carga: %d %",        false },
        { S_APP_TV,            "Televisão",          true },
        { S_APP_TV,            "Televisão %s",       false },
        { S_APP_TV,            "Televisão % n",      false },
    };
    char path[512];
    snprintf(path, sizeof path, "%s/catalogo.txt", argc > 1 ? argv[1] : ".");
    for(size_t i = 0; i < sizeof rows / sizeof rows[0]; i++) {
        i18n_set_lang(LANG_EN);                 /* a troca de idioma larga o catálogo anterior */
        i18n_set_lang(LANG_PT);
        const char *builtin = tr(rows[i].id);
        FILE *f = fopen(path, "w");
        if(!f) { perror(path); return 1; }
        fprintf(f, "%s = %s\n", i18n_key(rows[i].id), rows[i].text);
        fclose(f);
        int n = i18n_load_catalog(path);
        const char *want = rows[i].applied ? rows[i].text : builtin;
        if(n != rows[i].applied || strcmp(tr(rows[i].id), want)) {
            printf("FALHOU \"%s\": %d entrada(s), texto \"%s\"\n", rows[i].text, n, tr(rows[i].id));
            fails++;
        }
    }
    printf("i18n: %s\n", fails ? "FALHOU" : "ok");
    return fails != 0;
}
