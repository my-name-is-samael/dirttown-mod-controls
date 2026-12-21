// mod_i18n.h: translations for the mods' texts (shared by Mod Controls and Mod Settings; a mod never includes it).
// The game's language is read from the game's settings.machine.toml (language = "fr"; empty = the system's language).
// Every mod keeps its texts in   mods/<mod>/lang/<language>.txt   as lines   key = text   ("\n" is a new line, # starts a comment).
// en.txt holds the source of every text; another language only needs the keys it translates. A text is looked up in the game's
// language, then in en.txt, and a key found nowhere is shown as it is (so a mod can also pass plain English).
#pragma once
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
typedef struct { char mod[48]; int en; char* key; char* val; } I18Ent;
static I18Ent* i18_e; static int i18_n, i18_cap; static char i18_lang[16] = "en"; static DWORD i18_at; static char i18_exe[MAX_PATH];
static float i18_ui;   // the game's ui_scale / 100, 0 = unknown
static char i18_mods[32][48]; static int i18_nm;
static void I18_Unesc(char* s) { char* o = s; for (; *s; s++) { if (s[0] == '\\' && s[1] == 'n') { *o++ = '\n'; s++; } else *o++ = *s; } *o = 0; }
static void I18_Clear(void) { for (int i = 0; i < i18_n; i++) { free(i18_e[i].key); free(i18_e[i].val); } i18_n = 0; i18_nm = 0; }
static void I18_LoadFile(const char* mod, const char* lang, int isEn) {
    char path[MAX_PATH]; snprintf(path, sizeof path, "%s\\mods\\%s\\lang\\%s.txt", i18_exe, mod, lang);
    FILE* f = fopen(path, "rb"); if (!f) return; static char line[4000];
    while (fgets(line, sizeof line, f)) {
        int n = (int)strlen(line); while (n > 0 && (line[n-1] == '\r' || line[n-1] == '\n')) line[--n] = 0;
        char* p = line; if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB) p += 3;
        while (*p == ' ' || *p == '\t') p++; if (!*p || *p == '#') continue;
        char* eq = strchr(p, '='); if (!eq) continue; char* ke = eq; while (ke > p && (ke[-1] == ' ' || ke[-1] == '\t')) ke--; *ke = 0;
        char* v = eq + 1; while (*v == ' ') v++;
        if (i18_n == i18_cap) { i18_cap = i18_cap ? i18_cap * 2 : 256; i18_e = (I18Ent*)realloc(i18_e, i18_cap * sizeof(I18Ent)); }
        I18Ent* e = &i18_e[i18_n++]; strncpy(e->mod, mod, 47); e->mod[47] = 0; e->en = isEn; e->key = _strdup(p); e->val = _strdup(v); I18_Unesc(e->val);
    }
    fclose(f);
}
static void I18_LoadMod(const char* mod) {
    for (int i = 0; i < i18_nm; i++) if (!strcmp(i18_mods[i], mod)) return;
    if (i18_nm < 32) strncpy(i18_mods[i18_nm++], mod, 47);
    I18_LoadFile(mod, "en", 1); if (strcmp(i18_lang, "en")) I18_LoadFile(mod, i18_lang, 0);
}
// the language the game is set to: the most recently written settings.machine.toml under %APPDATA%/Dirt Town/<id>/
static void I18_Detect(void) {
    char root[MAX_PATH]; DWORD n = GetEnvironmentVariableA("APPDATA", root, sizeof root); if (!n || n > MAX_PATH - 40) return; strcat(root, "\\Dirt Town\\");
    char pat[MAX_PATH]; snprintf(pat, sizeof pat, "%s*", root); WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA(pat, &fd); if (h == INVALID_HANDLE_VALUE) return;
    FILETIME best = {0, 0}; char bestPath[MAX_PATH] = "";
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.') continue;
        char p[MAX_PATH]; snprintf(p, sizeof p, "%s%s\\settings.machine.toml", root, fd.cFileName); WIN32_FILE_ATTRIBUTE_DATA d;
        if (GetFileAttributesExA(p, GetFileExInfoStandard, &d) && CompareFileTime(&d.ftLastWriteTime, &best) > 0) { best = d.ftLastWriteTime; strcpy(bestPath, p); }
    } while (FindNextFileA(h, &fd));
    FindClose(h); if (!bestPath[0]) return;
    FILE* f = fopen(bestPath, "r"); if (!f) return; char line[300]; char lang[16] = ""; int haveLang = 0;
    while (fgets(line, sizeof line, f)) {
        char* p = line; while (*p == ' ') p++;
        if (!strncmp(p, "ui_scale", 8)) { char* q = strchr(p, '='); if (q) { float v = (float)atof(q + 1); if (v >= 50 && v <= 400) i18_ui = v / 100.0f; } }
        if (!strncmp(p, "language", 8)) { char* q = strchr(p, '"'); if (!q) continue; q++; char* e = strchr(q, '"'); if (!e) continue; *e = 0;
            int k = 0; for (; q[k] && k < 15; k++) lang[k] = (char)tolower((unsigned char)q[k]); lang[k] = 0; haveLang = 1; }
    }
    fclose(f);
    if (haveLang && !lang[0]) { wchar_t w[32]; if (GetUserDefaultLocaleName(w, 32)) { lang[0] = (char)tolower((unsigned char)w[0]); lang[1] = (char)tolower((unsigned char)w[1]); lang[2] = 0; } }   // empty = the system's language
    if (lang[0]) strcpy(i18_lang, lang);
}
static void I18_Init(void) { char* sl; GetModuleFileNameA(NULL, i18_exe, MAX_PATH); sl = strrchr(i18_exe, '\\'); if (sl) *sl = 0; I18_Detect(); }
static void I18_Refresh(void) { DWORD now = GetTickCount(); if (now - i18_at > 2000) { i18_at = now; char old[16]; strcpy(old, i18_lang); I18_Detect(); if (strcmp(old, i18_lang)) I18_Clear(); } }
// the text of a key: the game's language, else en.txt, else NULL
static const char* I18_Find(const char* mod, const char* key) {
    if (!key || !key[0]) return NULL; I18_Refresh(); I18_LoadMod(mod);
    const char* en = NULL;
    for (int i = 0; i < i18_n; i++) if (!strcmp(i18_e[i].mod, mod) && !strcmp(i18_e[i].key, key)) { if (!i18_e[i].en) return i18_e[i].val; en = i18_e[i].val; }
    return en;
}
// the text of a key, or the key itself when no file has it (so plain English passed by a mod stays as it is)
static const char* I18_Tr(const char* mod, const char* key) {
    if (!key || !key[0]) { I18_Refresh(); return key; }
    const char* t = I18_Find(mod, key); return t ? t : key;
}
