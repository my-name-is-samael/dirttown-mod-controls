// Mod Controls 1.1.1: shared keys for mods. See mod_controls.h.
// - MC_Register(control): called by a mod (any thread; the table is locked). Keys come from mod_configs/mod_controls.ini
//   ("mod.id = Mouse2" for keyboard and mouse, "mod.id.pad = X (tap)" for the gamepad); a control the file does not know is
//   appended with its defaults and a comment line.
// - Each frame: for every control whose is_active says yes, a key or pad button that went down calls on_press. Only while the
//   game's window is in front. Two active controls on the same key: the one registered first wins, the log says so once.
// - The file is read again about once a second, so a saved edit counts at once.
// - The game's Controls page gets a "MODS" accordion at the bottom of its list (drawn inside the game's own ImGui window);
//   the game's controls HUD gets a row per active control.
#include <windows.h>
#include <intrin.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include "modloader.h"
#include "imgui.h"
#include "imgui_internal.h"
#define MC_LIBRARY 1
#include "mod_controls.h"
#include "mod_i18n.h"
#define TR(mod, s) I18_Tr((mod), (s))
#define MOD "mod_controls"
#define MAXC 128
#define MAXK 4
typedef struct { int vk; int ctrl, alt, shift; } KeyChord;
typedef struct { int mask; int tap; } PadChord;
typedef struct {
    char modTitle[56], mod[48], id[48], full[100], label[80], desc[200], cat[40], deflt[48], key[96], dpad[48], pad[96];
    void (*press)(void*); int (*active)(void*); void* user; int hud;
    KeyChord ch[MAXK]; int nch; int wasDown;
    PadChord pc[MAXK]; int npc; int pcWas[MAXK]; DWORD pcSince[MAXK];
    int warnedK, warnedP; volatile int held;
} Ctl;
static const MLApi* ml;
static Ctl g_c[MAXC]; static int g_n;
static CRITICAL_SECTION g_cs;
static char g_path[MAX_PATH], g_cachePath[MAX_PATH]; static FILETIME g_mt; static DWORD g_lastCheck;

static int Ieq(const char* a, const char* b) { for (; *a && *b; a++, b++) if (tolower((uint8_t)*a) != tolower((uint8_t)*b)) return 0; return *a == *b; }
static int IeqN(const char* a, const char* b, int n) { for (int i = 0; i < n; i++) if (tolower((uint8_t)a[i]) != tolower((uint8_t)b[i])) return 0; return 1; }
static void Trim(char* s) { int n = (int)strlen(s); while (n > 0 && (s[n-1] == ' ' || s[n-1] == '\r' || s[n-1] == '\n' || s[n-1] == '\t')) s[--n] = 0; }
static int VkOfName(const char* s) {
    int n = (int)strlen(s);
    if (n == 1) { char c = s[0]; if (isalnum((uint8_t)c)) return toupper((uint8_t)c); SHORT v = VkKeyScanA(c); return v == -1 ? 0 : (v & 0xFF); }
    if ((s[0] == 'F' || s[0] == 'f') && n <= 3 && isdigit((uint8_t)s[1])) { int k = atoi(s + 1); if (k >= 1 && k <= 24) return VK_F1 + k - 1; }
    static const struct { const char* n; int vk; } T[] = {
        {"PageUp",VK_PRIOR},{"PgUp",VK_PRIOR},{"PageDown",VK_NEXT},{"PgDn",VK_NEXT},{"Home",VK_HOME},{"End",VK_END},{"Insert",VK_INSERT},{"Delete",VK_DELETE},
        {"Up",VK_UP},{"Down",VK_DOWN},{"Left",VK_LEFT},{"Right",VK_RIGHT},{"Space",VK_SPACE},{"Tab",VK_TAB},{"Enter",VK_RETURN},{"Backspace",VK_BACK},{"Escape",VK_ESCAPE},
        {"Shift",VK_SHIFT},{"LShift",VK_LSHIFT},{"RShift",VK_RSHIFT},{"Ctrl",VK_CONTROL},{"LCtrl",VK_LCONTROL},{"RCtrl",VK_RCONTROL},{"Alt",VK_MENU},{"Mouse1",VK_LBUTTON},{"LMB",VK_LBUTTON},{"Mouse2",VK_RBUTTON},{"RMB",VK_RBUTTON},{"Mouse3",VK_MBUTTON},{"MMB",VK_MBUTTON},{"Mouse4",VK_XBUTTON1},{"Mouse5",VK_XBUTTON2},
        {"Numpad0",VK_NUMPAD0},{"Numpad1",VK_NUMPAD1},{"Numpad2",VK_NUMPAD2},{"Numpad3",VK_NUMPAD3},{"Numpad4",VK_NUMPAD4},{"Numpad5",VK_NUMPAD5},{"Numpad6",VK_NUMPAD6},{"Numpad7",VK_NUMPAD7},{"Numpad8",VK_NUMPAD8},{"Numpad9",VK_NUMPAD9},
    };
    for (size_t i = 0; i < sizeof T / sizeof T[0]; i++) if (Ieq(s, T[i].n)) return T[i].vk;
    return 0;
}
static void Parse(Ctl* c) {   // "Up or O", "Ctrl+G", "none"
    c->nch = 0; char buf[96]; strncpy(buf, c->key, sizeof buf - 1); buf[sizeof buf - 1] = 0;
    char* p = buf;
    while (*p && c->nch < MAXK) {
        char* e = strstr(p, " or "); char part[64]; int len = e ? (int)(e - p) : (int)strlen(p); if (len > 63) len = 63; memcpy(part, p, len); part[len] = 0;
        KeyChord ch = {0}; char* q = part; while (*q == ' ') q++;
        for (;;) { if (IeqN(q, "ctrl+", 5)) { ch.ctrl = 1; q += 5; } else if (IeqN(q, "alt+", 4)) { ch.alt = 1; q += 4; } else if (IeqN(q, "shift+", 6)) { ch.shift = 1; q += 6; } else break; }
        int l2 = (int)strlen(q); while (l2 > 0 && q[l2 - 1] == ' ') q[--l2] = 0;
        if (!Ieq(q, "none") && *q) { ch.vk = VkOfName(q); if (ch.vk) c->ch[c->nch++] = ch; }
        if (!e) break; p = e + 4;
    }
}
// ---- gamepad (XInput): the same buttons the game names
static const struct { const char* n; int mask; } kPad[] = {
    {"A",0x1000},{"B",0x2000},{"X",0x4000},{"Y",0x8000},{"LB",0x100},{"RB",0x200},{"LT",0x10000},{"RT",0x20000},{"Back",0x20},{"Start",0x10},
    {"LS click",0x40},{"RS click",0x80},{"d-pad up",1},{"d-pad down",2},{"d-pad left",4},{"d-pad right",8} };
static void ParsePad(Ctl* c) {   // "X (tap)", "LB or RB", "none"
    c->npc = 0; char buf[96]; strncpy(buf, c->pad, sizeof buf - 1); buf[sizeof buf - 1] = 0;
    char* p = buf;
    while (*p && c->npc < MAXK) {
        char* e = strstr(p, " or "); char part[64]; int len = e ? (int)(e - p) : (int)strlen(p); if (len > 63) len = 63; memcpy(part, p, len); part[len] = 0;
        char* q = part; while (*q == ' ') q++; int tap = 0;
        char* t = strstr(q, "(tap)"); if (t) { tap = 1; *t = 0; }
        int l2 = (int)strlen(q); while (l2 > 0 && q[l2 - 1] == ' ') q[--l2] = 0;
        for (size_t i = 0; i < sizeof kPad / sizeof kPad[0]; i++) if (Ieq(q, kPad[i].n)) { c->pc[c->npc].mask = kPad[i].mask; c->pc[c->npc].tap = tap; c->npc++; break; }
        if (!e) break; p = e + 4;
    }
}
typedef struct { DWORD pkt; WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; } XIState;
typedef DWORD (WINAPI *XIGet)(DWORD, XIState*);
static XIGet g_xi; static int g_padMask;
static int GameInFront(void) { HWND w = GetForegroundWindow(); if (!w) return 0; DWORD pid = 0; GetWindowThreadProcessId(w, &pid); return pid == GetCurrentProcessId(); }
static DWORD g_padAct, g_kbAct;   // when a gamepad / the keyboard and mouse were last used: the device the player is on now
static int UsingPad(void) { return g_padAct && (!g_kbAct || (LONG)(g_padAct - g_kbAct) > 0); }
static void PollPad(void) {
    static int tried; if (!tried) { tried = 1; const char* names[] = { "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll" }; for (int i = 0; i < 3 && !g_xi; i++) { HMODULE m = LoadLibraryA(names[i]); if (m) g_xi = (XIGet)GetProcAddress(m, "XInputGetState"); } }
    g_padMask = 0; if (!g_xi) return;
    for (DWORD u = 0; u < 4; u++) { XIState s; if (g_xi(u, &s) == 0) { g_padMask = s.buttons; if (s.lt > 60) g_padMask |= 0x10000; if (s.rt > 60) g_padMask |= 0x20000;
        static WORD pb; static BYTE pl, pr; static int first = 1;
        bool stick = abs(s.lx) > 12000 || abs(s.ly) > 12000 || abs(s.rx) > 12000 || abs(s.ry) > 12000;
        if (!first && (s.buttons != pb || abs((int)s.lt - pl) > 20 || abs((int)s.rt - pr) > 20 || stick)) g_padAct = GetTickCount() | 1;
        first = 0; pb = s.buttons; pl = s.lt; pr = s.rt; break; } }
    if (GameInFront()) {   // keyboard or mouse: a key or button down, or the cursor moved
        static POINT lp; POINT cp; GetCursorPos(&cp); bool k = cp.x != lp.x || cp.y != lp.y; lp = cp;
        for (int v = 1; v < 255 && !k; v++) if (v != VK_SHIFT && v != VK_CONTROL && v != VK_MENU && (GetAsyncKeyState(v) & 0x8000)) k = true;
        if (k) g_kbAct = GetTickCount() | 1;
    }
}
static int Down(const KeyChord* h) {
    if (!(GetAsyncKeyState(h->vk) & 0x8000)) return 0;
    int ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0, alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0, sh = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    int isCtrl = h->vk == VK_CONTROL || h->vk == VK_LCONTROL || h->vk == VK_RCONTROL, isAlt = h->vk == VK_MENU, isShift = h->vk == VK_SHIFT || h->vk == VK_LSHIFT || h->vk == VK_RSHIFT;
    if ((!isCtrl && h->ctrl != ctrl) || (!isAlt && h->alt != alt)) return 0;      // a key without Ctrl/Alt does not fire while one is held
    if (h->shift && !sh && !isShift) return 0;
    return 1;
}

// ---- the ini
static void PadName(const Ctl* c, char* out, int n) { snprintf(out, n, "%s.pad", c->full); }
static void ReadIni(void) {   // lock held
    FILE* f = fopen(g_path, "r"); if (!f) return;
    char line[400];
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
        char* eq = strchr(line, '='); if (!eq) continue;
        *eq = 0; char* name = line; char* val = eq + 1; while (*name == ' ') name++; Trim(name); while (*val == ' ') val++; Trim(val);
        for (int i = 0; i < g_n; i++) {
            Ctl* c = &g_c[i]; char pn[110]; PadName(c, pn, sizeof pn);
            if (Ieq(c->full, name) && strcmp(c->key, val)) { strncpy(c->key, val, sizeof c->key - 1); Parse(c); ml->Log(MOD, "%s = %s", c->full, c->key[0] ? c->key : "none"); }
            else if (Ieq(pn, name) && strcmp(c->pad, val)) { strncpy(c->pad, val, sizeof c->pad - 1); ParsePad(c); ml->Log(MOD, "%s = %s", pn, c->pad[0] ? c->pad : "none"); }
        }
    }
    fclose(f);
}
static int IniHas(const char* name) {
    FILE* f = fopen(g_path, "r"); if (!f) return 0; char line[400]; int has = 0;
    while (fgets(line, sizeof line, f)) { if (line[0] == '#') continue; char* eq = strchr(line, '='); if (!eq) continue; *eq = 0; char* n = line; while (*n == ' ') n++; Trim(n); if (Ieq(n, name)) { has = 1; break; } }
    fclose(f); return has;
}
static void Stamp(void) { WIN32_FILE_ATTRIBUTE_DATA d; if (GetFileAttributesExA(g_path, GetFileExInfoStandard, &d)) g_mt = d.ftLastWriteTime; }
static void AppendIni(const Ctl* c, int addKey, int addPad) {
    int fresh = GetFileAttributesA(g_path) == INVALID_FILE_ATTRIBUTES;
    FILE* f = fopen(g_path, "a"); if (!f) return;
    if (fresh) fprintf(f, "# Mod Controls: the keys that mods add. Change a key after the = and save; it counts within a second.\n# Keyboard and mouse: a letter or digit, F1..F24, PageUp, PageDown, Home, End, Insert, Delete, Up, Down, Left, Right, Space, Tab, Enter, Backspace,\n#   Mouse1..Mouse5 (Mouse2 = right button), Numpad0..Numpad9, with Ctrl+ Alt+ Shift+ in front, 'Up or O' for two keys, 'none' for off.\n# Gamepad (lines ending in .pad): A B X Y LB RB LT RT Back Start, 'LS click', 'RS click', 'd-pad up' / down / left / right; add ' (tap)' to fire on a short press.\n");
    fprintf(f, "\n# %s (%s): %s\n", TR(c->mod, c->label), c->cat, TR(c->mod, c->desc));
    if (addKey) fprintf(f, "%s = %s\n", c->full, c->key);
    if (addPad) fprintf(f, "%s.pad = %s\n", c->full, c->pad);
    fclose(f); Stamp();
}
static void RewriteIni(const char* name, const char* val) {   // lock held: the line "name = ..." gets the new value (added when missing)
    FILE* f = fopen(g_path, "r"); static char buf[200000]; size_t n = 0; if (f) { n = fread(buf, 1, sizeof buf - 1, f); fclose(f); } buf[n] = 0;
    FILE* o = fopen(g_path, "w"); if (!o) return;
    int found = 0; char* p = buf;
    while (*p) {
        char* e = strchr(p, '\n'); size_t len = e ? (size_t)(e - p) : strlen(p);
        char line[400]; size_t cl = len < 399 ? len : 399; memcpy(line, p, cl); line[cl] = 0;
        int done = 0;
        if (line[0] != '#') { char t2[400]; strcpy(t2, line); char* eq = strchr(t2, '='); if (eq) { *eq = 0; char* nm = t2; while (*nm == ' ') nm++; Trim(nm); if (Ieq(nm, name)) { fprintf(o, "%s = %s\n", name, val); done = 1; found = 1; } } }
        if (!done) { fwrite(p, 1, len, o); fputc('\n', o); }
        if (!e) break; p = e + 1;
    }
    if (!found) fprintf(o, "%s = %s\n", name, val);
    fclose(o); Stamp();
}
static void SetSpec(int idx, int col, const char* val) {   // lock held; col 0 = keyboard and mouse, 1 = gamepad
    Ctl* c = &g_c[idx]; char name[110];
    if (col == 0) { strncpy(c->key, val, sizeof c->key - 1); c->key[sizeof c->key - 1] = 0; Parse(c); snprintf(name, sizeof name, "%s", c->full); }
    else { strncpy(c->pad, val, sizeof c->pad - 1); c->pad[sizeof c->pad - 1] = 0; ParsePad(c); PadName(c, name, sizeof name); }
    RewriteIni(name, val[0] ? val : "none");
    ml->Log(MOD, "%s = %s (set in the Controls page)", name, val[0] ? val : "none");
}

static char g_exeDir[MAX_PATH];
static void ModTitle(const char* mod, char* out, int n) {   // the mod's own name from its mod.toml; else the folder name in capitals per word
    char path[MAX_PATH]; snprintf(path, sizeof path, "%s\\mods\\%s\\mod.toml", g_exeDir, mod); out[0] = 0;
    FILE* f = fopen(path, "r");
    if (f) { char line[300]; while (fgets(line, sizeof line, f)) { char* p = line; while (*p == ' ') p++; if (strncmp(p, "name", 4)) continue; p += 4; while (*p == ' ') p++; if (*p != '=') continue; p++; while (*p == ' ' || *p == '"') p++; char* e = p + strlen(p); while (e > p && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == '"' || e[-1] == ' ')) e--; int l = (int)(e - p); if (l > 0 && l < n) { memcpy(out, p, l); out[l] = 0; } break; } fclose(f); }
    if (!out[0]) { int j = 0, up = 1; for (const char* q = mod; *q && j < n - 1; q++) { if (*q == '_') { out[j++] = ' '; up = 1; } else { out[j++] = up ? (char)toupper((uint8_t)*q) : *q; up = 0; } } out[j] = 0; }
}

// ---- API
extern "C" __declspec(dllexport) int MC_Register(const MCControl* ci) {
    if (!ci || !ci->mod || !ci->id || !ml) return 0;
    EnterCriticalSection(&g_cs);
    char full[100]; snprintf(full, sizeof full, "%s.%s", ci->mod, ci->id);
    for (int i = 0; i < g_n; i++) if (Ieq(g_c[i].full, full)) {   // again: already in. A mod the loader has reloaded brings new callbacks
        g_c[i].press = ci->on_press; g_c[i].active = ci->is_active; g_c[i].user = ci->user; g_c[i].hud = ci->hud; LeaveCriticalSection(&g_cs); return 1; }
    if (g_n >= MAXC) { LeaveCriticalSection(&g_cs); ml->Log(MOD, "too many controls: %s refused", full); return 0; }
    Ctl* c = &g_c[g_n]; memset(c, 0, sizeof *c);
    ModTitle(ci->mod, c->modTitle, sizeof c->modTitle); strncpy(c->mod, ci->mod, 47); strncpy(c->id, ci->id, 47); strncpy(c->full, full, 99);
    strncpy(c->label, ci->label ? ci->label : ci->id, 79); strncpy(c->desc, ci->description ? ci->description : "", 199); strncpy(c->cat, ci->category ? ci->category : "MODS", 39);
    strncpy(c->deflt, ci->default_key ? ci->default_key : "none", 47); strncpy(c->key, c->deflt, 95);
    strncpy(c->dpad, ci->default_pad && !Ieq(ci->default_pad, "none") ? ci->default_pad : "", 47); strncpy(c->pad, c->dpad, 95);
    c->press = ci->on_press; c->active = ci->is_active; c->user = ci->user; c->hud = ci->hud;
    char pn[110]; PadName(c, pn, sizeof pn);
    int hadK = IniHas(full), hadP = IniHas(pn); g_n++;
    { int last = -1; for (int i = 0; i < g_n - 1; i++) if (Ieq(g_c[i].mod, ci->mod)) last = i;   // a mod's controls stay together in the page
      if (last >= 0 && last < g_n - 2) { Ctl tmp = *c; memmove(&g_c[last + 2], &g_c[last + 1], (g_n - 2 - last) * sizeof(Ctl)); g_c[last + 1] = tmp; c = &g_c[last + 1]; } }
    if (!hadK || (!hadP && c->dpad[0])) AppendIni(c, !hadK, !hadP && c->dpad[0]);
    if (hadK || hadP) ReadIni();
    Parse(c); ParsePad(c);
    for (int i = 0; i < g_n - 1; i++) if (g_c[i].nch && c->nch && Ieq(g_c[i].key, c->key) && Ieq(g_c[i].cat, c->cat)) ml->Log(MOD, "note: %s and %s share the key %s in %s; when both are active, %s wins", c->full, g_c[i].full, c->key, c->cat, g_c[i].full);
    ml->Log(MOD, "registered %s \"%s\" (%s), key %s, pad %s%s", full, c->label, c->cat, c->key, c->pad[0] ? c->pad : "none", (hadK || hadP) ? " (from the ini)" : " (defaults, written to the ini)");
    LeaveCriticalSection(&g_cs);
    return 1;
}
extern "C" __declspec(dllexport) int MC_Held(const char* mod, const char* id) {   // the key or button is down now and the control is active
    char full[100]; snprintf(full, sizeof full, "%s.%s", mod, id); int h = 0;
    EnterCriticalSection(&g_cs); for (int i = 0; i < g_n; i++) if (Ieq(g_c[i].full, full)) { h = g_c[i].held; break; } LeaveCriticalSection(&g_cs); return h;
}
extern "C" __declspec(dllexport) int MC_KeyName(const char* mod, const char* id, char* out, int n) {
    char full[100]; snprintf(full, sizeof full, "%s.%s", mod, id); if (n > 0) out[0] = 0; int ok = 0;
    EnterCriticalSection(&g_cs);
    for (int i = 0; i < g_n; i++) if (Ieq(g_c[i].full, full)) { if (n > 0) { strncpy(out, g_c[i].key, n - 1); out[n - 1] = 0; if (Ieq(out, "none")) out[0] = 0; } ok = 1; break; }
    LeaveCriticalSection(&g_cs); return ok;
}

// ---- the game's controls HUD (the key widget: tool keys, machine levers, Get off...). One function, exe+0x132F610, builds its row list on its stack
// (rsp+0xF0: {items, count, capacity}) and draws it. exe+0x131C8A0(rows, label, label_len, std::string* key) adds a row with one key chip (the string
// is moved from; layout: ptr, len, 16 byte buffer). The active controls are added at two places, so that they show wherever the player is:
//   on foot      +0x132F93C  call 0x301C0, after the tool's rows and before the general ones (so that the list is not empty when it is drawn)
//   in a machine +0x13306C9  call 0x13884A0, after the machine's levers and before "Get off"
// rsp+0x68 at those places is the kind of machine driven, 0 on foot.
#define RVA_ADDROW 0x131C8A0u
#define RVA_HUD_FOOT 0x132F93Cu
#define RVA_HUD_FOOT_FN 0x301C0u
#define RVA_HUD_MACHINE 0x13306C9u
#define RVA_HUD_MACHINE_FN 0x13884A0u
typedef void (*AddRowFn)(void* rows, const char* label, size_t len, void* key);
static AddRowFn g_addRow;
typedef void* (*PassFn)(void*, void*, void*, void*);
static PassFn g_origFoot, g_origMachine;
typedef struct { char* p; size_t n; char buf[16]; } GStr;
static void ShowKey(const char* spec, char* out, int n) {   // "Up or O" -> "Up"; Mouse2 -> RMB
    char t[96]; strncpy(t, spec, sizeof t - 1); t[sizeof t - 1] = 0; char* o = strstr(t, " or "); if (o) *o = 0;
    char* base = t; char pre[24] = ""; for (char* q = t; *q; q++) if (*q == '+') { base = q + 1; }
    if (base != t) { int l = (int)(base - t); if (l > 23) l = 23; memcpy(pre, t, l); pre[l] = 0; }
    const char* nm = base; if (Ieq(base, "Mouse1")) nm = "LMB"; else if (Ieq(base, "Mouse2")) nm = "RMB"; else if (Ieq(base, "Mouse3")) nm = "MMB";
    snprintf(out, n, "%s%s", pre, nm);
}
static void HudRows(void* rows) {
    __try {
        EnterCriticalSection(&g_cs);
        struct { const char* l; char k[24]; } add[16]; int na = 0; int gamepad = UsingPad();   // a control with no binding on the device in use is not shown
        for (int i = 0; i < g_n && na < 16; i++) {
            Ctl* c = &g_c[i]; if (!(c->hud & 1) || !(gamepad ? c->npc : c->nch)) continue;
            int act = 1; if (c->active) { __try { act = c->active(c->user); } __except (EXCEPTION_EXECUTE_HANDLER) { act = 0; } }
            if (!act) continue;
            add[na].l = TR(c->mod, c->label);
            if (gamepad) { char t[96]; strncpy(t, c->pad, sizeof t - 1); t[sizeof t - 1] = 0; char* o = strstr(t, " or "); if (o) *o = 0; char* tp = strstr(t, " (tap)"); if (tp) *tp = 0; snprintf(add[na].k, sizeof add[na].k, "%s", t); }
            else ShowKey(c->key, add[na].k, sizeof add[na].k);
            na++;
        }
        LeaveCriticalSection(&g_cs);
        for (int i = 0; i < na; i++) {
            GStr s; s.p = s.buf; s.n = strlen(add[i].k); memset(s.buf, 0, sizeof s.buf); memcpy(s.buf, add[i].k, s.n > 15 ? 15 : s.n); if (s.n > 15) s.n = 15;
            g_addRow(rows, add[i].l, strlen(add[i].l), &s);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { static int f; if (!f++) ml->Log(MOD, "fault adding rows to the controls HUD"); }
}
static void* HudFoot(void* a, void* b, void* c, void* d) {
    uint8_t* rsp = (uint8_t*)_AddressOfReturnAddress() + 8;            // the game's rsp at the call
    void* r = g_origFoot(a, b, c, d);
    if (!rsp[0x68]) HudRows(rsp + 0xF0);
    return r;
}
static void* HudMachine(void* a, void* b, void* c, void* d) {
    uint8_t* rsp = (uint8_t*)_AddressOfReturnAddress() + 8;
    void* r = g_origMachine(a, b, c, d);
    if (rsp[0x68]) HudRows(rsp + 0xF0);
    return r;
}

// ---- rebinding from the Controls page
static const char* NameOfVk(int vk, char* tmp) {
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) { tmp[0] = (char)vk; tmp[1] = 0; return tmp; }
    if (vk >= VK_F1 && vk <= VK_F24) { sprintf(tmp, "F%d", vk - VK_F1 + 1); return tmp; }
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) { sprintf(tmp, "Numpad%d", vk - VK_NUMPAD0); return tmp; }
    switch (vk) { case VK_PRIOR: return "PageUp"; case VK_NEXT: return "PageDown"; case VK_HOME: return "Home"; case VK_END: return "End"; case VK_INSERT: return "Insert"; case VK_DELETE: return "Delete";
        case VK_UP: return "Up"; case VK_DOWN: return "Down"; case VK_LEFT: return "Left"; case VK_RIGHT: return "Right"; case VK_SPACE: return "Space"; case VK_TAB: return "Tab"; case VK_RETURN: return "Enter"; case VK_BACK: return "Backspace";
        case VK_LBUTTON: return "Mouse1"; case VK_RBUTTON: return "Mouse2"; case VK_MBUTTON: return "Mouse3"; case VK_XBUTTON1: return "Mouse4"; case VK_XBUTTON2: return "Mouse5"; }
    return 0;
}
static ImGuiContext* g_ctx;
static char g_modSeen[8];
static int g_capIdx = -1, g_capCol, g_capEnt, g_armed;     // control being rebound, its column, the entry replaced (-1 = a new one); armed once everything is released
static DWORD g_captureAt;
static void StartCapture(int i, int col, int ent) { g_modSeen[0] = 0; g_capIdx = i; g_capCol = col; g_capEnt = ent; g_armed = 0; g_captureAt = GetTickCount(); }
// a binding is "A or B or C": split into fields, one per entry
static int SplitSpec(const char* spec, char ent[MAXK][64]) {
    int n = 0; char buf[100]; strncpy(buf, spec, sizeof buf - 1); buf[sizeof buf - 1] = 0; if (!buf[0] || Ieq(buf, "none")) return 0;
    char* p = buf;
    while (*p && n < MAXK) { char* e = strstr(p, " or "); int len = e ? (int)(e - p) : (int)strlen(p); if (len > 63) len = 63; memcpy(ent[n], p, len); ent[n][len] = 0; if (ent[n][0]) n++; if (!e) break; p = e + 4; }
    return n;
}
static void JoinSpec(char ent[MAXK][64], int n, char* out, int outn) { out[0] = 0; for (int i = 0; i < n; i++) { if (i) strncat(out, " or ", outn - strlen(out) - 1); strncat(out, ent[i], outn - strlen(out) - 1); } }
static void RemoveEntry(int idx, int col, int ent) {   // lock held
    Ctl* c = &g_c[idx]; char e[MAXK][64]; int n = SplitSpec(col == 0 ? c->key : c->pad, e);
    if (ent < n) { for (int i = ent; i < n - 1; i++) strcpy(e[i], e[i + 1]); n--; }
    char out[200]; JoinSpec(e, n, out, sizeof out); SetSpec(idx, col, out);
}
static int g_swallow;   // a click that ended a capture must not start the next one
static void Commit(int col, const char* spec) {   // lock held
    g_swallow = 1;
    Ctl* c = &g_c[g_capIdx]; char e[MAXK][64]; int n = SplitSpec(col == 0 ? c->key : c->pad, e);
    int dup = 0; for (int i = 0; i < n; i++) if (Ieq(e[i], spec) && i != g_capEnt) dup = 1;
    if (!dup) { if (g_capEnt >= 0 && g_capEnt < n) strncpy(e[g_capEnt], spec, 63); else if (n < MAXK) strncpy(e[n++], spec, 63); }
    char out[200]; JoinSpec(e, n, out, sizeof out); SetSpec(g_capIdx, col, out); g_capIdx = -1;
}
static void CaptureStep(void) {   // lock held
    if (g_capIdx < 0) return;
    PollPad();
    int any = g_padMask != 0; if (!any) for (int v = 1; v < 255; v++) if (GetAsyncKeyState(v) & 0x8000) { any = 1; break; }
    if (!g_armed) { if (!any) g_armed = 1; return; }
    if (GetTickCount() - g_captureAt > 10000) { g_capIdx = -1; return; }
    if (GetAsyncKeyState(VK_ESCAPE) & 0x8000) { g_capIdx = -1; return; }
    if (g_capCol == 1) {
        for (size_t i = 0; i < sizeof kPad / sizeof kPad[0]; i++) if (g_padMask & kPad[i].mask) { ml->Log(MOD, "pad capture: %s (mask 0x%X, xinput %s)", kPad[i].n, g_padMask, g_xi ? "loaded" : "missing"); Commit(1, kPad[i].n); return; }
        static DWORD lastLog; if (GetTickCount() - lastLog > 3000) { lastLog = GetTickCount(); ml->Log(MOD, "pad capture waiting: mask 0x%X, xinput %s", g_padMask, g_xi ? "loaded" : "missing"); }
        return;
    }
    if (!any && g_modSeen[0]) { Commit(0, g_modSeen); g_modSeen[0] = 0; return; }   // a modifier pressed and released alone is the binding
    int ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0, alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0, sh = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    if (ctrl + alt + sh == 1) strcpy(g_modSeen, ctrl ? "Ctrl" : alt ? "Alt" : "Shift");
    for (int v = 1; v < 255; v++) {   // 1 = the left button: a binding like any other (the click that started the capture was released first)
        if (v == VK_SHIFT || v == VK_CONTROL || v == VK_MENU || v == VK_LSHIFT || v == VK_RSHIFT || v == VK_LCONTROL || v == VK_RCONTROL || v == VK_LMENU || v == VK_RMENU) continue;
        if (!(GetAsyncKeyState(v) & 0x8000)) continue;
        char tmp[16]; const char* nm = NameOfVk(v, tmp); if (!nm) continue;
        char spec[64]; snprintf(spec, sizeof spec, "%s%s%s%s", ctrl ? "Ctrl+" : "", alt ? "Alt+" : "", sh ? "Shift+" : "", nm);
        g_modSeen[0] = 0; Commit(0, spec); return;
    }
}

// ---- Dear ImGui: the context, allocator and fonts. They are handed out in the frame event (in a game session); for the main menu, where there
// is no frame event, the first session writes where the game keeps them to mods\mod_controls\imgui_cache.txt and later runs read it back.
static ImFont *g_fBold, *g_fReg, *g_fMono, *g_fMonoB; static float g_S = 1.0f; static bool g_open, g_allocSet;
static unsigned g_cCtx, g_cAlloc, g_cFree; static int g_cacheOk, g_cacheBuiltin;
// Where the game of the supported build (game id 8bc760ee0dcf) keeps its ImGui context pointer and allocator (found by disassembly); used when
// there is no cache file yet, so the main menu works from the very first start. The cache file, written in a game session, overrides them.
#define DEF_CTX_RVA   0x22BA728u
#define DEF_ALLOC_RVA 0x182B970u
#define DEF_FREE_RVA  0x182B960u
static void LoadCache(void) {
    FILE* f = fopen(g_cachePath, "r");
    if (f) {
        unsigned a = 0, b = 0, c = 0; if (fscanf(f, "ctx=%x alloc=%x free=%x", &a, &b, &c) == 3 && a && b && c) { g_cCtx = a; g_cAlloc = b; g_cFree = c; g_cacheOk = 1; }
        fclose(f);
    }
    if (!g_cacheOk && ml->version >= 3 && ml->game_id && !strcmp(ml->game_id, "8bc760ee0dcf")) { g_cCtx = DEF_CTX_RVA; g_cAlloc = DEF_ALLOC_RVA; g_cFree = DEF_FREE_RVA; g_cacheOk = 1; g_cacheBuiltin = 1; }
}
static void WriteCache(const MLImGui& g) {
    uint8_t* base = ml->game; IMAGE_DOS_HEADER* dh = (IMAGE_DOS_HEADER*)base; IMAGE_NT_HEADERS64* nt = (IMAGE_NT_HEADERS64*)(base + dh->e_lfanew);
    size_t imgSize = nt->OptionalHeader.SizeOfImage; IMAGE_SECTION_HEADER* sh = IMAGE_FIRST_SECTION(nt);
    unsigned ctxRva = 0; int hits = 0;
    for (int s = 0; s < nt->FileHeader.NumberOfSections; s++) {
        if (!(sh[s].Characteristics & IMAGE_SCN_MEM_WRITE)) continue;
        uint8_t* b = base + sh[s].VirtualAddress; size_t n = sh[s].Misc.VirtualSize & ~(size_t)7;
        for (size_t o = 0; o < n; o += 8) if (*(void**)(b + o) == g.context) { if (!hits) ctxRva = (unsigned)(sh[s].VirtualAddress + o); hits++; }
    }
    uint8_t* a = (uint8_t*)g.alloc; uint8_t* fr = (uint8_t*)g.free;
    int inImg = a >= base && a < base + imgSize && fr >= base && fr < base + imgSize;
    ml->Log(MOD, "ImGui context %p found %d time(s) in the exe's data (first at +0x%X); alloc %p free %p user %p%s", g.context, hits, ctxRva, g.alloc, g.free, g.user, inImg ? "" : " (not in the exe)");
    if (hits && inImg && !g.user) { FILE* f = fopen(g_cachePath, "w"); if (f) { fprintf(f, "ctx=0x%X alloc=0x%X free=0x%X\n", ctxRva, (unsigned)(a - base), (unsigned)(fr - base)); fclose(f); ml->Log(MOD, "saved to %s for the main menu", g_cachePath); } }
}
static void FindFonts(void) {   // without the loader's list: by name in the context's atlas
    ImFontAtlas* at = ImGui::GetIO().Fonts; if (!at) return;
    for (int i = 0; i < at->Fonts.Size; i++) {
        ImFont* f = at->Fonts[i]; if (!f || f->Sources.Size < 1) continue;
        const char* nm = f->Sources[0]->Name;
        if (!g_fBold && strstr(nm, "Bold") && !strstr(nm, "Courier")) g_fBold = f;
        else if (!g_fReg && strstr(nm, "Regular") && !strstr(nm, "Courier")) g_fReg = f;
        else if (!g_fMono && strstr(nm, "Courier") && !strstr(nm, "Bold")) g_fMono = f;
        else if (!g_fMonoB && strstr(nm, "Courier") && strstr(nm, "Bold")) g_fMonoB = f;
    }
    if (!g_fReg) g_fReg = ImGui::GetFont(); if (!g_fBold) g_fBold = g_fReg; if (!g_fMono) g_fMono = g_fReg; if (!g_fMonoB) g_fMonoB = g_fMono;
}
static void CacheImGui(void) {   // frame event
    MLImGui g; if (!ml->ImGui || !ml->ImGui(&g) || !g.context) return;
    if (!g_allocSet) { ImGui::SetAllocatorFunctions((ImGuiMemAllocFunc)g.alloc, (ImGuiMemFreeFunc)g.free, g.user); g_allocSet = true; }
    ImGui::SetCurrentContext((ImGuiContext*)g.context); g_ctx = (ImGuiContext*)g.context;
    g_fBold = (ImFont*)g.font_bold; g_fReg = (ImFont*)g.font_regular; g_fMono = (ImFont*)g.font_mono; g_fMonoB = (ImFont*)g.font_mono_bold; g_S = g.scale > 0.1f ? g.scale : 1.0f;
    static bool written; if (!written) { written = true; WriteCache(g); }
}
static bool EnsureCtx(void) {   // from the game's own draw code (the Controls page)
    if (g_ctx) return true;
    if (!g_cacheOk) return false;
    uint8_t* base = ml->game; void* p = *(void**)(base + g_cCtx); if (!p) return false;
    if (!g_allocSet) { ImGui::SetAllocatorFunctions((ImGuiMemAllocFunc)(base + g_cAlloc), (ImGuiMemFreeFunc)(base + g_cFree), 0); g_allocSet = true; }
    ImGui::SetCurrentContext((ImGuiContext*)p); g_ctx = (ImGuiContext*)p; FindFonts();
    ml->Log(MOD, "ImGui context taken from the exe's data (main menu): %p", p);
    return true;
}

// ---- the accordion
typedef uint64_t (*Fn6)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
static Fn6 g_footerOrig;
static int WrapText(ImFont* f, float size, float wrap, const char* text, char lines[][200], int maxl) {
    int nl = 0; char cur[200] = ""; const char* p = text;
    while (*p && nl < maxl) {
        char word[100]; int wl = 0; while (*p && *p != ' ' && wl < 99) word[wl++] = *p++; word[wl] = 0; while (*p == ' ') p++;
        char cand[300]; snprintf(cand, sizeof cand, "%s%s%s", cur, cur[0] ? " " : "", word);
        if (cur[0] && f->CalcTextSizeA(size, 1e9f, 0, cand).x > wrap) { strncpy(lines[nl++], cur, 199); strncpy(cur, word, 199); } else strncpy(cur, cand, 199);
    }
    if (cur[0] && nl < maxl) strncpy(lines[nl++], cur, 199);
    return nl;
}
static void IconPlus(ImDrawList* dl, ImVec2 c, float r, ImU32 col) { dl->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x + r, c.y), col, 1.5f); dl->AddLine(ImVec2(c.x, c.y - r), ImVec2(c.x, c.y + r), col, 1.5f); }
static void IconCross(ImDrawList* dl, ImVec2 c, float r, ImU32 col) { dl->AddLine(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), col, 1.5f); dl->AddLine(ImVec2(c.x - r, c.y + r), ImVec2(c.x + r, c.y - r), col, 1.5f); }
static void IconReset(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {   // the game's reset icon, measured on its 100% capture: a "U" (two stems and a half circle below), arrowhead on the right stem. r = the half width (5 px at 100%)
    const float st = r * 0.30f, sl = r * 1.0f;                                 // stroke, length of the stems above the arc's centre
    ImVec2 ac(c.x, c.y + r * 0.1f);
    dl->PathLineTo(ImVec2(ac.x - r, ac.y - sl)); dl->PathLineTo(ImVec2(ac.x - r, ac.y));
    dl->PathArcTo(ac, r, 3.14159f, 0.0f, 16); dl->PathLineTo(ImVec2(ac.x + r, ac.y - sl)); dl->PathStroke(col, 0, st);
    dl->AddTriangleFilled(ImVec2(ac.x + r - r * 0.55f, ac.y - sl + r * 0.05f), ImVec2(ac.x + r + r * 0.75f, ac.y - sl + r * 0.05f), ImVec2(ac.x + r + r * 0.1f, ac.y - sl - r * 0.55f), col);
}
static void Accordion(void) {
    if (!EnsureCtx() || !g_fBold || !g_fReg) return;
    ImGui::SetCurrentContext(g_ctx);
    EnterCriticalSection(&g_cs);
    if (g_n == 0) { LeaveCriticalSection(&g_cs); return; }
    CaptureStep();
    if (g_swallow && !(GetAsyncKeyState(VK_LBUTTON) & 0x8000)) g_swallow = 0;
    ImVec2 ds = ImGui::GetIO().DisplaySize; I18_Tr(MOD, ""); const float S = i18_ui > 0.1f ? i18_ui : ((g_S > 0.1f && g_S != 1.0f) ? g_S : (ds.y > 100 ? ds.y / 1080.0f : 1.0f));   // the game's UI scale (ui_scale in its settings, 100 = 1.0)
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 ink = IM_COL32(43, 33, 23, 255), soft = IM_COL32(112, 102, 82, 255), faint = IM_COL32(150, 138, 110, 255), red = IM_COL32(179, 58, 43, 255);
    const ImU32 fill = IM_COL32(238, 229, 196, 255), line = IM_COL32(197, 183, 144, 255), rule = IM_COL32(222, 211, 178, 255), under = IM_COL32(181, 166, 127, 255);
    ImVec2 p0 = ImGui::GetCursorScreenPos(); const float W = ImGui::GetContentRegionAvail().x;
    p0.y += 10 * S; const float H = 46 * S;
    ImGui::SetCursorScreenPos(p0);
    if (ImGui::InvisibleButton("##modacc", ImVec2(W, H))) g_open = !g_open;
    bool hot = ImGui::IsItemHovered();
    const float lx = p0.x + 46 * S, kbX = p0.x + W * 0.285f, padX = p0.x + W * 0.50f, cellW = W * 0.135f;
    const float lsz = 15.5f * S, dsz = 10.8f * S, wrapW = kbX - lx - 16 * S, fieldH = 31 * S, fieldGap = 3 * S;
    static char lines[MAXC][4][200]; static int nl[MAXC]; static float rowH[MAXC]; static char ents[MAXC][2][MAXK][64]; static int ne[MAXC][2];
    float bodyH = 0;
    if (g_open) {
        char lastCat[48] = "";
        for (int i = 0; i < g_n; i++) {
            Ctl* c = &g_c[i]; if (strcmp(lastCat, c->mod)) { strncpy(lastCat, c->mod, 47); bodyH += 22 * S; }
            nl[i] = c->desc[0] ? WrapText(g_fReg, dsz, wrapW, TR(c->mod, c->desc), lines[i], 4) : 0;
            int mx = 1; for (int col = 0; col < 2; col++) { ne[i][col] = SplitSpec(col == 0 ? c->key : c->pad, ents[i][col]); int shown = ne[i][col] + ((g_capIdx == i && g_capCol == col && g_capEnt < 0) ? 1 : 0); if (shown > mx) mx = shown; }
            float left = 6 * S + lsz + 3 * S + nl[i] * (dsz + 1.4f * S) + 8 * S, right = 8 * S + mx * (fieldH + fieldGap) + 4 * S;
            rowH[i] = left > right ? left : right; if (rowH[i] < 46 * S) rowH[i] = 46 * S;
            bodyH += rowH[i];
        }
        bodyH += 4 * S;
    }
    dl->AddRectFilled(p0, ImVec2(p0.x + W, p0.y + H + bodyH), fill);
    dl->AddRect(p0, ImVec2(p0.x + W, p0.y + H + bodyH), line, 0, 0, 2.0f);
    float ax = p0.x + 24 * S, ay = p0.y + H * 0.5f, r = 3.6f * S;
    if (g_open) dl->AddTriangleFilled(ImVec2(ax - r, ay - r * 0.5f), ImVec2(ax + r, ay - r * 0.5f), ImVec2(ax, ay + r * 0.8f), ink);
    else dl->AddTriangleFilled(ImVec2(ax - r * 0.5f, ay - r), ImVec2(ax - r * 0.5f, ay + r), ImVec2(ax + r * 0.8f, ay), ink);
    const float tsz = 20 * S, csz = 10.6f * S, msz = 10.6f * S;
    float tx = lx; const char* title = TR(MOD, "mods.title");
    dl->AddText(g_fBold, tsz, ImVec2(tx, ay - tsz * 0.5f - 1 * S), ink, title);
    tx += g_fBold->CalcTextSizeA(tsz, 1e9f, 0, title).x + 12 * S;
    char cnt[48]; snprintf(cnt, sizeof cnt, TR(MOD, g_n == 1 ? "controls.one" : "controls.many"), g_n);
    dl->AddText(g_fReg, csz, ImVec2(tx, ay - csz * 0.5f + 2 * S), soft, cnt);
    tx += g_fReg->CalcTextSizeA(csz, 1e9f, 0, cnt).x + 16 * S;
    if (!g_open && g_fMono) {   // the summary line the game's headers have
        char sum[400] = ""; for (int i = 0; i < g_n; i++) { char k[160]; snprintf(k, sizeof k, "%s%s %s", i ? "   ·   " : "", TR(g_c[i].mod, g_c[i].label), g_c[i].key[0] ? g_c[i].key : TR(MOD, "none")); strncat(sum, k, sizeof sum - strlen(sum) - 1); }
        dl->PushClipRect(ImVec2(tx, p0.y), ImVec2(p0.x + W - 15 * S, p0.y + H), true);
        dl->AddText(g_fMono, msz, ImVec2(tx, ay - msz * 0.5f + 2 * S), soft, sum);
        dl->PopClipRect();
    }
    if (hot) dl->AddRect(ImVec2(p0.x + 14 * S, p0.y + 4.4f * S), ImVec2(p0.x + W - 14 * S, p0.y + H - 4.4f * S), red, 0, 0, 2.4f * S);   // hovered: the red frame of the game's own headers
    float y = p0.y + H;
    if (g_open) {
        char lastCat[48] = ""; ImFont* kf = g_fMono ? g_fMono : g_fReg; const float ksz = 14.7f * S, hit = 22 * S;
        for (int i = 0; i < g_n; i++) {
            Ctl* c = &g_c[i];
            if (strcmp(lastCat, c->mod)) { strncpy(lastCat, c->mod, 47); dl->AddText(g_fReg, 10.5f * S, ImVec2(lx, y + 6 * S), faint, (I18_Find(c->mod, "mod.name") ? I18_Find(c->mod, "mod.name") : c->modTitle)); y += 22 * S; }
            const float top = y, bot = y + rowH[i];
            dl->AddLine(ImVec2(lx - 12 * S, top), ImVec2(p0.x + W - 16 * S, top), rule);
            dl->AddText(g_fBold, lsz, ImVec2(lx, top + 6 * S), ink, TR(c->mod, c->label));
            for (int k = 0; k < nl[i]; k++) dl->AddText(g_fReg, dsz, ImVec2(lx, top + 6 * S + lsz + 3 * S + k * (dsz + 1.4f * S)), soft, lines[i][k]);
            bool rowHot = ImGui::IsMouseHoveringRect(ImVec2(p0.x, top), ImVec2(p0.x + W, bot), false) && (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) || ImGui::IsAnyItemActive());
            ImGui::PushID(i);
            for (int col = 0; col < 2; col++) {
                const float cx = col == 0 ? kbX : padX; const char* def = col == 0 ? c->deflt : c->dpad; const char* cur = col == 0 ? c->key : c->pad;
                const bool atDefault = !strcmp(cur, def);
                const bool capHere = g_capIdx == i && g_capCol == col;
                const int nfields = ne[i][col] + ((capHere && g_capEnt < 0) ? 1 : 0), drawn = nfields > 0 ? nfields : 1;
                ImGui::PushID(col);
                for (int k = 0; k < drawn; k++) {
                    const float cy = top + 8 * S + k * (fieldH + fieldGap);
                    const bool isNew = capHere && g_capEnt < 0 && k == ne[i][col];
                    const bool cap = capHere && (isNew || g_capEnt == k);
                    const bool empty = k >= ne[i][col];
                    ImGui::PushID(k);
                    ImGui::SetCursorScreenPos(ImVec2(cx, cy));
                    if (ImGui::InvisibleButton("##cell", ImVec2(cellW, fieldH)) && !g_swallow && !cap) StartCapture(i, col, empty ? -1 : k);
                    bool cellHot = ImGui::IsItemHovered();
                    char kt[100];
                    if (cap) snprintf(kt, sizeof kt, "%s", TR(MOD, "press_a_key")); else if (empty) snprintf(kt, sizeof kt, "—"); else { snprintf(kt, sizeof kt, "%s", ents[i][col][k]); char* t = strstr(kt, " (tap)"); if (t) *t = 0; }
                    dl->PushClipRect(ImVec2(cx, cy), ImVec2(cx + cellW, cy + fieldH), true);
                    dl->AddText(kf, ksz, ImVec2(cx + 5 * S, cy + (fieldH - ksz) * 0.5f), (cap || !empty) ? ink : faint, kt);
                    dl->PopClipRect();
                    if (cellHot || cap) dl->AddRect(ImVec2(cx, cy), ImVec2(cx + cellW, cy + fieldH), red, 0, 0, 2.6f * S); else dl->AddLine(ImVec2(cx, cy + fieldH - 1), ImVec2(cx + cellW, cy + fieldH - 1), under, 1.0f);
                    float bx = cx + cellW + 12 * S; const float by = cy + fieldH * 0.5f;
                    if (k == 0 && !atDefault) {   // the reset arrow: only while the binding differs from the default
                        ImGui::SetCursorScreenPos(ImVec2(bx - hit * 0.5f, by - hit * 0.5f));
                        if (ImGui::InvisibleButton("##rst", ImVec2(hit, hit)) && !g_swallow) { SetSpec(i, col, def); if (g_capIdx == i) g_capIdx = -1; }
                        bool h2 = ImGui::IsItemHovered();
                        IconReset(dl, ImVec2(bx, by), 5.0f * S, ink); if (h2) dl->AddRect(ImVec2(bx - hit * 0.5f, by - hit * 0.5f), ImVec2(bx + hit * 0.5f, by + hit * 0.5f), red, 0, 0, 2.2f * S);
                    }
                    if (!(k == 0 && !atDefault)) bx -= 0; bx += hit + 2 * S;
                    if (rowHot && !cap) {   // the small buttons the game shows on a hovered row
                        if (k == drawn - 1 && !empty && ne[i][col] < MAXK) {
                            ImGui::SetCursorScreenPos(ImVec2(bx - hit * 0.5f, by - hit * 0.5f));
                            if (ImGui::InvisibleButton("##add", ImVec2(hit, hit)) && !g_swallow) StartCapture(i, col, -1);
                            bool hp = ImGui::IsItemHovered(); IconPlus(dl, ImVec2(bx, by), 3.4f * S, hp ? ink : soft); if (hp) dl->AddRect(ImVec2(bx - hit * 0.5f, by - hit * 0.5f), ImVec2(bx + hit * 0.5f, by + hit * 0.5f), red, 0, 0, 2.2f * S);
                        }
                        bx += hit;
                        if (!empty) {
                            ImGui::SetCursorScreenPos(ImVec2(bx - hit * 0.5f, by - hit * 0.5f));
                            if (ImGui::InvisibleButton("##del", ImVec2(hit, hit)) && !g_swallow) { RemoveEntry(i, col, k); if (g_capIdx == i) g_capIdx = -1; }
                            bool hx = ImGui::IsItemHovered(); IconCross(dl, ImVec2(bx, by), 3.2f * S, hx ? ink : soft); if (hx) dl->AddRect(ImVec2(bx - hit * 0.5f, by - hit * 0.5f), ImVec2(bx + hit * 0.5f, by + hit * 0.5f), red, 0, 0, 2.2f * S);
                        }
                    }
                    ImGui::PopID();
                }
                ImGui::PopID();
            }
            ImGui::PopID();
            y = bot;
        }
        y += 4 * S;
    }
    ImGui::SetCursorScreenPos(ImVec2(p0.x, y));
    ImGui::Dummy(ImVec2(W, 8 * S));
    LeaveCriticalSection(&g_cs);
}
// The Controls list ends with the footer text "Dirt Town (id)", formatted by the snprintf call at +0x12A557C: the accordion goes right before it.
static uint64_t FooterHook(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f) {
    __try { Accordion(); } __except (EXCEPTION_EXECUTE_HANDLER) { static int fl; if (!fl++) ml->Log(MOD, "fault in the MODS accordion"); LeaveCriticalSection(&g_cs); }
    return g_footerOrig(a, b, c, d, e, f);
}

static void OnFrame(uintptr_t site) {
    (void)site;
    DWORD now = GetTickCount();
    CacheImGui();
    if (now - g_lastCheck > 1000) { g_lastCheck = now; WIN32_FILE_ATTRIBUTE_DATA d; if (GetFileAttributesExA(g_path, GetFileExInfoStandard, &d) && CompareFileTime(&d.ftLastWriteTime, &g_mt)) { g_mt = d.ftLastWriteTime; EnterCriticalSection(&g_cs); ReadIni(); LeaveCriticalSection(&g_cs); } }
    int front = GameInFront();
    PollPad();
    typedef struct { void (*f)(void*); void* u; } Call; Call calls[16]; int nc = 0;
    EnterCriticalSection(&g_cs);
    uint8_t claimedK[MAXC] = {0}, claimedP[MAXC] = {0};   // a key or button already used by an earlier active control this frame
    for (int i = 0; i < g_n; i++) {
        Ctl* c = &g_c[i]; int fireK = 0, fireP = 0;
        int down = 0; if (front) for (int k = 0; k < c->nch && !down; k++) down = Down(&c->ch[k]);
        fireK = down && !c->wasDown; c->wasDown = down;
        int padHeld = 0; if (front) for (int k = 0; k < c->npc; k++) if (!c->pc[k].tap && (g_padMask & c->pc[k].mask)) padHeld = 1;
        { int hv = down || padHeld; if (hv && c->active) { __try { hv = c->active(c->user); } __except (EXCEPTION_EXECUTE_HANDLER) { hv = 0; } } c->held = hv; }
        for (int k = 0; k < c->npc; k++) {
            int d = front && (g_padMask & c->pc[k].mask) != 0;
            if (c->pc[k].tap) { if (d && !c->pcWas[k]) c->pcSince[k] = now; if (!d && c->pcWas[k] && now - c->pcSince[k] < 350) fireP = 1; }
            else if (d && !c->pcWas[k]) fireP = 1;
            c->pcWas[k] = d;
        }
        if (!fireK && !fireP) continue;
        int act = 1; if (c->active) { __try { act = c->active(c->user); } __except (EXCEPTION_EXECUTE_HANDLER) { act = 0; } }
        if (!act) continue;
        if (fireK) for (int j = 0; j < i; j++) if (claimedK[j] && g_c[j].nch && Ieq(g_c[j].key, c->key)) { if (!c->warnedK) { c->warnedK = 1; ml->Log(MOD, "%s ignored: %s uses %s too and is active", c->full, g_c[j].full, c->key); } fireK = 0; break; }
        if (fireP) for (int j = 0; j < i; j++) if (claimedP[j] && g_c[j].npc && Ieq(g_c[j].pad, c->pad)) { if (!c->warnedP) { c->warnedP = 1; ml->Log(MOD, "%s ignored: %s uses %s too and is active", c->full, g_c[j].full, c->pad); } fireP = 0; break; }
        if (!fireK && !fireP) continue;
        if (fireK) claimedK[i] = 1; if (fireP) claimedP[i] = 1;
        if (c->press && nc < 16) { calls[nc].f = c->press; calls[nc].u = c->user; nc++; }
    }
    LeaveCriticalSection(&g_cs);
    for (int i = 0; i < nc; i++) __try { calls[i].f(calls[i].u); } __except (EXCEPTION_EXECUTE_HANDLER) { ml->Log(MOD, "a control's callback faulted"); }
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID r) {
    (void)h; (void)r;
    if (why != DLL_PROCESS_ATTACH) return TRUE;
    if (!(ml = MLBind())) return TRUE;
    I18_Init();
    InitializeCriticalSection(&g_cs);
    char exe[MAX_PATH]; GetModuleFileNameA(NULL, exe, MAX_PATH); char* sl = strrchr(exe, '\\'); if (sl) *sl = 0; strncpy(g_exeDir, exe, MAX_PATH - 1);
    snprintf(g_path, sizeof g_path, "%s\\mod_configs\\mod_controls.ini", exe); Stamp();
    snprintf(g_cachePath, sizeof g_cachePath, "%s\\mods\\mod_controls\\imgui_cache.txt", exe); LoadCache();
    ml->Subscribe(MOD, ML_FRAME, (void*)&OnFrame);
    if (ml->version >= 3 && ml->game_id && !strcmp(ml->game_id, "8bc760ee0dcf")) {
        g_addRow = (AddRowFn)((uint8_t*)ml->game + RVA_ADDROW);
        int hf = ml->HookCall(MOD, RVA_HUD_FOOT, RVA_HUD_FOOT_FN, (void*)&HudFoot, (void**)&g_origFoot) && g_origFoot;
        int hm = ml->HookCall(MOD, RVA_HUD_MACHINE, RVA_HUD_MACHINE_FN, (void*)&HudMachine, (void**)&g_origMachine) && g_origMachine;
        ml->Log(MOD, "controls HUD hooks: on foot %s, in a machine %s", hf ? "in" : "NOT in", hm ? "in" : "NOT in");
        if (ml->HookCall(MOD, 0x12A557Cu, 0x19C4140u, (void*)&FooterHook, (void**)&g_footerOrig) && g_footerOrig) ml->Log(MOD, "controls page hook in (before the footer, +0x12A557C)"); else { g_footerOrig = 0; ml->Log(MOD, "controls page hook NOT in: no MODS accordion"); }
    } else ml->Log(MOD, "not the known game build: no HUD rows, no accordion");
    ml->Log(MOD, "1.1.1 ready; keys in %s%s", g_path, g_cacheOk ? (g_cacheBuiltin ? "; ImGui addresses for the main menu: the built-in ones" : "; ImGui cache for the main menu found") : "");
    return TRUE;
}
