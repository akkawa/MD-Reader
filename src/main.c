/*
 * MD Reader - minimalist Markdown editor for Windows.
 * Pure C + Win32 + RichEdit (Msftedit.dll). No external dependencies.
 *
 * Opens the .md already formatted (Markdown -> RTF). The "Edit" button switches to
 * the raw, editable text ("View" switches back). Ctrl+O opens, Ctrl+S saves.
 */
#ifndef UNICODE
#define UNICODE
#endif
#define _WIN32_WINNT 0x0A00
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <richedit.h>
#include <commdlg.h>
#include <dlgs.h>
#include <shellapi.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <vssym32.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <ctype.h>
#include <math.h>
#include <wchar.h>
#include <wctype.h>
#include "../res/resource.h"
#include "../res/version.h"

#ifndef MSFTEDIT_CLASS
#define MSFTEDIT_CLASS L"RICHEDIT50W"
#endif

#define APP_NAME L"MD Reader"
#define PATHMAX 2048
enum { ID_TOGGLE = 101, ID_OPEN, ID_SAVE, ID_THEME, ID_FIND, ID_ABOUT, ID_BACK, ID_FORWARD, ID_EDIT = 200 };
enum { ENC_UTF8, ENC_UTF8BOM, ENC_UTF16, ENC_ANSI };

/* ------------------------------------------------------------------ */
/* global state                                                         */
/* ------------------------------------------------------------------ */
/* Visual styles are optional. Do not make UxTheme an import of the EXE. */
static struct {
  HMODULE module;
  HRESULT (WINAPI *set)(HWND, LPCWSTR, LPCWSTR);
  HTHEME (WINAPI *open)(HWND, LPCWSTR);
  HRESULT (WINAPI *color)(HTHEME, int, int, int, COLORREF *);
  HRESULT (WINAPI *close)(HTHEME);
} ux;

static void load_theme_api(void) {
  HMODULE module = LoadLibraryExW(L"uxtheme.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!module) return;
  ux.module = module;
  ux.set = (void *)GetProcAddress(module, "SetWindowTheme");
  ux.open = (void *)GetProcAddress(module, "OpenThemeData");
  ux.color = (void *)GetProcAddress(module, "GetThemeColor");
  ux.close = (void *)GetProcAddress(module, "CloseThemeData");
}

static void window_theme(HWND h, const wchar_t *style) {
  if (h && ux.set) ux.set(h, style, style && !*style ? L"" : NULL);
}

static BOOL dark;
static DWORD theme;
static HWND g_mainBar, g_sideBar, g_formatBar, g_status;
static BOOL darkControls, highContrast;
static int barHeight, buttonHeight, separatorSpace;
static int countStale=1;
static unsigned charCount;
/* Follow the user's Windows display language, not the input layout or region.
   Common dialogs supply their own localized controls. */
static int ui_ru;
static void set_ui_language(LANGID language) {
  ui_ru = PRIMARYLANGID(language) == LANG_RUSSIAN;
}
static const wchar_t *ui_text(const wchar_t *en, const wchar_t *ru) {
  return ui_ru ? ru : en;
}
static const wchar_t placementKey[]=L"Software\\MDReader";
static void save_position(HWND h) {
  WINDOWPLACEMENT p={0}; p.length=sizeof p;
  if (!GetWindowPlacement(h,&p)) return;
  RECT r=p.rcNormalPosition;
  int maxed=p.showCmd==SW_SHOWMAXIMIZED || (IsIconic(h) && (p.flags&WPF_RESTORETOMAXIMIZED));
  wchar_t buf[128];
  swprintf(buf,128,L"%ld,%ld,%ld,%ld,%d",r.left,r.top,r.right,r.bottom,maxed?3:1);
  RegSetKeyValueW(HKEY_CURRENT_USER,placementKey,L"Window",REG_SZ,buf,(DWORD)((wcslen(buf)+1)*sizeof(wchar_t)));
}
static void show_reader(HWND h,int show) {
  wchar_t buf[128]; DWORD size=sizeof buf;
  WINDOWPLACEMENT p={0}; p.length=sizeof p;
  RECT *r=&p.rcNormalPosition;
  int mode;
  if (RegGetValueW(HKEY_CURRENT_USER,placementKey,L"Window",RRF_RT_REG_SZ,NULL,buf,&size)==0 &&
      swscanf(buf,L"%ld,%ld,%ld,%ld,%d",&r->left,&r->top,&r->right,&r->bottom,&mode)==5 &&
      r->right>r->left && r->bottom>r->top && MonitorFromRect(r,MONITOR_DEFAULTTONULL)){
    p.showCmd=mode==3?SW_SHOWMAXIMIZED:SW_SHOWNORMAL;
    if(SetWindowPlacement(h,&p) && IsWindowVisible(h)) return;
  }
  ShowWindow(h,show);
}
static HINSTANCE g_inst;
static HWND g_wnd, g_re;
static HFONT g_fUi, g_fSmall, g_fIcon, g_fSymbol;
static HFONT g_fBold, g_fItalic, g_fStrike;
static int g_dpi = 96;
static wchar_t g_path[PATHMAX], g_dir[PATHMAX];
static wchar_t *g_src;              /* Markdown text (lines separated by \n) */
static int g_edit, g_dirty, g_loading, g_crlf = 1, g_enc = ENC_UTF8;
static int g_renderW, g_inSizeMove;
static WNDPROC g_reProc;
#ifndef SES_HIDEGRIDLINES
#define SES_HIDEGRIDLINES 0x00020000
#endif

#define S(x) MulDiv((x), g_dpi, 96)
#define MARGIN 30

/* ------------------------------------------------------------------ */
/* buffers                                                              */
/* ------------------------------------------------------------------ */
typedef struct { char *p; size_t n, cap; } Buf;
typedef struct { wchar_t *p; int n, cap; } WBuf;

static void oom(void) { MessageBoxW(NULL, ui_text(L"Out of memory.", L"Недостаточно памяти."), APP_NAME, MB_ICONERROR); ExitProcess(1); }

static void bgrow(Buf *b, size_t add) {
  if (b->n + add + 1 <= b->cap) return;
  size_t c = b->cap ? b->cap : (1 << 16);
  while (c < b->n + add + 1) c *= 2;
  char *np = (char *)realloc(b->p, c);
  if (!np) oom();
  b->p = np; b->cap = c;
}
static void bput(Buf *b, const char *s, size_t n) { bgrow(b, n); memcpy(b->p + b->n, s, n); b->n += n; b->p[b->n] = 0; }
static void bs(Buf *b, const char *s) { bput(b, s, strlen(s)); }
static void bf(Buf *b, const char *fmt, ...) {
  char t[256]; va_list a; va_start(a, fmt); int k = vsnprintf(t, sizeof t, fmt, a); va_end(a);
  if (k > 0) bput(b, t, (size_t)k < sizeof t ? (size_t)k : sizeof t - 1);
}
/* one UTF-16 character as RTF */
static void bch(Buf *b, wchar_t c) {
  char t[16];
  if (c == '\\' || c == '{' || c == '}') { t[0] = '\\'; t[1] = (char)c; bput(b, t, 2); }
  else if (c >= 0x20 && c < 0x80) { t[0] = (char)c; bput(b, t, 1); }
  else if (c == '\t') bs(b, "\\tab ");
  else if (c == 0xA0) bs(b, "\\~");
  else if (c < 0x20) return;
  else { int k = snprintf(t, sizeof t, "\\u%d?", (int)(short)c); bput(b, t, (size_t)k); }
}
static void bstr(Buf *b, const wchar_t *s, int n) { for (int i = 0; i < n; i++) bch(b, s[i]); }
static void bwz(Buf *b, const wchar_t *s) { bstr(b, s, (int)wcslen(s)); }
static void bcp(Buf *b, unsigned v) {
  if (v > 0x10FFFF || v == 0) v = 0xFFFD;
  if (v > 0xFFFF) { v -= 0x10000; bch(b, (wchar_t)(0xD800 + (v >> 10))); bch(b, (wchar_t)(0xDC00 + (v & 0x3FF))); }
  else bch(b, (wchar_t)v);
}

static void wput(WBuf *b, const wchar_t *s, int n) {
  if (b->n + n + 1 > b->cap) {
    int c = b->cap ? b->cap : 256;
    while (c < b->n + n + 1) c *= 2;
    wchar_t *np = (wchar_t *)realloc(b->p, (size_t)c * sizeof(wchar_t));
    if (!np) oom();
    b->p = np; b->cap = c;
  }
  if (n) memcpy(b->p + b->n, s, (size_t)n * sizeof(wchar_t));
  b->n += n; b->p[b->n] = 0;
}
static void wputc(WBuf *b, wchar_t c) { wput(b, &c, 1); }
static wchar_t *wdup(const wchar_t *s, int n) {
  wchar_t *d = (wchar_t *)malloc(((size_t)n + 1) * sizeof(wchar_t));
  if (!d) oom();
  if (n) memcpy(d, s, (size_t)n * sizeof(wchar_t));
  d[n] = 0; return d;
}

/* pair lists (references, footnotes, links, headings) */
typedef struct { wchar_t *a, *b; } Pair;
typedef struct { Pair *v; int n, cap; } PList;
static PList g_refs, g_foots, g_links, g_heads;

static void padd(PList *l, wchar_t *a, wchar_t *b) {
  if (l->n == l->cap) {
    l->cap = l->cap ? l->cap * 2 : 16;
    Pair *nv = (Pair *)realloc(l->v, (size_t)l->cap * sizeof(Pair));
    if (!nv) oom();
    l->v = nv;
  }
  l->v[l->n].a = a; l->v[l->n].b = b; l->n++;
}
static void pclear(PList *l) { for (int i = 0; i < l->n; i++) { free(l->v[i].a); free(l->v[i].b); } l->n = 0; }

/* ------------------------------------------------------------------ */
/* utilities                                                            */
/* ------------------------------------------------------------------ */
static int issp(wchar_t c) { return c == ' ' || c == '\t' || c == '\n'; }
static int isapunct(wchar_t c) { return c < 128 && ispunct((int)c); }

/* RTF -> visible text (to compare links/headings and detect empty paragraphs) */
static int rtf_plain(const char *p, size_t n, wchar_t *out, int max) {
  int k = 0, depth = 0, skip = -1;
  size_t i = 0;
  while (i < n && k < max) {
    char c = p[i];
    wchar_t ch = 0;
    if (c == '{') { depth++; i++; if (i + 1 < n && p[i] == '\\' && p[i + 1] == '*' && skip < 0) skip = depth; continue; }
    if (c == '}') { if (depth == skip) skip = -1; depth--; i++; continue; }
    if (c == '\r' || c == '\n') { i++; continue; }
    if (c == '\\') {
      i++;
      if (i >= n) break;
      char d = p[i];
      if (d == '\\' || d == '{' || d == '}') { ch = (wchar_t)d; i++; }
      else if (d == '~') { ch = 0xA0; i++; }
      else if (d == '\'') { i += 3; ch = '?'; }
      else if (isalpha((unsigned char)d)) {
        char w[16]; int wl = 0, neg = 0; long v = 0;
        while (i < n && isalpha((unsigned char)p[i])) { if (wl < 15) w[wl++] = p[i]; i++; }
        w[wl] = 0;
        if (i < n && p[i] == '-') { neg = 1; i++; }
        while (i < n && isdigit((unsigned char)p[i])) { v = v * 10 + (p[i] - '0'); i++; }
        if (i < n && p[i] == ' ') i++;
        if (!strcmp(w, "u")) { ch = (wchar_t)(neg ? -v : v); if (i < n && p[i] == '?') i++; }
        else if (!strcmp(w, "line") || !strcmp(w, "par") || !strcmp(w, "tab")) ch = ' ';
        else if (!strcmp(w, "pict")) { if (skip < 0) { out[k++] = 0xFFFC; skip = depth; } continue; }
        else continue;
      } else { i++; continue; }
    } else { ch = (wchar_t)(unsigned char)c; i++; }
    if (skip < 0 && ch) out[k++] = ch;
  }
  out[k] = 0;
  return k;
}
static int visible_empty(const char *p, size_t n) {
  wchar_t t[257]; int k = rtf_plain(p, n, t, 256);
  for (int i = 0; i < k; i++) if (!iswspace(t[i]) && t[i] != 0xA0) return 0;
  return 1;
}

static wchar_t *slugify(const wchar_t *p, int n) {
  WBuf b = {0};
  wput(&b, L"", 0);
  for (int i = 0; i < n; i++) {
    wchar_t c = p[i];
    CharLowerBuffW(&c, 1);              /* Unicode lowercase (independent of the C locale) */
    if ((c < 128 && (iswalnum(c) || c == '-' || c == '_')) || (c >= 128 && !iswspace(c) && !iswpunct(c) && c != 0xA0)) wputc(&b, c);
    else if (c == ' ') wputc(&b, '-');
  }
  return b.p;
}

static void url_decode(const wchar_t *u, int un, wchar_t *out, int cap) {
  out[0] = 0;
  if (un <= 0) return;
  int bl = WideCharToMultiByte(CP_UTF8, 0, u, un, NULL, 0, NULL, NULL);
  char *b = (char *)malloc((size_t)bl + 1);
  if (!b) return;
  WideCharToMultiByte(CP_UTF8, 0, u, un, b, bl, NULL, NULL);
  int k = 0;
  for (int i = 0; i < bl; i++) {
    if (b[i] == '%' && i + 2 < bl && isxdigit((unsigned char)b[i + 1]) && isxdigit((unsigned char)b[i + 2])) {
      char hx[3] = { b[i + 1], b[i + 2], 0 };
      b[k++] = (char)strtol(hx, NULL, 16); i += 2;
    } else b[k++] = b[i];
  }
  int wn = k ? MultiByteToWideChar(CP_UTF8, 0, b, k, out, cap - 1) : 0;
  out[wn] = 0;
  free(b);
}

static int has_scheme(const wchar_t *u, int un) {
  int k = 0;
  while (k < un && u[k] < 128 && (iswalnum(u[k]) || u[k] == '+' || u[k] == '-' || u[k] == '.')) k++;
  return k >= 2 && k < un && u[k] == ':' && iswalpha(u[0]);
}

/* local path (relative to the open .md) -> absolute path */
static int resolve_local(const wchar_t *u, int un, wchar_t *out, int cap) {
  static wchar_t dec[PATHMAX], full[PATHMAX * 2];
  if (un <= 0 || un >= PATHMAX - 1) return 0;
  if (has_scheme(u, un)) {
    if (un > 5 && !_wcsnicmp(u, L"file:", 5)) {
      u += 5; un -= 5;
      int s = 0; while (s < un && s < 3 && u[s] == '/') s++;
      u += s; un -= s;
    } else return 0;
  }
  url_decode(u, un, dec, PATHMAX);
  for (wchar_t *p = dec; *p; p++) if (*p == '/') *p = '\\';
  if ((dec[0] && dec[1] == ':') || (dec[0] == '\\' && dec[1] == '\\')) wcscpy(full, dec);
  else if (dec[0] == '\\') _snwprintf(full, PATHMAX * 2, L"%.2ls%ls", g_dir, dec);
  else _snwprintf(full, PATHMAX * 2, L"%ls\\%ls", g_dir[0] ? g_dir : L".", dec);
  full[PATHMAX * 2 - 1] = 0;
  DWORD k = GetFullPathNameW(full, (DWORD)cap, out, NULL);
  return k > 0 && k < (DWORD)cap;
}

static unsigned char *read_all(const wchar_t *path, DWORD *size, DWORD maxsz) {
  HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
  if (h == INVALID_HANDLE_VALUE) return NULL;
  LARGE_INTEGER sz;
  if (!GetFileSizeEx(h, &sz) || sz.QuadPart > maxsz) { CloseHandle(h); return NULL; }
  DWORD n = (DWORD)sz.QuadPart, got = 0;
  unsigned char *b = (unsigned char *)malloc((size_t)n + 4);
  if (!b) { CloseHandle(h); return NULL; }
  if (n && (!ReadFile(h, b, n, &got, NULL) || got != n)) { free(b); CloseHandle(h); return NULL; }
  CloseHandle(h);
  memset(b + n, 0, 4);
  *size = n;
  return b;
}

/* ------------------------------------------------------------------ */
/* Markdown -> RTF                                                      */
/* ------------------------------------------------------------------ */
typedef struct { const wchar_t *s; int n; } Sl;   /* line slice */

typedef struct {
  Buf o;
  int avail;                 /* usable width, in twips */
  int cur_li, at_start;
  int pending, markw, markf, markc; wchar_t mark[24];
  int tight, quote, depth, sb_next, inlink;
  int qli[8], qbars[8];      /* indent and bar color of each quote level */
  int last_row, last_bb, rowopen, nprefix;
} R;
#define QW 320               /* width of the quote bar column (twips) */
static int maxi(int a, int b) { return a > b ? a : b; }

static void inl(R *r, const wchar_t *s, int n);
static void blocks(R *r, Sl *L, int n, int li);

static int ind_of(Sl l) { int i = 0; while (i < l.n && l.s[i] == ' ') i++; return i; }
static int blank(Sl l) { return ind_of(l) == l.n; }
static Sl adv(Sl l, int k) { if (k > l.n) k = l.n; if (k < 0) k = 0; l.s += k; l.n -= k; return l; }
static Sl trim(Sl l) { while (l.n && l.s[0] == ' ') { l.s++; l.n--; } while (l.n && l.s[l.n - 1] == ' ') l.n--; return l; }
static int has_pipe(Sl l) { for (int i = 0; i < l.n; i++) if (l.s[i] == '|') return 1; return 0; }
static int sl_has(Sl l, const wchar_t *t) {
  int tn = (int)wcslen(t);
  for (int i = 0; i + tn <= l.n; i++) if (!wcsncmp(l.s + i, t, (size_t)tn)) return 1;
  return 0;
}

static int atx(Sl l, Sl *txt) {
  int i = ind_of(l);
  if (i > 3) return 0;
  int h = 0;
  while (i + h < l.n && l.s[i + h] == '#') h++;
  if (h < 1 || h > 6) return 0;
  int p = i + h;
  if (p < l.n && l.s[p] != ' ') return 0;
  Sl t = trim(adv(l, p));
  int e = t.n;
  while (e > 0 && t.s[e - 1] == '#') e--;
  if (e == 0) t.n = 0;
  else if (e < t.n && t.s[e - 1] == ' ') { t.n = e; t = trim(t); }
  *txt = t;
  return h;
}

static int is_hr(Sl l) {
  int i = ind_of(l);
  if (i > 3) return 0;
  wchar_t c = 0; int cnt = 0;
  for (; i < l.n; i++) {
    wchar_t ch = l.s[i];
    if (ch == ' ') continue;
    if (!c) { if (ch != '-' && ch != '*' && ch != '_') return 0; c = ch; }
    if (ch != c) return 0;
    cnt++;
  }
  return cnt >= 3;
}

static int fence(Sl l, wchar_t *ch, int *len) {
  int i = ind_of(l);
  if (i > 3 || i >= l.n) return 0;
  wchar_t c = l.s[i];
  if (c != '`' && c != '~') return 0;
  int k = 0;
  while (i + k < l.n && l.s[i + k] == c) k++;
  if (k < 3) return 0;
  if (c == '`') for (int j = i + k; j < l.n; j++) if (l.s[j] == '`') return 0;
  *ch = c; *len = k;
  return 1;
}
static int fence_close(Sl l, wchar_t ch, int len) {
  int i = ind_of(l);
  if (i > 3) return 0;
  int k = 0;
  while (i + k < l.n && l.s[i + k] == ch) k++;
  if (k < len) return 0;
  for (int j = i + k; j < l.n; j++) if (l.s[j] != ' ') return 0;
  return 1;
}

typedef struct { int ordered; wchar_t ch; int num; int w; } LM;
static int listm(Sl l, LM *m) {
  int i = ind_of(l);
  if (i > 3 || i >= l.n) return 0;
  wchar_t c = l.s[i];
  int p;
  if (c == '-' || c == '*' || c == '+') { m->ordered = 0; m->ch = c; m->num = 0; p = i + 1; }
  else if (c >= '0' && c <= '9') {
    int num = 0, d = 0;
    while (i + d < l.n && l.s[i + d] >= '0' && l.s[i + d] <= '9' && d < 10) { num = num * 10 + (l.s[i + d] - '0'); d++; }
    if (d > 9) return 0;
    p = i + d;
    if (p >= l.n || (l.s[p] != '.' && l.s[p] != ')')) return 0;
    m->ordered = 1; m->ch = l.s[p]; m->num = num; p++;
  } else return 0;
  if (p < l.n && l.s[p] != ' ') return 0;
  int sp = 0;
  while (p + sp < l.n && l.s[p + sp] == ' ') sp++;
  if (p + sp >= l.n || sp > 4) m->w = p + 1;
  else m->w = p + sp;
  return 1;
}
static int same_list(const LM *a, const LM *b) { return a->ordered == b->ordered && (!a->ordered || a->ch == b->ch); }
static int is_quote(Sl l) { int i = ind_of(l); return i <= 3 && i < l.n && l.s[i] == '>'; }
static int setext(Sl l) {
  int i = ind_of(l);
  if (i > 3 || i >= l.n) return 0;
  wchar_t c = l.s[i];
  if (c != '=' && c != '-') return 0;
  int j = i;
  while (j < l.n && l.s[j] == c) j++;
  while (j < l.n && l.s[j] == ' ') j++;
  return j == l.n ? (c == '=' ? 1 : 2) : 0;
}
static int deflist_line(Sl l) { int i = ind_of(l); return i <= 3 && i + 1 < l.n && l.s[i] == ':' && l.s[i + 1] == ' '; }

static int starts_block(Sl l) {
  Sl t; wchar_t fc; int fl; LM m;
  if (blank(l)) return 1;
  if (ind_of(l) > 3) return 0;
  if (atx(l, &t) || fence(l, &fc, &fl) || is_quote(l) || is_hr(l)) return 1;
  if (listm(l, &m) && (!m.ordered || m.num == 1) && m.w <= l.n) return 1;
  return 0;
}

#define MAXC 64
static int split_cells(Sl l, Sl *cells, int max) {
  l = trim(l);
  if (l.n && l.s[0] == '|') l = adv(l, 1);
  if (l.n && l.s[l.n - 1] == '|' && (l.n < 2 || l.s[l.n - 2] != '\\')) l.n--;
  int cnt = 0, st = 0;
  for (int k = 0; k <= l.n; k++) {
    if (k < l.n - 1 && l.s[k] == '\\') { k++; continue; }
    if (k == l.n || l.s[k] == '|') {
      if (cnt < max) { Sl c = { l.s + st, k - st }; cells[cnt++] = trim(c); }
      st = k + 1;
    }
  }
  return cnt;
}
static int delim_row(Sl l, int *al, int max) {
  if (!has_pipe(l)) return 0;
  Sl c[MAXC];
  int n = split_cells(l, c, MAXC);
  if (n < 1 || n > max) return 0;
  for (int k = 0; k < n; k++) {
    Sl x = c[k];
    if (!x.n) return 0;
    int left = x.s[0] == ':', right = x.s[x.n - 1] == ':', dash = 0;
    for (int q = left; q < x.n - right; q++) { if (x.s[q] != '-') return 0; dash++; }
    if (!dash) return 0;
    al[k] = left && right ? 2 : right ? 3 : 1;
  }
  return n;
}
static int is_table(Sl h, Sl d) {
  int al[MAXC]; Sl c[MAXC];
  int nd = delim_row(d, al, MAXC);
  return nd && split_cells(h, c, MAXC) == nd;
}

/* ---- inline ---- */
static const wchar_t *ref_lookup(const wchar_t *lab, int ln) {
  for (int k = 0; k < g_refs.n; k++)
    if ((int)wcslen(g_refs.v[k].a) == ln && !_wcsnicmp(g_refs.v[k].a, lab, (size_t)ln)) return g_refs.v[k].b;
  return NULL;
}

static void link_open(R *r, const wchar_t *url, int un) {
  bs(&r->o, "{\\field{\\*\\fldinst{HYPERLINK \"");
  for (int q = 0; q < un; q++) {
    wchar_t c = url[q];
    if (c == '"') bs(&r->o, "%22");
    else if (c == ' ') bs(&r->o, "%20");
    else bch(&r->o, c);
  }
  bs(&r->o, "\"}}{\\fldrslt{\\ul\\cf2 ");
  r->inlink++;
}
static void link_close(R *r, size_t st, const wchar_t *url, int un) {
  wchar_t t[512];
  int k = rtf_plain(r->o.p + st, r->o.n - st, t, 511);
  padd(&g_links, wdup(t, k), wdup(url, un));
  bs(&r->o, "}}}");
  r->inlink--;
}

static int img_dims(const unsigned char *b, DWORD n, int *w, int *h) {
  if (n > 24 && !memcmp(b, "\x89PNG\r\n\x1a\n", 8)) {
    *w = (int)((unsigned)b[16] << 24 | (unsigned)b[17] << 16 | (unsigned)b[18] << 8 | b[19]);
    *h = (int)((unsigned)b[20] << 24 | (unsigned)b[21] << 16 | (unsigned)b[22] << 8 | b[23]);
    return 1;
  }
  if (n > 4 && b[0] == 0xFF && b[1] == 0xD8) {
    DWORD i = 2;
    while (i + 9 < n) {
      if (b[i] != 0xFF) { i++; continue; }
      unsigned char mk = b[i + 1];
      if (mk == 0xFF) { i++; continue; }
      if (mk == 0xD8 || mk == 0x01 || (mk >= 0xD0 && mk <= 0xD7)) { i += 2; continue; }
      unsigned len = (unsigned)b[i + 2] << 8 | b[i + 3];
      if (mk >= 0xC0 && mk <= 0xCF && mk != 0xC4 && mk != 0xC8 && mk != 0xCC) {
        *h = b[i + 5] << 8 | b[i + 6];
        *w = b[i + 7] << 8 | b[i + 8];
        return 2;
      }
      i += 2 + len;
    }
  }
  return 0;
}

static void emit_image(R *r, const wchar_t *alt, int an, const wchar_t *url, int un,
                       int width, int height) {
  static wchar_t path[PATHMAX];
  if (resolve_local(url, un, path, PATHMAX)) {
    DWORD sz = 0;
    unsigned char *b = read_all(path, &sz, 32u << 20);
    int w = 0, h = 0, kind = b ? img_dims(b, sz, &w, &h) : 0;
    if (kind && w > 0 && h > 0 && w < 30000 && h < 30000) {
      /* HTML pixels are 15 twips. Keep the original bitmap dimensions in
         picw/pich; only the display goals change. Fit the requested box last. */
      long long tw = width * 15, th = height * 15;
      if (!tw && !th) { tw = w * 15; th = h * 15; }
      else if (!tw) tw = (th * w + h / 2) / h;
      else if (!th) th = (tw * h + w / 2) / w;
      int maxw = maxi(1440, r->avail - r->cur_li);
      if (tw > maxw) { th = th * maxw / tw; tw = maxw; }
      if (th > 30000 * 15) { tw = tw * (30000 * 15) / th; th = 30000 * 15; }
      bf(&r->o, "{\\pict\\%s\\picw%d\\pich%d\\picwgoal%d\\pichgoal%d\n",
         kind == 1 ? "pngblip" : "jpegblip", w, h, maxi(1, (int)tw), maxi(1, (int)th));
      bgrow(&r->o, (size_t)sz * 2 + sz / 32 + 8);
      static const char hx[] = "0123456789abcdef";
      char *o = r->o.p + r->o.n;
      for (DWORD i = 0; i < sz; i++) {
        *o++ = hx[b[i] >> 4]; *o++ = hx[b[i] & 15];
        if ((i & 63) == 63) *o++ = '\n';
      }
      r->o.n = (size_t)(o - r->o.p);
      r->o.p[r->o.n] = 0;
      bs(&r->o, "}");
      free(b);
      return;
    }
    free(b);
  }
  /* remote image or unsupported format: shown as a link */
  if (r->inlink) { bwz(&r->o, L"\U0001F5BC "); if (an) inl(r, alt, an); return; }
  link_open(r, url, un);
  size_t st = r->o.n;
  bwz(&r->o, L"\U0001F5BC ");
  if (an) inl(r, alt, an); else bstr(&r->o, url, un);
  link_close(r, st, url, un);
}

static int skip_code(const wchar_t *s, int n, int k) {
  int m = 0;
  while (k + m < n && s[k + m] == '`') m++;
  for (int j = k + m; j < n;) {
    if (s[j] == '`') {
      int q = 0;
      while (j + q < n && s[j + q] == '`') q++;
      if (q == m) return j + q;
      j += q;
    } else j++;
  }
  return k + m;
}

static int find_run(const wchar_t *s, int n, int from, wchar_t ch, int len, int nospace) {
  for (int k = from; k < n;) {
    wchar_t c = s[k];
    if (c == '\\') { k += 2; continue; }
    if (c == '`') { k = skip_code(s, n, k); continue; }
    if (nospace && issp(c)) return -1;
    if (c == ch) {
      int m = 0;
      while (k + m < n && s[k + m] == ch) m++;
      if (m == len && k > from && !issp(s[k - 1]) && (ch != '_' || k + m >= n || !iswalnum(s[k + m]))) return k;
      k += m;
      continue;
    }
    k++;
  }
  return -1;
}

static int emit_pair(R *r, const wchar_t *s, int n, int i, wchar_t ch, int len, int nospace, const char *open) {
  int j = find_run(s, n, i + len, ch, len, nospace);
  if (j < 0) return -1;
  bs(&r->o, open);
  inl(r, s + i + len, j - i - len);
  bs(&r->o, "}");
  return j + len;
}

static int try_link(R *r, const wchar_t *s, int n, int i, int img) {
  int p = i + img, depth = 0, k;
  for (k = p; k < n; k++) {
    if (s[k] == '\\') { k++; continue; }
    if (s[k] == '`') { k = skip_code(s, n, k) - 1; continue; }
    if (s[k] == '[') depth++;
    else if (s[k] == ']' && --depth == 0) break;
  }
  if (k >= n) return -1;
  const wchar_t *txt = s + p + 1, *url;
  int tn = k - p - 1, un, end;
  if (k + 1 < n && s[k + 1] == '(') {
    int q = k + 2;
    while (q < n && issp(s[q])) q++;
    if (q < n && s[q] == '<') {
      int a = q + 1;
      while (q < n && s[q] != '>' && s[q] != '\n') q++;
      if (q >= n || s[q] != '>') return -1;
      url = s + a; un = q - a; q++;
    } else {
      int a = q, par = 0;
      while (q < n && !issp(s[q])) {
        if (s[q] == '\\') { q += 2; continue; }
        if (s[q] == '(') par++;
        else if (s[q] == ')') { if (!par) break; par--; }
        q++;
      }
      if (q > n) q = n;
      url = s + a; un = q - a;
    }
    while (q < n && issp(s[q])) q++;
    if (q < n && (s[q] == '"' || s[q] == '\'' || s[q] == '(')) {
      wchar_t cl = s[q] == '(' ? ')' : s[q];
      q++;
      while (q < n && s[q] != cl) q++;
      if (q >= n) return -1;
      q++;
      while (q < n && issp(s[q])) q++;
    }
    if (q >= n || s[q] != ')') return -1;
    end = q + 1;
  } else {
    const wchar_t *lab = txt;
    int ln = tn;
    end = k + 1;
    if (k + 1 < n && s[k + 1] == '[') {
      int q = k + 2;
      while (q < n && s[q] != ']') q++;
      if (q >= n) return -1;
      if (q > k + 2) { lab = s + k + 2; ln = q - k - 2; }
      end = q + 1;
    }
    url = ref_lookup(lab, ln);
    if (!url) return -1;
    un = (int)wcslen(url);
  }
  if (img) emit_image(r, txt, tn, url, un, 0, 0);
  else if (r->inlink) inl(r, txt, tn);
  else {
    link_open(r, url, un);
    size_t st = r->o.n;
    inl(r, txt, tn);
    link_close(r, st, url, un);
  }
  return end;
}

static int get_attr(const wchar_t *a, int an, const wchar_t *name, wchar_t *out, int cap) {
  int nl = (int)wcslen(name);
  /* Consume whole values so e.g. width= inside quoted alt text is not an attribute. */
  if (an && a[an - 1] == '/') an--;
  for (int i = 0; i < an;) {
    while (i < an && issp(a[i])) i++;
    int key = i;
    while (i < an && !issp(a[i]) && a[i] != '=') i++;
    int match = i - key == nl && !_wcsnicmp(a + key, name, (size_t)nl);
    while (i < an && issp(a[i])) i++;
    if (i == an || a[i] != '=') continue;
    i++;
    while (i < an && issp(a[i])) i++;
    wchar_t quote = (i < an && (a[i] == '"' || a[i] == '\'')) ? a[i++] : 0;
    int start = i;
    while (i < an && (quote ? a[i] != quote : !issp(a[i]))) i++;
    if (match) {
      int len = min(i - start, cap - 1);
      memcpy(out, a + start, (size_t)len * sizeof(wchar_t));
      out[len] = 0;
      return len;
    }
    if (quote && i < an) i++;
  }
  return -1;
}

static int image_pixels(const wchar_t *attrs, int len, const wchar_t *key) {
  wchar_t value[32];
  int n = get_attr(attrs, len, key, value, ARRAYSIZE(value));
  if (n <= 0 || n == (int)ARRAYSIZE(value) - 1) return 0;
  int i = 0, px = 0;
  while (issp(value[i])) i++;
  while (value[i] >= '0' && value[i] <= '9') {
    px = px * 10 + value[i++] - '0';
    if (px > 30000) return 0;
  }
  if (!_wcsnicmp(value + i, L"px", 2)) i += 2;
  while (issp(value[i])) i++;
  return value[i] ? 0 : px;
}

static int find_close_tag(const wchar_t *s, int n, int from, const wchar_t *name, int *after) {
  int nl = (int)wcslen(name), depth = 1;
  for (int k = from; k + nl + 1 < n; k++) {
    if (s[k] != '<') continue;
    int cl = s[k + 1] == '/';
    int st = k + 1 + cl;
    if (st + nl > n || _wcsnicmp(s + st, name, (size_t)nl)) continue;
    wchar_t e = st + nl < n ? s[st + nl] : 0;
    if (e != '>' && !issp(e) && e != '/') continue;
    if (!cl) { depth++; continue; }
    if (--depth == 0) {
      int q = st + nl;
      while (q < n && s[q] != '>') q++;
      *after = q < n ? q + 1 : n;
      return k;
    }
  }
  return -1;
}

/* inline HTML, comments and <...> autolinks */
static const char MARK_RTF[] = "{\\cf20\\highlight8 ";

static int try_angle(R *r, const wchar_t *s, int n, int i) {
  Buf *o = &r->o;
  if (i + 3 < n && !wcsncmp(s + i, L"<!--", 4)) {
    for (int q = i + 4; q + 2 < n; q++) if (!wcsncmp(s + q, L"-->", 3)) return q + 3;
    return n;
  }
  int q = i + 1;
  {
    int a = q;
    while (q < n && s[q] < 128 && (iswalnum(s[q]) || s[q] == '+' || s[q] == '.' || s[q] == '-')) q++;
    if (q - a >= 2 && q < n && s[q] == ':' && iswalpha(s[a])) {
      while (q < n && s[q] != '>' && !issp(s[q]) && s[q] != '<') q++;
      if (q < n && s[q] == '>') {
        if (r->inlink) { bstr(o, s + a, q - a); return q + 1; }
        link_open(r, s + a, q - a);
        size_t st = o->n;
        bstr(o, s + a, q - a);
        link_close(r, st, s + a, q - a);
        return q + 1;
      }
    }
    q = i + 1;
    int at = 0;
    while (q < n && s[q] != '>' && !issp(s[q]) && s[q] != '<') { if (s[q] == '@') at++; q++; }
    if (q < n && s[q] == '>' && at == 1 && q - a > 2) {
      wchar_t u[512];
      int len = q - a; if (len > 400) len = 400;
      wcscpy(u, L"mailto:");
      memcpy(u + 7, s + a, (size_t)len * sizeof(wchar_t)); u[7 + len] = 0;
      if (r->inlink) { bstr(o, s + a, q - a); return q + 1; }
      link_open(r, u, 7 + len);
      size_t st = o->n;
      bstr(o, s + a, q - a);
      link_close(r, st, u, 7 + len);
      return q + 1;
    }
  }
  q = i + 1;
  int closing = 0;
  if (q < n && s[q] == '/') { closing = 1; q++; }
  if (q >= n || s[q] > 127 || !iswalpha(s[q])) return -1;
  int ns = q;
  while (q < n && s[q] < 128 && (iswalnum(s[q]) || s[q] == '-')) q++;
  int nl = q - ns;
  if (nl > 15) return -1;
  wchar_t name[16];
  for (int k = 0; k < nl; k++) name[k] = towlower(s[ns + k]);
  name[nl] = 0;
  if (q < n && !issp(s[q]) && s[q] != '/' && s[q] != '>') return -1;
  int as = q;
  wchar_t quote = 0;
  while (q < n) {
    wchar_t c = s[q];
    if (quote) { if (c == quote) quote = 0; }
    else if (c == '"' || c == '\'') quote = c;
    else if (c == '>') break;
    else if (c == '<') return -1;
    q++;
  }
  if (q >= n) return -1;
  int tagEnd = q + 1;
  const wchar_t *attrs = s + as;
  int al = q - as;
  if (closing) return tagEnd;
  if (!wcscmp(name, L"br")) { bs(o, "\\line "); return tagEnd; }
  if (!wcscmp(name, L"img")) {
    wchar_t src[PATHMAX], alt[256];
    int sl = get_attr(attrs, al, L"src", src, PATHMAX);
    int alen = get_attr(attrs, al, L"alt", alt, 256);
    if (sl > 0) emit_image(r, alt, alen > 0 ? alen : 0, src, sl,
                           image_pixels(attrs, al, L"width"), image_pixels(attrs, al, L"height"));
    return tagEnd;
  }
  static const struct { const wchar_t *n; const char *o; } T[] = {
    { L"b", "{\\b " }, { L"strong", "{\\b " }, { L"i", "{\\i " }, { L"em", "{\\i " }, { L"cite", "{\\i " },
    { L"u", "{\\ul " }, { L"ins", "{\\ul " }, { L"s", "{\\strike " }, { L"del", "{\\strike " }, { L"strike", "{\\strike " },
    { L"sub", "{\\sub " }, { L"sup", "{\\super " }, { L"mark", MARK_RTF }, { L"small", "{\\fs18 " }, { L"big", "{\\fs28 " },
    { L"code", "{\\f1\\fs20\\cf3\\highlight12 " }, { L"tt", "{\\f1\\fs20 " }, { L"samp", "{\\f1\\fs20 " },
    { L"kbd", "{\\f1\\fs19\\b\\highlight12 " }, { L"a", NULL },
  };
  int ti = -1;
  for (int k = 0; k < (int)(sizeof T / sizeof T[0]); k++) if (!wcscmp(name, T[k].n)) { ti = k; break; }
  if (ti < 0) return tagEnd;            /* unknown tag: dropped, content kept */
  if (attrs[al > 0 ? al - 1 : 0] == '/' && al > 0) return tagEnd;
  int after = 0, ce = find_close_tag(s, n, tagEnd, name, &after);
  if (ce < 0) return tagEnd;
  if (!T[ti].o) {
    wchar_t href[PATHMAX];
    int hl = get_attr(attrs, al, L"href", href, PATHMAX);
    if (hl > 0 && !r->inlink) {
      link_open(r, href, hl);
      size_t st = o->n;
      inl(r, s + tagEnd, ce - tagEnd);
      link_close(r, st, href, hl);
    } else inl(r, s + tagEnd, ce - tagEnd);
  } else {
    bs(o, T[ti].o);
    inl(r, s + tagEnd, ce - tagEnd);
    bs(o, "}");
  }
  return after;
}

static int try_entity(R *r, const wchar_t *s, int n, int i) {
  int q = i + 1;
  if (q < n && s[q] == '#') {
    q++;
    int hex = 0, d = 0;
    unsigned v = 0;
    if (q < n && (s[q] == 'x' || s[q] == 'X')) { hex = 1; q++; }
    while (q < n && d < 8 && (hex ? iswxdigit(s[q]) : iswdigit(s[q]))) {
      wchar_t c = s[q];
      v = v * (hex ? 16 : 10) + (unsigned)(c <= '9' ? c - '0' : (towlower(c) - 'a' + 10));
      q++; d++;
    }
    if (!d || q >= n || s[q] != ';') return -1;
    bcp(&r->o, v);
    return q + 1;
  }
  static const struct { const wchar_t *n; unsigned v; } E[] = {
    { L"amp", '&' }, { L"lt", '<' }, { L"gt", '>' }, { L"quot", '"' }, { L"apos", '\'' }, { L"nbsp", 0xA0 },
    { L"copy", 0xA9 }, { L"reg", 0xAE }, { L"trade", 0x2122 }, { L"mdash", 0x2014 }, { L"ndash", 0x2013 },
    { L"hellip", 0x2026 }, { L"laquo", 0xAB }, { L"raquo", 0xBB }, { L"rarr", 0x2192 }, { L"larr", 0x2190 },
    { L"uarr", 0x2191 }, { L"darr", 0x2193 }, { L"harr", 0x2194 }, { L"rArr", 0x21D2 }, { L"times", 0xD7 },
    { L"divide", 0xF7 }, { L"deg", 0xB0 }, { L"plusmn", 0xB1 }, { L"middot", 0xB7 }, { L"bull", 0x2022 },
    { L"euro", 0x20AC }, { L"sect", 0xA7 }, { L"para", 0xB6 }, { L"check", 0x2713 }, { L"le", 0x2264 },
    { L"ge", 0x2265 }, { L"ne", 0x2260 }, { L"infin", 0x221E }, { L"hearts", 0x2665 }, { L"emsp", 0x2003 },
    { L"ensp", 0x2002 }, { L"thinsp", 0x2009 }, { L"zwj", 0x200D }, { L"shy", 0xAD },
  };
  int a = q;
  while (q < n && q - a < 10 && s[q] < 128 && iswalnum(s[q])) q++;
  if (q >= n || s[q] != ';' || q == a) return -1;
  for (int k = 0; k < (int)(sizeof E / sizeof E[0]); k++)
    if ((int)wcslen(E[k].n) == q - a && !wcsncmp(E[k].n, s + a, (size_t)(q - a))) { bcp(&r->o, E[k].v); return q + 1; }
  return -1;
}

static int bare_url(R *r, const wchar_t *s, int n, int i) {
  int www = 0;
  if (n - i > 8 && !_wcsnicmp(s + i, L"https://", 8)) ;
  else if (n - i > 7 && !_wcsnicmp(s + i, L"http://", 7)) ;
  else if (n - i > 4 && !_wcsnicmp(s + i, L"www.", 4)) www = 1;
  else return -1;
  int e = i;
  while (e < n && !issp(s[e]) && s[e] != '<' && s[e] != '>') e++;
  while (e > i) {
    wchar_t c = s[e - 1];
    if (wcschr(L".,;:!?*_~'\"", c)) { e--; continue; }
    if (c == ')') {
      int op = 0, cl = 0;
      for (int k = i; k < e; k++) { if (s[k] == '(') op++; else if (s[k] == ')') cl++; }
      if (cl > op) { e--; continue; }
    }
    break;
  }
  if (e - i < (www ? 6 : 10)) return -1;
  wchar_t u[PATHMAX];
  int len = e - i;
  if (len > PATHMAX - 16) return -1;
  int k = 0;
  if (www) { wcscpy(u, L"http://"); k = 7; }
  memcpy(u + k, s + i, (size_t)len * sizeof(wchar_t));
  u[k + len] = 0;
  if (r->inlink) { bstr(&r->o, s + i, len); return e; }
  link_open(r, u, k + len);
  size_t st = r->o.n;
  bstr(&r->o, s + i, len);
  link_close(r, st, u, k + len);
  return e;
}

static void inl(R *r, const wchar_t *s, int n) {
  Buf *o = &r->o;
  int i = 0, nx;
  while (i < n) {
    wchar_t c = s[i];
    switch (c) {
    case '\\':
      if (i + 1 < n && s[i + 1] == '\n') { bs(o, "\\line "); i += 2; continue; }
      if (i + 1 < n && isapunct(s[i + 1])) { bch(o, s[i + 1]); i += 2; continue; }
      break;
    case '\n':
      bs(o, " "); i++; continue;
    case ' ': {
      int k = 0;
      while (i + k < n && s[i + k] == ' ') k++;
      if (i + k < n && s[i + k] == '\n') { bs(o, k >= 2 ? "\\line " : " "); i += k + 1; continue; }
      if (i + k >= n) { i += k; continue; }
      bs(o, " "); i += k; continue;
    }
    case '`': {
      int m = 0;
      while (i + m < n && s[i + m] == '`') m++;
      int e = skip_code(s, n, i);
      if (e == i + m) { for (int q = 0; q < m; q++) bch(o, '`'); i += m; continue; }
      int a = i + m, b = e - m;
      if (b - a >= 2 && s[a] == ' ' && s[b - 1] == ' ') { a++; b--; }
      bs(o, "{\\f1\\fs20\\cf3\\highlight12\\~");
      for (int q = a; q < b; q++) bch(o, s[q] == '\n' ? ' ' : s[q]);
      bs(o, "\\~}");
      i = e; continue;
    }
    case '!':
      if (i + 1 < n && s[i + 1] == '[' && (nx = try_link(r, s, n, i, 1)) > 0) { i = nx; continue; }
      break;
    case '[':
      if (i + 1 < n && s[i + 1] == '^') {
        int q = i + 2;
        while (q < n && s[q] != ']' && !issp(s[q])) q++;
        if (q < n && s[q] == ']' && q > i + 2) {
          int f;
          for (f = 0; f < g_foots.n; f++)
            if ((int)wcslen(g_foots.v[f].a) == q - i - 2 && !wcsncmp(g_foots.v[f].a, s + i + 2, (size_t)(q - i - 2))) break;
          if (f < g_foots.n) { bf(o, "{\\super\\cf2 [%d]}", f + 1); i = q + 1; continue; }
        }
      }
      if ((nx = try_link(r, s, n, i, 0)) > 0) { i = nx; continue; }
      break;
    case '<':
      if ((nx = try_angle(r, s, n, i)) > 0) { i = nx; continue; }
      break;
    case '&':
      if ((nx = try_entity(r, s, n, i)) > 0) { i = nx; continue; }
      break;
    case '*': case '_': {
      int m = 0;
      while (i + m < n && s[i + m] == c) m++;
      if (i + m >= n || issp(s[i + m]) || (c == '_' && i > 0 && iswalnum(s[i - 1]))) {
        for (int q = 0; q < m; q++) bch(o, c);
        i += m; continue;
      }
      while (m > 3) { bch(o, c); i++; m--; }
      static const char *op[4] = { 0, "{\\i ", "{\\b ", "{\\b\\i " };
      nx = emit_pair(r, s, n, i, c, m, 0, op[m]);
      if (nx < 0) { for (int q = 0; q < m; q++) bch(o, c); i += m; }
      else i = nx;
      continue;
    }
    case '~':
      if (i + 1 < n && s[i + 1] == '~') {
        if ((nx = emit_pair(r, s, n, i, '~', 2, 0, "{\\strike ")) > 0) { i = nx; continue; }
        bs(o, "~~"); i += 2; continue;
      }
      if (i + 1 < n && !issp(s[i + 1]) && (nx = emit_pair(r, s, n, i, '~', 1, 1, "{\\sub ")) > 0) { i = nx; continue; }
      break;
    case '=':
      if (i + 2 < n && s[i + 1] == '=' && !issp(s[i + 2])) {
        if ((nx = emit_pair(r, s, n, i, '=', 2, 0, MARK_RTF)) > 0) { i = nx; continue; }
        bs(o, "=="); i += 2; continue;
      }
      break;
    case '^':
      if (i + 1 < n && !issp(s[i + 1]) && (nx = emit_pair(r, s, n, i, '^', 1, 1, "{\\super ")) > 0) { i = nx; continue; }
      break;
    case 'h': case 'H': case 'w': case 'W':
      if ((i == 0 || !iswalnum(s[i - 1])) && (nx = bare_url(r, s, n, i)) > 0) { i = nx; continue; }
      break;
    }
    bch(o, c);
    i++;
  }
}

/* ---- blocks ---- */
/* RichEdit does not draw paragraph borders, but it does draw cell borders.
   That is why quotes, H1/H2, code and horizontal rules become table rows;
   each quote level is a narrow cell with a left border (the "bar"). */
static int content_left(R *r, int li) { return r->quote ? r->qli[r->quote - 1] + QW : li; }

static void row_defs(R *r, int gap, int left) {
  Buf *o = &r->o;
  int base = r->quote ? r->qli[0] : left, x = base;
  bf(o, "\\pard\\plain\\trowd\\trgaph%d\\trleft%d", gap, base);
  r->nprefix = 0;
  for (int k = 0; k < r->quote; k++) {
    x = k + 1 < r->quote ? r->qli[k + 1] : r->qli[k] + QW;
    bf(o, "\\clbrdrl\\brdrs\\brdrw30\\brdrcf%d\\cellx%d", r->qbars[k], x);
    r->nprefix++;
  }
  if (left > x + 20) { bf(o, "\\cellx%d", left); r->nprefix++; }
}
static void prefix_fill(R *r) { for (int k = 0; k < r->nprefix; k++) bs(&r->o, "\\pard\\intbl\\plain\\fs2\\cell"); }

static void spacer(R *r, int h) {
  if (h < 60) h = 60;
  if (r->quote) {
    int left = content_left(r, 0);
    row_defs(r, 0, left);
    bf(&r->o, "\\cellx%d", maxi(r->avail, left + 1440));
    prefix_fill(r);
    bf(&r->o, "\\pard\\intbl\\plain\\sb0\\sa0\\sl-%d\\slmult0\\fs2\\cell\\row\n", h);
  } else bf(&r->o, "\\pard\\plain\\sb0\\sa0\\sl-%d\\slmult0\\fs2\\par\n", h);
}

/* kind: 1 = block (code, table, rule, heading), 2 = quote paragraph */
static int row_open(R *r, int kind, int li, int gap, int filler) {
  int h = r->sb_next > 0 ? r->sb_next : 160;
  if (r->last_bb) {   /* below a bordered heading: spacer outside the table (otherwise the border darkens) */
    int q = r->quote; r->quote = 0; spacer(r, h); r->quote = q;
  } else if (r->last_row && !(r->last_row == 2 && kind == 2)) spacer(r, h);
  else if (kind == 1 && r->sb_next > 0 && !r->at_start) spacer(r, r->sb_next);
  r->last_bb = 0;
  r->sb_next = 0;
  r->at_start = 0;
  int left = filler ? li : content_left(r, li);
  row_defs(r, gap, left);
  r->last_row = kind;
  return left;
}

static void par_start(R *r, int li, int sb, int sa, const char *extra, const char *cellb) {
  Buf *o = &r->o;
  if (r->sb_next > sb) sb = r->sb_next;
  if (r->at_start) sb = 0;
  int rel = li;
  if (r->quote || cellb) {
    int left = row_open(r, r->quote ? 2 : 1, li, 0, 0);
    bf(o, "%s\\cellx%d", cellb ? cellb : "", maxi(r->avail, left + 1440));
    prefix_fill(r);
    bs(o, "\\pard\\intbl\\plain");
    rel = li - left;
    r->rowopen = 1;
    r->last_bb = cellb != NULL;
  } else {
    bs(o, "\\pard\\plain");
    r->last_row = 0;
    r->last_bb = 0;
  }
  r->sb_next = 0;
  r->at_start = 0;
  r->cur_li = li;
  if (r->pending) bf(o, "\\li%d\\fi-%d\\tx%d", rel, r->markw, rel);
  else bf(o, "\\li%d", rel);
  bf(o, "\\sb%d\\sa%d\\sl276\\slmult1", sb, sa);
  if (extra) bs(o, extra);
  bs(o, r->quote ? "\\f0\\fs22\\cf5 " : "\\f0\\fs22\\cf1 ");
  if (r->pending) {
    bf(o, "{\\f%d\\cf%d%s ", r->markf, r->markc, r->mark[0] >= 0x2610 && r->mark[0] <= 0x2612 ? "\\fs26" : "");
    bwz(o, r->mark);
    bs(o, "}\\tab ");
    r->pending = 0;
  }
}
static void par_end(R *r) {
  if (r->rowopen) { bs(&r->o, "\\cell\\row\n"); r->rowopen = 0; }
  else bs(&r->o, "\\par\n");
}
static void flush_pending(R *r, int li) { if (r->pending) { par_start(r, li, 0, 40, NULL, NULL); par_end(r); } }

static WBuf join(Sl *L, int cnt) {
  WBuf w = {0};
  wput(&w, L"", 0);
  for (int k = 0; k < cnt; k++) {
    Sl x = adv(L[k], ind_of(L[k]));
    if (k) wputc(&w, '\n');
    wput(&w, x.s, x.n);
  }
  return w;
}

/* GitHub-style anchor: repeated headings get -1, -2, ... */
static void add_heading(const wchar_t *p, int n) {
  wchar_t *a = wdup(p, n), *s = slugify(p, n);
  int dup = 0;
  for (int k = 0; k < g_heads.n; k++) if (!wcscmp(g_heads.v[k].a, a)) dup++;
  if (dup) {
    size_t bl = wcslen(s) + 16;
    wchar_t *d = (wchar_t *)malloc(bl * sizeof(wchar_t));
    if (!d) oom();
    _snwprintf(d, bl, L"%ls-%d", s, dup);
    d[bl - 1] = 0;
    free(s);
    s = d;
  }
  padd(&g_heads, a, s);
}

static void heading(R *r, int h, const wchar_t *t, int tn, int li) {
  static const int SZ[7] = { 0, 40, 32, 28, 24, 22, 20 };
  static const int SB[7] = { 0, 360, 320, 260, 220, 200, 200 };
  static const int SA[7] = { 0, 160, 140, 100, 80, 60, 60 };
  const char *cb = (h <= 2 && !r->quote) ? "\\clbrdrb\\brdrs\\brdrw10\\brdrcf6" : NULL;
  par_start(r, li, SB[h], cb ? 100 : SA[h], "\\keepn", cb);
  bf(&r->o, "{\\b\\fs%d\\cf%d ", SZ[h], h == 6 ? 5 : 13);
  size_t st = r->o.n;
  inl(r, t, tn);
  wchar_t pl[512];
  int pn = rtf_plain(r->o.p + st, r->o.n - st, pl, 511);
  add_heading(pl, pn);
  bs(&r->o, "}");
  par_end(r);
  if (cb) r->sb_next = 140;
}

static void paragraph(R *r, Sl *L, int cnt, int li) {
  WBuf w = join(L, cnt);
  size_t mark = r->o.n;
  int pend = r->pending, sbn = r->sb_next, ats = r->at_start, lr = r->last_row;
  par_start(r, li, 0, r->tight ? 40 : 160, NULL, NULL);
  size_t st = r->o.n;
  inl(r, w.p, w.n);
  if (!pend && visible_empty(r->o.p + st, r->o.n - st)) {   /* only HTML tags: discard */
    r->o.n = mark; r->o.p[mark] = 0;
    r->sb_next = sbn; r->at_start = ats; r->last_row = lr; r->rowopen = 0;
  } else par_end(r);
  free(w.p);
}

static void cell_borders(Buf *o, const char *bg) {
  if (bg) bs(o, bg);
  bs(o, "\\clbrdrt\\brdrs\\brdrw10\\brdrcf6\\clbrdrl\\brdrs\\brdrw10\\brdrcf6"
        "\\clbrdrb\\brdrs\\brdrw10\\brdrcf6\\clbrdrr\\brdrs\\brdrw10\\brdrcf6");
}

static void code_block(R *r, Sl *L, int cnt, int strip, int li) {
  Buf *o = &r->o;
  flush_pending(r, li);
  int left = row_open(r, 1, li, 150, 1);
  cell_borders(o, "\\clcbpat4");
  bf(o, "\\cellx%d", maxi(r->avail, left + 1440));
  prefix_fill(r);
  bs(o, "\\pard\\intbl\\plain\\sb120\\sa120\\f1\\fs19\\cf1 ");
  for (int k = 0; k < cnt; k++) {
    Sl x = L[k];
    int sp = 0;
    while (sp < strip && sp < x.n && x.s[sp] == ' ') sp++;
    x = adv(x, sp);
    if (k) bs(o, "\\line ");
    bstr(o, x.s, x.n);
  }
  bs(o, "\\cell\\row\n");
  r->sb_next = 180;
}

static void hr(R *r, int li) {
  flush_pending(r, li);
  int left = row_open(r, 1, li, 0, 1);
  bf(&r->o, "\\clbrdrb\\brdrs\\brdrw20\\brdrcf9\\cellx%d", maxi(r->avail, left + 1440));
  prefix_fill(r);
  bs(&r->o, "\\pard\\intbl\\plain\\sb0\\sa0\\fs6 \\cell\\row\n");
  r->sb_next = 200;
}

static void table_block(R *r, Sl *L, int cnt, int li) {
  Buf *o = &r->o;
  int al[MAXC], w[MAXC] = { 0 };
  int nc = delim_row(L[1], al, MAXC);
  Sl cells[MAXC];
  for (int ri = 0; ri < cnt; ri++) {
    if (ri == 1) continue;
    int k = split_cells(L[ri], cells, MAXC);
    for (int c = 0; c < k && c < nc; c++) {
      int len = cells[c].n > 50 ? 50 : cells[c].n;
      int tw = len * (ri == 0 ? 125 : 112) + 280;
      if (tw > w[c]) w[c] = tw;
    }
  }
  int sum = 0, avail = r->avail - li;
  if (avail < 2000) avail = 2000;
  for (int c = 0; c < nc; c++) { if (w[c] < 700) w[c] = 700; sum += w[c]; }
  if (sum > avail) for (int c = 0; c < nc; c++) { w[c] = (int)((long long)w[c] * avail / sum); if (w[c] < 300) w[c] = 300; }
  flush_pending(r, li);
  int body = 0;
  for (int ri = 0; ri < cnt; ri++) {
    if (ri == 1) continue;
    int k = split_cells(L[ri], cells, MAXC);
    if (ri > 0) r->last_row = 0;          /* rows of the same table: no spacer */
    int x = row_open(r, 1, li, 108, 1);
    for (int c = 0; c < nc; c++) {
      cell_borders(o, ri == 0 ? "\\clcbpat7" : (body & 1) ? "\\clcbpat14" : NULL);
      x += w[c];
      bf(o, "\\cellx%d", x);
    }
    prefix_fill(r);
    for (int c = 0; c < nc; c++) {
      bf(o, "\\pard\\intbl\\plain\\%s\\sb60\\sa60\\f0\\fs21\\cf1 ", al[c] == 2 ? "qc" : al[c] == 3 ? "qr" : "ql");
      if (ri == 0) bs(o, "{\\b ");
      if (c < k) inl(r, cells[c].s, cells[c].n);
      if (ri == 0) bs(o, "}");
      bs(o, "\\cell");
    }
    bs(o, "\\row\n");
    if (ri) body++;
  }
  r->sb_next = 180;
}

static int quote_block(R *r, Sl *L, int n, int i, int li) {
  Sl *q = (Sl *)malloc(sizeof(Sl) * (size_t)(n - i));
  if (!q) oom();
  int qn = 0, j = i;
  while (j < n) {
    Sl x = L[j];
    int xi = ind_of(x);
    if (!blank(x) && xi <= 3 && x.s[xi] == '>') {
      Sl y = adv(x, xi + 1);
      if (y.n && y.s[0] == ' ') y = adv(y, 1);
      q[qn++] = y; j++; continue;
    }
    if (!blank(x) && qn > 0 && !blank(q[qn - 1]) && !starts_block(x)) { q[qn++] = x; j++; continue; }
    break;
  }
  static const wchar_t *AK[5] = { L"[!NOTE]", L"[!TIP]", L"[!IMPORTANT]", L"[!WARNING]", L"[!CAUTION]" };
  static const wchar_t *AL[5] = { L"\u2139  Note", L"\U0001F4A1  Tip", L"\u2757  Important", L"\u26A0  Warning", L"\u26D4  Caution" };
  int alert = 0, off = 0;
  if (qn > 0) {
    Sl f = trim(q[0]);
    for (int k = 0; k < 5; k++) if (f.n == (int)wcslen(AK[k]) && !_wcsnicmp(f.s, AK[k], (size_t)f.n)) { alert = k + 1; off = 1; }
  }
  if (r->last_row == 2 && r->quote == 0) { spacer(r, 200); r->last_row = 0; }   /* consecutive quotes: separate them */
  int lvl = r->quote < 8 ? r->quote : 7;
  int sl = r->qli[lvl], sc = r->qbars[lvl], sq = r->quote;
  r->qli[lvl] = li;
  r->qbars[lvl] = alert ? 14 + alert : 10;
  r->quote = lvl + 1;
  if (alert) {
    par_start(r, li + QW, 0, 60, NULL, NULL);
    bf(&r->o, "{\\b\\cf%d ", 14 + alert);
    bwz(&r->o, AL[alert - 1]);
    bs(&r->o, "}");
    par_end(r);
  }
  blocks(r, q + off, qn - off, li + QW);
  r->quote = sq;
  r->qli[lvl] = sl;
  r->qbars[lvl] = sc;
  r->sb_next = 120;
  free(q);
  return j;
}

static int list_block(R *r, Sl *L, int n, int i, int li) {
  LM m0;
  listm(L[i], &m0);
  flush_pending(r, li);
  Sl *buf = (Sl *)malloc(sizeof(Sl) * (size_t)(n - i + 1));
  int *ist = (int *)malloc(sizeof(int) * (size_t)(n - i + 2));
  if (!buf || !ist) oom();
  int ni = 0, nb = 0, loose = 0, k = i, stop = 0;
  while (k < n && !stop) {
    LM m;
    if (is_hr(L[k]) || !listm(L[k], &m) || !same_list(&m0, &m)) break;
    ist[ni++] = nb;
    buf[nb++] = adv(L[k], m.w);
    int W = m.w;
    k++;
    while (k < n) {
      Sl x = L[k];
      LM mm;
      if (blank(x)) {
        int q = k;
        while (q < n && blank(L[q])) q++;
        if (q < n && ind_of(L[q]) >= W) { while (k < q) buf[nb++] = L[k++]; loose = 1; continue; }
        if (q < n && !is_hr(L[q]) && listm(L[q], &mm) && same_list(&m0, &mm)) { loose = 1; k = q; break; }
        stop = 1;
        break;
      }
      if (ind_of(x) >= W) { buf[nb++] = adv(x, W); k++; continue; }
      if (listm(x, &mm) || is_hr(x)) break;
      if (nb > 0 && !blank(buf[nb - 1]) && !starts_block(x)) { buf[nb++] = adv(x, ind_of(x)); k++; continue; }
      stop = 1;
      break;
    }
  }
  ist[ni] = nb;
  int st = r->tight;
  r->tight = !loose;
  r->depth++;
  int mw = m0.ordered ? 460 : 360;
  for (int it = 0; it < ni; it++) {
    Sl *IL = buf + ist[it];
    int cnt = ist[it + 1] - ist[it];
    while (cnt > 0 && blank(IL[cnt - 1])) cnt--;
    wchar_t mk[24];
    int font = 0, col = 1;
    if (m0.ordered) _snwprintf(mk, 24, L"%d%lc", m0.num + it, (wint_t)m0.ch);
    else {
      static const wchar_t B[3] = { 0x2022, 0x25E6, 0x25AA };
      mk[0] = B[(r->depth - 1) % 3]; mk[1] = 0; font = 2; col = 5;
    }
    mk[23] = 0;
    if (cnt > 0) {
      Sl f = IL[0];
      if (f.n >= 3 && f.s[0] == '[' && f.s[2] == ']' && (f.s[1] == ' ' || f.s[1] == 'x' || f.s[1] == 'X') && (f.n == 3 || f.s[3] == ' ')) {
        int chk = f.s[1] != ' ';
        mk[0] = chk ? 0x2611 : 0x2610; mk[1] = 0; font = 2; col = chk ? 11 : 5;
        IL[0] = adv(f, f.n > 3 ? 4 : 3);
      }
    }
    r->pending = 1;
    wcscpy(r->mark, mk);
    r->markf = font; r->markc = col; r->markw = mw;
    blocks(r, IL, cnt, li + mw);
    flush_pending(r, li + mw);
  }
  r->depth--;
  r->tight = st;
  if (!loose) r->sb_next = 120;
  free(buf); free(ist);
  return k;
}

static int deflist(R *r, Sl *L, int n, int i, int j, int li) {
  WBuf w = join(L + i, j - i);
  par_start(r, li, 0, 40, NULL, NULL);
  bs(&r->o, "{\\b ");
  inl(r, w.p, w.n);
  bs(&r->o, "}");
  par_end(r);
  free(w.p);
  while (j < n && deflist_line(L[j])) {
    int k = j + 1;
    while (k < n && !blank(L[k]) && !deflist_line(L[k]) && !starts_block(L[k])) k++;
    Sl first = adv(L[j], ind_of(L[j]) + 2);
    WBuf d = {0};
    wput(&d, first.s, first.n);
    for (int q = j + 1; q < k; q++) { Sl y = adv(L[q], ind_of(L[q])); wputc(&d, '\n'); wput(&d, y.s, y.n); }
    par_start(r, li + 480, 0, 80, NULL, NULL);
    inl(r, d.p, d.n);
    par_end(r);
    free(d.p);
    j = k;
    int q = j;
    while (q < n && blank(L[q])) q++;
    if (q > j && q < n && deflist_line(L[q])) j = q;
  }
  r->sb_next = 120;
  return j;
}

static void blocks(R *r, Sl *L, int n, int li) {
  int i = 0;
  while (i < n) {
    Sl l = L[i], t;
    if (blank(l)) { i++; continue; }
    int ind = ind_of(l), h, fl;
    wchar_t fc;
    LM m;
    if (ind >= 4) {
      int j = i;
      while (j < n && (blank(L[j]) || ind_of(L[j]) >= 4)) j++;
      int e = j;
      while (e > i && blank(L[e - 1])) e--;
      code_block(r, L + i, e - i, 4, li);
      i = j; continue;
    }
    if (fence(l, &fc, &fl)) {
      int j = i + 1;
      while (j < n && !fence_close(L[j], fc, fl)) j++;
      code_block(r, L + i + 1, j - i - 1, ind, li);
      i = j < n ? j + 1 : j; continue;
    }
    if (l.n - ind >= 4 && !wcsncmp(l.s + ind, L"<!--", 4)) {
      int j = i;
      while (j < n && !sl_has(L[j], L"-->")) j++;
      i = j + 1; continue;
    }
    if ((h = atx(l, &t))) { heading(r, h, t.s, t.n, li); i++; continue; }
    if (is_hr(l)) { hr(r, li); i++; continue; }
    if (is_quote(l)) { i = quote_block(r, L, n, i, li); continue; }
    if (listm(l, &m)) { i = list_block(r, L, n, i, li); continue; }
    if (i + 1 < n && has_pipe(l) && is_table(l, L[i + 1])) {
      int j = i + 2;
      while (j < n && !blank(L[j]) && has_pipe(L[j])) j++;
      table_block(r, L + i, j - i, li);
      i = j; continue;
    }
    int j = i + 1, sx = 0;
    while (j < n) {
      Sl x = L[j];
      if (blank(x)) break;
      if ((sx = setext(x))) break;
      if (starts_block(x) || deflist_line(x)) break;
      if (j + 1 < n && has_pipe(x) && is_table(x, L[j + 1])) break;
      j++;
    }
    if (sx) {
      WBuf w = join(L + i, j - i);
      heading(r, sx, w.p, w.n, li);
      free(w.p);
      i = j + 1; continue;
    }
    if (j < n && deflist_line(L[j])) { i = deflist(r, L, n, i, j, li); continue; }
    paragraph(r, L + i, j - i, li);
    i = j;
  }
}

/* Shared colors for the window, editor and Markdown preview. */
typedef struct {
  COLORREF page, ink, bar, label, subtle, divider, hover, pressed, mark, markInk, alert, accent;
  COLORREF rtf[20];
} Palette;
static Palette colors;

static COLORREF blend(COLORREF a, COLORREF b, int percent) {
  int p = 100 - percent;
  return RGB((p*GetRValue(a)+percent*GetRValue(b)+50)/100,
             (p*GetGValue(a)+percent*GetGValue(b)+50)/100,
             (p*GetBValue(a)+percent*GetBValue(b)+50)/100);
}

static COLORREF system_accent(void) {
  /* The saved accent is ABGR. The public DWM API returns the composition
     window color (ARGB), which can be darker than the user's choice. */
  DWORD value, size = sizeof value;
  if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM",
                   L"AccentColor", RRF_RT_REG_DWORD, NULL, &value, &size) == ERROR_SUCCESS)
    return value & 0x00ffffff;
  BOOL opaque;
  if (SUCCEEDED(DwmGetColorizationColor(&value, &opaque)))
    return RGB(value >> 16, value >> 8, value);
  return GetSysColor(COLOR_HOTLIGHT);
}

static double linear_channel(BYTE channel) {
  double c = channel / 255.0;
  return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}

static double luminance(COLORREF c) {
  return 0.2126 * linear_channel(GetRValue(c)) + 0.7152 * linear_channel(GetGValue(c)) +
         0.0722 * linear_channel(GetBValue(c));
}

/* Keep accent text legible even on the shaded rows of Markdown tables. */
static COLORREF link_color(COLORREF accent, COLORREF paper, COLORREF ink, BOOL dim) {
  double bg = luminance(blend(paper, ink, 7)) + 0.05;
  for (int i = dim ? 32 : 0; i < 100; i += 4) {
    COLORREF link = blend(accent, ink, i);
    double fg = luminance(link) + 0.05;
    if (dim ? fg >= 4.5 * bg : bg >= 4.5 * fg) return link;
  }
  return ink;
}

/* Named dark visual styles vary with the installed Windows theme. Accept a
   foreground/background pair only if it actually describes a dark surface. */
static void dark_pair(const wchar_t *name, int background, int text, COLORREF *paper, COLORREF *ink) {
  if (!ux.open || !ux.color || !ux.close) return;
  HTHEME style = ux.open(NULL, name);
  if (!style) return;
  COLORREF bg, fg;
  BOOL ok = SUCCEEDED(ux.color(style, background, 1, TMT_FILLCOLOR, &bg)) &&
            SUCCEEDED(ux.color(style, text, 1, TMT_TEXTCOLOR, &fg)) &&
            GetRValue(bg) + GetGValue(bg) + GetBValue(bg) < 3*112 &&
            GetRValue(fg) + GetGValue(fg) + GetBValue(fg) > 3*176;
  ux.close(style);
  if (ok) { *paper = bg; *ink = fg; }
}

static void set_palette(COLORREF accent, BOOL contrast) {
  COLORREF bg = GetSysColor(COLOR_WINDOW), fg = GetSysColor(COLOR_WINDOWTEXT);
  int dim = dark && !contrast;
  highContrast = contrast;
  darkControls = dim;
  colors.accent = contrast ? GetSysColor(COLOR_HOTLIGHT) : accent;
  if (dim) {
    /* Seed the same raw colors returned by the Windows dark visual styles.
       A missing class or API leaves its pair intact. All derived colors,
       including the toolbar adjustment, use the same path either way. */
    colors.bar = RGB(56, 56, 56);
    colors.page = RGB(33, 33, 33);
    colors.label = colors.ink = RGB(255, 255, 255);
    dark_pair(L"DarkMode::Toolbar", TP_BUTTON, TP_BUTTON, &colors.bar, &colors.label);
    dark_pair(L"DarkMode_Explorer::Edit", EP_BACKGROUND, EP_EDITTEXT, &colors.page, &colors.ink);
    /* Explorer's command strip is darker than the classic Toolbar surface. */
    colors.bar = blend(fg, colors.bar, 45);
  } else {
    colors.page = bg;
    colors.ink = fg;
    colors.bar = GetSysColor(COLOR_BTNFACE);
    colors.label = GetSysColor(COLOR_BTNTEXT);
  }
  colors.subtle = contrast ? colors.label : blend(colors.bar, colors.label, 68);
  colors.divider = contrast ? colors.label : blend(colors.bar, colors.label, 13);
  /* Explorer uses a neutral overlay: #191919 becomes #272727 on hover. */
  colors.hover = contrast ? colors.bar : blend(colors.bar, colors.label, dim ? 6 : 4);
  colors.pressed = contrast ? colors.bar : blend(colors.bar, colors.label, dim ? 10 : 7);
  colors.mark = contrast ? GetSysColor(COLOR_HIGHLIGHT) : RGB(255,244,79);
  colors.markInk = contrast ? GetSysColor(COLOR_HIGHLIGHTTEXT) : RGB(0,0,0);
  colors.alert = contrast ? fg : dim ? RGB(255,153,164) : RGB(173,26,31);

  COLORREF ink = colors.ink, paper = colors.page;
  COLORREF link = contrast ? colors.accent : link_color(accent, paper, ink, dim);
  COLORREF muted = contrast ? ink : blend(paper, ink, 71);
  COLORREF edge = contrast ? ink : blend(paper, ink, 17);
  COLORREF block = contrast ? paper : blend(paper, ink, 5);
  COLORREF good = contrast ? ink : dim ? RGB(134,216,148) : RGB(17,112,37);
  /* 1-based RTF indices: 1-5 text/link/code/block/quote, 6-10 border/header/
     highlight/rule/quote bar, 11-14 task/code fill/title/stripe, 15-19 alerts, 20 marker ink. */
  const COLORREF rtf[] = {
    ink, link, ink, block, muted, edge,
    contrast ? paper : blend(paper,ink,7), colors.mark, edge,
    contrast ? ink : blend(paper,ink,36), good, block, ink,
    contrast ? paper : blend(paper,ink,2), link, good, ink,
    contrast ? ink : dim ? RGB(255,206,96) : RGB(137,82,0), colors.alert, colors.markInk
  };
  _Static_assert(ARRAYSIZE(colors.rtf) == ARRAYSIZE(rtf), "RTF palette size");
  memcpy(colors.rtf, rtf, sizeof rtf);
}

static void read_palette(void) {
  HIGHCONTRASTW hc = { .cbSize = sizeof hc };
  BOOL contrast = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof hc, &hc, 0) &&
                  (hc.dwFlags & HCF_HIGHCONTRASTON);
  set_palette(contrast ? 0 : system_accent(), contrast);
}

static const char RTF_HEAD[] =
  "{\\rtf1\\ansi\\ansicpg1252\\deff0\\uc1"
  "{\\fonttbl{\\f0\\fswiss\\fcharset0 Segoe UI;}{\\f1\\fmodern\\fcharset0 Consolas;}"
  "{\\f2\\fnil\\fcharset0 Segoe UI Symbol;}{\\f3\\fnil\\fcharset0 Segoe UI Emoji;}}"
  "{\\colortbl;";

static char *md_to_rtf(const wchar_t *src, int avail, size_t *outlen) {
  WBuf t = {0};
  int col = 0;
  wput(&t, L"", 0);
  for (const wchar_t *p = src; *p; p++) {       /* tabs -> spaces (tab stop 4) */
    if (*p == '\t') { int k = 4 - (col % 4); while (k--) { wputc(&t, ' '); col++; } }
    else { wputc(&t, *p); col = *p == '\n' ? 0 : col + 1; }
  }
  int nl = 1;
  for (int k = 0; k < t.n; k++) if (t.p[k] == '\n') nl++;
  Sl *L = (Sl *)malloc(sizeof(Sl) * (size_t)nl);
  if (!L) oom();
  int n = 0, st = 0;
  for (int k = 0; k <= t.n; k++)
    if (k == t.n || t.p[k] == '\n') { L[n].s = t.p + st; L[n].n = k - st; n++; st = k + 1; }

  pclear(&g_refs); pclear(&g_foots); pclear(&g_links); pclear(&g_heads);

  /* pre-pass: reference link definitions and footnotes */
  wchar_t fc = 0; int fl = 0, infence = 0;
  for (int k = 0; k < n; k++) {
    Sl x = L[k];
    if (infence) { if (fence_close(x, fc, fl)) infence = 0; continue; }
    if (fence(x, &fc, &fl)) { infence = 1; continue; }
    int i0 = ind_of(x);
    if (i0 > 3 || i0 >= x.n || x.s[i0] != '[') continue;
    int q = i0 + 1;
    while (q < x.n && x.s[q] != ']') q++;
    if (q + 1 >= x.n || x.s[q + 1] != ':' || q == i0 + 1) continue;
    const wchar_t *lab = x.s + i0 + 1;
    int ln = q - i0 - 1;
    Sl rest = trim(adv(x, q + 2));
    if (lab[0] == '^') {
      if (ln < 2) continue;
      WBuf fb = {0};
      wput(&fb, rest.s, rest.n);
      int k2 = k + 1;
      while (k2 < n && !blank(L[k2]) && ind_of(L[k2]) >= 2) {
        Sl y = trim(L[k2]);
        wputc(&fb, '\n'); wput(&fb, y.s, y.n);
        L[k2].n = 0; k2++;
      }
      padd(&g_foots, wdup(lab + 1, ln - 1), fb.p);
      L[k].n = 0;
      k = k2 - 1;
    } else {
      if (!rest.n) continue;
      int e = 0;
      if (rest.s[0] == '<') {
        e = 1;
        while (e < rest.n && rest.s[e] != '>') e++;
        padd(&g_refs, wdup(lab, ln), wdup(rest.s + 1, e - 1));
      } else {
        while (e < rest.n && rest.s[e] != ' ') e++;
        padd(&g_refs, wdup(lab, ln), wdup(rest.s, e));
      }
      L[k].n = 0;
    }
  }

  R r;
  memset(&r, 0, sizeof r);
  r.avail = avail;
  r.at_start = 1;
  bs(&r.o, RTF_HEAD);
  for (int i = 0; i < (int)ARRAYSIZE(colors.rtf); i++) {
    COLORREF c = colors.rtf[i];
    bf(&r.o, "\\red%d\\green%d\\blue%d;", GetRValue(c), GetGValue(c), GetBValue(c));
  }
  bs(&r.o, "}\\viewkind4\n");
  blocks(&r, L, n, 0);
  if (g_foots.n) {
    hr(&r, 0);
    for (int k = 0; k < g_foots.n; k++) {
      par_start(&r, 0, 0, 60, NULL, NULL);
      bf(&r.o, "{\\fs18 {\\super\\cf2 [%d]} ", k + 1);
      inl(&r, g_foots.v[k].b, (int)wcslen(g_foots.v[k].b));
      bs(&r.o, "}");
      par_end(&r);
    }
  }
  bs(&r.o, "}");
  free(L);
  free(t.p);
  *outlen = r.o.n;
  return r.o.p;
}

/* ------------------------------------------------------------------ */
/* file                                                                 */
/* ------------------------------------------------------------------ */
static void show_err(const wchar_t *fmt, const wchar_t *arg) {
  wchar_t msg[PATHMAX + 256];
  _snwprintf(msg, PATHMAX + 256, fmt, arg);
  msg[PATHMAX + 255] = 0;
  MessageBoxW(g_wnd, msg, APP_NAME, MB_ICONERROR);
}

static wchar_t *decode_text(const unsigned char *b, DWORD n, int *enc, int *crlf) {
  wchar_t *w;
  int wn;
  if (n >= 2 && b[0] == 0xFF && b[1] == 0xFE) {
    *enc = ENC_UTF16;
    wn = (int)((n - 2) / 2);
    w = (wchar_t *)malloc(((size_t)wn + 1) * sizeof(wchar_t));
    if (!w) oom();
    memcpy(w, b + 2, (size_t)wn * sizeof(wchar_t));
  } else {
    const char *p = (const char *)b;
    int len = (int)n, cp = CP_UTF8, fl = MB_ERR_INVALID_CHARS;
    *enc = ENC_UTF8;
    if (n >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF) { p += 3; len -= 3; *enc = ENC_UTF8BOM; }
    wn = len ? MultiByteToWideChar(cp, fl, p, len, NULL, 0) : 0;
    if (len && !wn) { cp = CP_ACP; fl = 0; *enc = ENC_ANSI; wn = MultiByteToWideChar(cp, fl, p, len, NULL, 0); }
    w = (wchar_t *)malloc(((size_t)wn + 1) * sizeof(wchar_t));
    if (!w) oom();
    if (wn) MultiByteToWideChar(cp, fl, p, len, w, wn);
  }
  int k = 0, c = 0;
  for (int i = 0; i < wn; i++) {
    if (w[i] == '\r') { if (i + 1 < wn && w[i + 1] == '\n') { c++; continue; } w[k++] = '\n'; }
    else if (w[i]) w[k++] = w[i];
  }
  w[k] = 0;
  *crlf = c > 0 || k == 0;
  return w;
}

static void set_path(const wchar_t *p) {
  if (!GetFullPathNameW(p, PATHMAX, g_path, NULL)) wcsncpy(g_path, p, PATHMAX - 1);
  wcscpy(g_dir, g_path);
  wchar_t *s = wcsrchr(g_dir, '\\');
  if (s) *s = 0;
}

static void update_title(void) {
  wchar_t t[PATHMAX + 64];
  const wchar_t *name = g_path[0] ? wcsrchr(g_path, '\\') : NULL;
  name = name ? name + 1 : (g_path[0] ? g_path : ui_text(L"Untitled", L"Без имени"));
  _snwprintf(t, PATHMAX + 64, L"%ls%ls \u2014 %ls", g_dirty ? L"\u25CF " : L"", name, APP_NAME);
  t[PATHMAX + 63] = 0;
  SetWindowTextW(g_wnd, t);
}

/* Use CR for formatting, LF for Markdown, or zero for the raw RichEdit
   offsets used in search and position mapping. Only an empty raw read
   returns NULL: an empty editor still needs a writable string. */
static wchar_t *control_text(wchar_t newline, LONG *length) {
  GETTEXTLENGTHEX gl = { GTL_NUMCHARS | GTL_PRECISE, 1200 };
  LRESULT len = SendMessageW(g_re, EM_GETTEXTLENGTHEX, (WPARAM)&gl, 0);
  if (len <= 0 && !newline) return NULL;
  if (len < 0) len = 0;
  wchar_t *b = malloc(((size_t)len + 1) * sizeof *b);
  if (!b) oom();
  GETTEXTEX gt = { (DWORD)((len + 1) * sizeof *b), newline ? GT_DEFAULT : GT_RAWTEXT, 1200, NULL, NULL };
  LRESULT got = SendMessageW(g_re, EM_GETTEXTEX, (WPARAM)&gt, (LPARAM)b);
  if (got < 0) got = 0;
  b[got] = 0;
  if (newline) {
    for (LRESULT i = 0; i < got; i++)
      if (b[i] == '\r' || b[i] == '\v') b[i] = newline;
  }
  if (length) *length = (LONG)got;
  return b;
}

static wchar_t *editor_text(void) {
  return control_text('\n', NULL);
}

static wchar_t *raw_text(LONG *length) {
  return control_text(0, length);
}

static wchar_t *re_text(int *len) {
  LONG n;
  wchar_t *b = control_text('\r', &n);
  *len = (int)n;
  return b;
}

static void pull_text(void) {
  if (!g_edit || !SendMessageW(g_re, EM_GETMODIFY, 0, 0)) return;
  wchar_t *b=editor_text();
  free(g_src);
  g_src=b;
  SendMessageW(g_re, EM_SETMODIFY, FALSE, 0);
}

static int write_bytes(const wchar_t *path, const void *data, DWORD n) {
  HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
  if (h == INVALID_HANDLE_VALUE) return 0;
  DWORD wr = 0;
  BOOL ok = WriteFile(h, data, n, &wr, NULL) && wr == n;
  ok = CloseHandle(h) && ok;
  return ok;
}

static int save_file(const wchar_t *path) {
  pull_text();
  size_t n = wcslen(g_src), extra = 0;
  if (g_crlf) for (size_t i = 0; i < n; i++) if (g_src[i] == '\n') extra++;
  wchar_t *t = (wchar_t *)malloc((n + extra + 1) * sizeof(wchar_t));
  if (!t) oom();
  size_t k = 0;
  for (size_t i = 0; i < n; i++) { if (g_crlf && g_src[i] == '\n') t[k++] = '\r'; t[k++] = g_src[i]; }
  t[k] = 0;
  char *bytes = NULL;
  DWORD bn = 0;
  if (g_enc == ENC_ANSI) {
    BOOL used = FALSE;
    int m = k ? WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, t, (int)k, NULL, 0, NULL, &used) : 0;
    if (!used) {
      bytes = (char *)malloc((size_t)m + 1);
      if (!bytes) oom();
      if (m) WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, t, (int)k, bytes, m, NULL, NULL);
      bn = (DWORD)m;
    } else g_enc = ENC_UTF8;    /* has characters outside ANSI: save as UTF-8 */
  }
  if (g_enc == ENC_UTF16) {
    bn = (DWORD)(2 + k * 2);
    bytes = (char *)malloc(bn);
    if (!bytes) oom();
    bytes[0] = (char)0xFF; bytes[1] = (char)0xFE;
    memcpy(bytes + 2, t, k * 2);
  } else if (g_enc != ENC_ANSI) {
    int bom = g_enc == ENC_UTF8BOM ? 3 : 0;
    int m = k ? WideCharToMultiByte(CP_UTF8, 0, t, (int)k, NULL, 0, NULL, NULL) : 0;
    bytes = (char *)malloc((size_t)m + 4);
    if (!bytes) oom();
    if (bom) memcpy(bytes, "\xEF\xBB\xBF", 3);
    if (m) WideCharToMultiByte(CP_UTF8, 0, t, (int)k, bytes + bom, m, NULL, NULL);
    bn = (DWORD)(m + bom);
  }
  free(t);
  /* write to a temporary file, then replace (the original is not corrupted on failure) */
  wchar_t tmp[PATHMAX + 16];
  _snwprintf(tmp, PATHMAX + 16, L"%ls.mdrtmp", path);
  tmp[PATHMAX + 15] = 0;
  int ok = 0;
  if (write_bytes(tmp, bytes, bn)) {
    if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES)
      ok = ReplaceFileW(path, tmp, NULL, REPLACEFILE_IGNORE_MERGE_ERRORS, NULL, NULL) || MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING);
    else ok = MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING);
    if (!ok) DeleteFileW(tmp);
  }
  if (!ok) ok = write_bytes(path, bytes, bn);
  free(bytes);
  if (!ok) { show_err(ui_text(L"Could not save the file:\n%ls", L"Не удалось сохранить файл:\n%ls"), path); return 0; }
  return 1;
}

/* ------------------------------------------------------------------ */
/* RichEdit: display modes                                              */
/* ------------------------------------------------------------------ */
typedef struct { const char *p; size_t n, pos; } StreamSrc;
static DWORD CALLBACK stream_cb(DWORD_PTR cookie, LPBYTE buf, LONG cb, LONG *pcb) {
  StreamSrc *s = (StreamSrc *)cookie;
  size_t k = s->n - s->pos;
  if (k > (size_t)cb) k = (size_t)cb;
  memcpy(buf, s->p + s->pos, k);
  s->pos += k;
  *pcb = (LONG)k;
  return 0;
}

static int re_width(void) { RECT rc; GetClientRect(g_re, &rc); return rc.right; }

static int calc_avail(void) {
  int zn = 0, zd = 0;
  SendMessageW(g_re, EM_GETZOOM, (WPARAM)&zn, (LPARAM)&zd);
  int px = re_width() - 2 * S(MARGIN);
  if (px < 200) px = 200;
  int tw = MulDiv(px, 1440, g_dpi);
  if (zn > 0 && zd > 0) tw = MulDiv(tw, zd, zn);
  return tw - 80;
}

static void set_rect(void) {
  RECT rc;
  GetClientRect(g_re, &rc);
  int m = S(MARGIN);
  if (rc.right > 3 * m) { rc.left += m; rc.right -= m; }
  /* A top inset here would clip every line as it scrolls under the toolbar. */
  SendMessageW(g_re, EM_SETRECT, 0, (LPARAM)&rc);
}

static void layout(void);
static void refresh_status(void);

/* RichEdit counts hidden field instructions and table boundaries in character
   offsets. Compare its raw text with the actual source, in document order, so
   identical paragraphs don't all resolve to the first occurrence. */
typedef struct {
  CHARRANGE sel;
  LONG anchor;
  int y;                         /* relative to the document viewport */
  int clippedHeight;             /* height of an image line starting above the viewport */
} ReadingPlace;
static ReadingPlace previousPlace, returnedPlace, resizePlace;
static int canReturn;

static int char_y(LONG cp) {
  POINTL pt = {0};
  SendMessageW(g_re, EM_POSFROMCHAR, (WPARAM)&pt, cp);
  return pt.y;
}

static int line_height_at(LONG cp) {
  LONG line = (LONG)SendMessageW(g_re, EM_EXLINEFROMCHAR, 0, cp);
  LONG next = (LONG)SendMessageW(g_re, EM_LINEINDEX, line + 1, 0);
  if (next > cp) return char_y(next) - char_y(cp);
  /* The picture can be the entire document, with no following line. */
  SCROLLINFO si = { .cbSize = sizeof si, .fMask = SIF_RANGE | SIF_POS };
  if (!GetScrollInfo(g_re, SB_VERT, &si)) return 0;
  return maxi(0, si.nMax + 1 - si.nPos - char_y(cp));
}

static ReadingPlace reading_place(void) {
  ReadingPlace p = {0};
  RECT r;
  SendMessageW(g_re, EM_GETRECT, 0, (LPARAM)&r);
  SendMessageW(g_re, EM_EXGETSEL, 0, (LPARAM)&p.sel);
  p.anchor = p.sel.cpMin;
  int y = char_y(p.anchor);
  if (y < r.top || y >= r.bottom) {
    /* Scrolling alone leaves the old caret behind. Follow the visible text. */
    POINTL pt = { (r.left + r.right) / 2, (r.top + r.bottom) / 2 };
    p.anchor = (LONG)SendMessageW(g_re, EM_CHARFROMPOS, 0, (LPARAM)&pt);
    if (p.anchor < 0) p.anchor = 0;
    y = char_y(p.anchor);
  }
  p.y = y;
  if (!g_edit && y < r.top) p.clippedHeight = line_height_at(p.anchor);
  return p;
}

static void restore_place(ReadingPlace p) {
  SendMessageW(g_re, EM_EXSETSEL, 0, (LPARAM)&p.sel);
  RECT r;
  SendMessageW(g_re, EM_GETRECT, 0, (LPARAM)&r);
  int target = p.y;
  /* When the viewport is inside a tall picture, preserve the fraction
     already scrolled through instead of jumping back to its top. */
  if (!g_edit && p.clippedHeight > 0)
    target = MulDiv(p.y, line_height_at(p.anchor), p.clippedHeight);
  else if (target < r.top) target = r.top;
  if (target >= r.bottom) target = r.bottom - 1;
  /* Measure after selection, focus and toolbar layout, all of which may scroll. */
  int dy = char_y(p.anchor) - target;
  POINT scroll = {0};
  SendMessageW(g_re, EM_GETSCROLLPOS, 0, (LPARAM)&scroll);
  scroll.y = maxi(0, scroll.y + dy);
  SendMessageW(g_re, EM_SETSCROLLPOS, 0, (LPARAM)&scroll);
}

static int view_separator(wchar_t c) {
  return c <= ' ' || c == 0xa0 || c == 0x2022 || c == 0x25e6 ||
         c == 0x25aa || (c >= 0xfff9 && c <= 0xfffc);
}

static const wchar_t *skip_tag(const wchar_t *s) {
  const wchar_t *p = s + 1;
  if (*p == '/') p++;
  while (iswalnum(*p) || *p == '-') p++;
  if (*p != '>' && *p != ' ' && *p != '/') return s + 1; /* e.g. <https://...> */
  while (*p && *p != '>' && *p != '\n' && *p != '<') p++;
  return *p == '>' ? p + 1 : s + 1;
}

static int reference_line(const wchar_t *s) {
  if (*s != '[' || (s != g_src && s[-1] != '\n')) return 0;
  const wchar_t *end = s + 1 + wcscspn(s + 1, L"]\n");
  return end[0] == ']' && end[1] == ':';
}

/* Walk matching runs, skipping Markdown syntax and generated RichEdit text.
   For a gap (e.g. a hidden URL), use the nearest visible boundary. */
static LONG map_offset(const wchar_t *view, LONG cp, int toEdit) {
  const wchar_t *s = g_src, *v = view;
  LONG prev = 0, mapped = 0;
  while (*s && *v) {
    if (*v == 'H' && !wcsncmp(v, L"HYPERLINK \"", 11) && wcsncmp(s, v, 11)) {
      const wchar_t *end = wcschr(v + 11, '"');
      if (end) { v = end + 1; continue; }
    }
    if (*s == *v || (issp(*s) && (*v == ' ' || *v == '\r' || *v == '\v'))) {
      LONG from = (LONG)(toEdit ? v - view : s - g_src);
      LONG to = (LONG)(toEdit ? s - g_src : v - view);
      if (from >= cp) {
        if (prev && (cp - prev < from - cp || (cp == prev && view_separator(*v)))) return mapped;
        return to;
      }
      prev = from + 1;
      mapped = to + 1;
      s++; v++;
    } else if (reference_line(s)) {
      s += wcscspn(s, L"\n");
    } else if (*s == '^' && s > g_src && s[-1] == '[' && v > view && v[-1] == '[' && iswdigit(*v)) {
      s += wcscspn(s, L"]\n");
      while (iswdigit(*v)) v++;
    } else if (view_separator(*v)) v++;
    else if (issp(*s)) s++;
    else if ((*v == 0x2610 || *v == 0x2611) && s[0] == '[' && s[1] && s[2] == ']') {
      s += 3; v++;
    } else if (*s == '(' && s > g_src && s[-1] == ']') {
      int level = 1;
      for (s++; *s && *s != '\n' && level; s++) {
        if (*s == '\\' && s[1]) s++;
        else if (*s == '(') level++;
        else if (*s == ')') level--;
      }
    } else if (!wcsncmp(s, L"<!--", 4)) {
      const wchar_t *end = wcsstr(s + 4, L"-->");
      if (!end) break;
      s = end + 3;
    } else if (*s == '<') s = skip_tag(s);
    else if (isapunct(*s)) s++;
    else {
      /* Generated labels, entities and reference definitions can differ on
         both sides. Prefer a nearby shared run over a single stray letter. */
      int ds = 0, dv = 0, best = 256;
      for (int b = 0; b < 48 && b < best && v[b]; b++) {
        if (view_separator(v[b])) continue;
        for (int a = 0; a + b < best && s[a]; a++) {
          if (s[a] == v[b] && !wcsncmp(s + a, v + b, 3)) {
            ds = a; dv = b; best = a + b;
            break;
          }
        }
      }
      if (ds || dv) { s += ds; v += dv; }
      else { s++; v++; }
    }
  }
  return mapped;
}

static ReadingPlace convert_place(ReadingPlace p, int toEdit) {
  LONG n;
  wchar_t *v = raw_text(&n);
  if (!v) return (ReadingPlace){0};
  int selected = p.sel.cpMax > p.sel.cpMin;
  p.anchor = map_offset(v, p.anchor, toEdit);
  if (selected) {
    p.sel.cpMin = map_offset(v, p.sel.cpMin, toEdit);
    p.sel.cpMax = map_offset(v, p.sel.cpMax - 1, toEdit) + 1;
    LONG limit = toEdit ? (LONG)wcslen(g_src) : (LONG)n;
    if (p.sel.cpMax > limit) p.sel.cpMax = limit;
  } else p.sel.cpMin = p.sel.cpMax = p.anchor;
  free(v);
  return p;
}

static const wchar_t *toggle_action(int editing) {
  return editing ? ui_text(L"View", L"Просмотр") : ui_text(L"Edit", L"Редактировать");
}

static const wchar_t *button_label(int id) {
  switch (id) {
  case ID_BACK: return ui_text(L"Back", L"Назад");
  case ID_FORWARD: return ui_text(L"Forward", L"Вперёд");
  case ID_TOGGLE: return toggle_action(g_edit);
  case ID_OPEN: return ui_text(L"Open", L"Открыть");
  case ID_SAVE: return ui_text(L"Save", L"Сохранить");
  case ID_THEME: return ui_text(L"Theme", L"Тема");
  case ID_ABOUT: return ui_text(L"About MD Reader", L"О программе MD Reader");
  default: return L"";
  }
}

/* The current location lives in RichEdit. Entries before navPos lead back,
   the remaining ones lead forward. Store positions, not copies of documents. */
typedef struct { wchar_t *path; ReadingPlace place; int dpi; } Visit;
static Visit visits[100];
static int navPos, navCount;

static void navigation_buttons(void) {
  SendMessageW(g_mainBar, TB_ENABLEBUTTON, ID_BACK, !g_edit && navPos > 0);
  SendMessageW(g_mainBar, TB_ENABLEBUTTON, ID_FORWARD, !g_edit && navPos < navCount);
}

static void clear_history(void) {
  while (navCount) free(visits[--navCount].path);
  navPos = 0;
}

static void ui_mode_changed(void) {
  navigation_buttons();
  TBBUTTONINFOW info = { .cbSize = sizeof info, .dwMask = TBIF_TEXT };
  info.pszText = (LPWSTR)button_label(ID_TOGGLE);
  SendMessageW(g_mainBar, TB_SETBUTTONINFOW, ID_TOGGLE, (LPARAM)&info);
  layout();
  ShowWindow(g_formatBar, g_edit ? SW_SHOWNA : SW_HIDE);
  InvalidateRect(g_wnd, NULL, FALSE);
}

static void render_view(int keepScroll) {
  ReadingPlace place = keepScroll ? reading_place() : (ReadingPlace){0};
  canReturn = 0;
  int zn = 0, zd = 0;
  SendMessageW(g_re, EM_GETZOOM, (WPARAM)&zn, (LPARAM)&zd);
  const wchar_t *src = g_src ? g_src : L"";
  size_t len = 0;
  char *rtf = md_to_rtf(src, calc_avail(), &len);
  g_renderW = re_width();
  g_loading = 1;
  SendMessageW(g_re, WM_SETREDRAW, FALSE, 0);
  /* A read-only RichEdit silently drops embedded pictures on EM_STREAMIN.
     The previous preview left it read-only, unlike a switch from the editor. */
  SendMessageW(g_re, EM_SETREADONLY, FALSE, 0);
  SetWindowTextW(g_re, L"");
  SendMessageW(g_re, EM_EMPTYUNDOBUFFER, 0, 0);
  SendMessageW(g_re, EM_SETTEXTMODE, TM_RICHTEXT | TM_MULTILEVELUNDO | TM_MULTICODEPAGE, 0);
  StreamSrc ss = { rtf, len, 0 };
  EDITSTREAM es = { (DWORD_PTR)&ss, 0, stream_cb };
  SendMessageW(g_re, EM_STREAMIN, SF_RTF, (LPARAM)&es);
  free(rtf);
  SendMessageW(g_re, EM_SETREADONLY, TRUE, 0);
  SendMessageW(g_re, EM_EMPTYUNDOBUFFER, 0, 0);
  SendMessageW(g_re, EM_SETMODIFY, FALSE, 0);
  if (zn > 0 && zd > 0) SendMessageW(g_re, EM_SETZOOM, (WPARAM)zn, (LPARAM)zd);
  SendMessageW(g_re, WM_SETREDRAW, TRUE, 0);
  InvalidateRect(g_re, NULL, TRUE);
  g_loading = 0;
  g_edit = 0;
  if (GetFocus() == g_re) HideCaret(g_re);
  countStale=1;
  ui_mode_changed();
  if (keepScroll) restore_place(place);
}

static void enter_edit(void) {
  int zn = 0, zd = 0;
  SendMessageW(g_re, EM_GETZOOM, (WPARAM)&zn, (LPARAM)&zd);
  g_loading = 1;
  SendMessageW(g_re, WM_SETREDRAW, FALSE, 0);
  SetWindowTextW(g_re, L"");
  SendMessageW(g_re, EM_EMPTYUNDOBUFFER, 0, 0);
  SendMessageW(g_re, EM_SETTEXTMODE, TM_PLAINTEXT | TM_MULTILEVELUNDO | TM_MULTICODEPAGE, 0);

  CHARFORMAT2W cf;
  memset(&cf, 0, sizeof cf);
  cf.cbSize = sizeof cf;
  cf.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR | CFM_BOLD | CFM_ITALIC | CFM_UNDERLINE | CFM_STRIKEOUT | CFM_BACKCOLOR | CFM_LINK | CFM_CHARSET;
  cf.dwEffects = CFE_AUTOBACKCOLOR;
  cf.yHeight = 220;
  cf.crTextColor = colors.ink;
  cf.bCharSet = DEFAULT_CHARSET;
  wcscpy(cf.szFaceName, L"Consolas");
  SendMessageW(g_re, EM_SETCHARFORMAT, SCF_DEFAULT, (LPARAM)&cf);
  SendMessageW(g_re, EM_SETCHARFORMAT, SCF_ALL, (LPARAM)&cf);

  PARAFORMAT2 pf;
  memset(&pf, 0, sizeof pf);
  pf.cbSize = sizeof pf;
  pf.dwMask = PFM_STARTINDENT | PFM_RIGHTINDENT | PFM_OFFSET | PFM_SPACEBEFORE | PFM_SPACEAFTER |
              PFM_LINESPACING | PFM_ALIGNMENT | PFM_BORDER | PFM_TABSTOPS | PFM_SHADING | PFM_NUMBERING;
  pf.wAlignment = PFA_LEFT;
  pf.bLineSpacingRule = 5;
  pf.dyLineSpacing = 24;            /* 1.2 lines */
  pf.cTabCount = 32;
  for (int k = 0; k < 32; k++) pf.rgxTabs[k] = (k + 1) * 528;
  SendMessageW(g_re, EM_SETSEL, 0, -1);
  SendMessageW(g_re, EM_SETPARAFORMAT, 0, (LPARAM)&pf);

  size_t n = g_src ? wcslen(g_src) : 0;
  wchar_t *t = (wchar_t *)malloc((n + 1) * sizeof(wchar_t));
  if (!t) oom();
  for (size_t i = 0; i < n; i++) t[i] = g_src[i] == '\n' ? '\r' : g_src[i];
  t[n] = 0;
  SetWindowTextW(g_re, t);
  free(t);

  SendMessageW(g_re, EM_SETREADONLY, FALSE, 0);
  SendMessageW(g_re, EM_EMPTYUNDOBUFFER, 0, 0);
  SendMessageW(g_re, EM_SETMODIFY, FALSE, 0);
  if (zn > 0 && zd > 0) SendMessageW(g_re, EM_SETZOOM, (WPARAM)zn, (LPARAM)zd);
  SendMessageW(g_re, WM_SETREDRAW, TRUE, 0);
  InvalidateRect(g_re, NULL, TRUE);
  g_loading = 0;
  g_edit = 1;
  countStale=1;
  ui_mode_changed();
}

static void toggle_mode(void) {
  ReadingPlace from = reading_place(), dest;
  /* An immediate return must be exact even inside invisible Markdown syntax. */
  int back = canReturn && from.anchor == returnedPlace.anchor && from.y == returnedPlace.y &&
             from.sel.cpMin == returnedPlace.sel.cpMin && from.sel.cpMax == returnedPlace.sel.cpMax;
  if (g_edit) {
    pull_text();
    render_view(0);
    dest = back ? previousPlace : convert_place(from, 0);
  } else {
    dest = back ? previousPlace : convert_place(from, 1);
    enter_edit();
    SetFocus(NULL);   /* recreates the text caret */
  }
  SetFocus(g_re);
  restore_place(dest);
  previousPlace = from;
  returnedPlace = reading_place();
  canReturn = 1;
}

static int read_document(const wchar_t *path) {
  DWORD n = 0;
  unsigned char *b = read_all(path, &n, 512u << 20);
  if (!b) { show_err(ui_text(L"Could not open the file:\n%ls", L"Не удалось открыть файл:\n%ls"), path); return 0; }
  int enc, crlf;
  wchar_t *w = decode_text(b, n, &enc, &crlf);
  free(b);
  free(g_src);
  g_src = w;
  g_enc = enc;
  g_crlf = crlf;
  set_path(path);
  g_dirty = 0;
  render_view(0);
  update_title();
  return 1;
}

/* Opening or dropping a file starts a new reading session. */
static int load_file(const wchar_t *path) {
  if (!read_document(path)) return 0;
  clear_history();
  navigation_buttons();
  return 1;
}

static int cmd_save(void) {
  wchar_t p[PATHMAX];
  wcscpy(p, g_path);
  if (!g_path[0]) {
    wcscpy(p, ui_text(L"document.md", L"Документ.md"));
    OPENFILENAMEW of;
    memset(&of, 0, sizeof of);
    of.lStructSize = sizeof of;
    of.hwndOwner = g_wnd;
    of.lpstrFilter = ui_text(
      L"Markdown (*.md)\0*.md;*.markdown\0Text (*.txt)\0*.txt\0All files\0*.*\0",
      L"Markdown (*.md)\0*.md;*.markdown\0Текстовые документы (*.txt)\0*.txt\0Все файлы\0*.*\0");
    of.lpstrFile = p;
    of.nMaxFile = PATHMAX;
    of.lpstrDefExt = L"md";
    of.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&of)) return 0;
  }
  if (!save_file(p)) return 0;
  int firstSave = !g_path[0];
  set_path(p);
  if (firstSave) {
    for (int i = 0; i < navCount; i++) {
      free(visits[i].path);
      visits[i].path = wdup(g_path, (int)wcslen(g_path));
    }
  }
  g_dirty = 0;
  update_title();
  refresh_status(); /* An ANSI save can promote the document to UTF-8. */
  return 1;
}

static int confirm_discard(void) {
  if (!g_dirty) return 1;
  int r = MessageBoxW(g_wnd, ui_text(L"The file has been modified.\nDo you want to save the changes?",
                                    L"Сохранить изменения в файле?"), APP_NAME, MB_YESNOCANCEL | MB_ICONWARNING);
  if (r == IDCANCEL) return 0;
  if (r == IDYES) return cmd_save();
  return 1;
}

static void cmd_open(void) {
  if (!confirm_discard()) return;
  wchar_t p[PATHMAX] = L"";
  OPENFILENAMEW of;
  memset(&of, 0, sizeof of);
  of.lStructSize = sizeof of;
  of.hwndOwner = g_wnd;
  of.lpstrFilter = ui_text(
    L"Markdown (*.md;*.markdown)\0*.md;*.markdown;*.mdown;*.mkd\0Text (*.txt)\0*.txt\0All files\0*.*\0",
    L"Markdown (*.md;*.markdown)\0*.md;*.markdown;*.mdown;*.mkd\0Текстовые документы (*.txt)\0*.txt\0Все файлы\0*.*\0");
  of.lpstrFile = p;
  of.nMaxFile = PATHMAX;
  of.lpstrInitialDir = g_dir[0] ? g_dir : NULL;
  of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
  if (GetOpenFileNameW(&of)) load_file(p);
}

/* Native modeless Find dialog. Windows keeps these buffers until FR_DIALOGTERM. */
static HWND findDialog;
static UINT findMessage;
static FINDREPLACEW findOptions;
static wchar_t findQuery[1024];

static int word_char(wchar_t c) { return c == '_' || IsCharAlphaNumericW(c); }

/* Don't let the floating dialog cover the highlighted line. */
static void uncover_match(CHARRANGE match) {
  RECT dlg, line, overlap;
  if (!findDialog || !GetWindowRect(findDialog, &dlg)) return;
  GetClientRect(g_re, &line);
  POINTL first = {0}, last = {0};
  SendMessageW(g_re, EM_POSFROMCHAR, (WPARAM)&first, match.cpMin);
  SendMessageW(g_re, EM_POSFROMCHAR, (WPARAM)&last, match.cpMax - 1);
  line.top = first.y;
  line.bottom = last.y + S(32);
  if (first.y == last.y && first.x <= last.x) {
    line.left = first.x;
    line.right = last.x + S(20);
  }
  MapWindowPoints(g_re, NULL, (POINT *)&line, 2);
  if (!IntersectRect(&overlap, &dlg, &line)) return;
  MONITORINFO mi = {0};
  mi.cbSize = sizeof mi;
  if (!GetMonitorInfoW(MonitorFromWindow(findDialog, MONITOR_DEFAULTTONEAREST), &mi)) return;
  int height = dlg.bottom - dlg.top;
  int y = line.top - height - S(8);
  if (y < mi.rcWork.top) y = line.bottom + S(8);
  if (y + height > mi.rcWork.bottom) return;
  SetWindowPos(findDialog, NULL, dlg.left, maxi(mi.rcWork.top, y), 0, 0,
               SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static LONG search_range(const wchar_t *text, LONG len, LONG start, const wchar_t *query,
                         int size, DWORD flags) {
  int down = (flags & FR_DOWN) != 0;
  LONG lo = down ? start : 0, hi = down ? len : start;
  while (hi - lo >= size) {
    int offset = FindStringOrdinal(down ? FIND_FROMSTART : FIND_FROMEND, text + lo, hi - lo,
                                   query, size, !(flags & FR_MATCHCASE));
    if (offset < 0) break;
    LONG pos = lo + offset;
    if (!(flags & FR_WHOLEWORD) || ((!pos || !word_char(text[pos - 1])) &&
                                   (pos + size == len || !word_char(text[pos + size])))) return pos;
    if (down) lo = pos + 1;
    else hi = pos + size - 1;
  }
  return -1;
}

static int find_next(const wchar_t *query, DWORD flags) {
  if (!*query) return 0;
  CHARRANGE sel;
  SendMessageW(g_re, EM_EXGETSEL, 0, (LPARAM)&sel);
  int down = (flags & FR_DOWN) != 0, size = (int)wcslen(query);
  LONG start = down ? sel.cpMax : sel.cpMin;
  LONG len;
  wchar_t *text = raw_text(&len);
  if (!text) return 0;

  /* A link's hidden RTF instruction precedes its label. Remove it for search
     (including phrases across links), then map the result back to RichEdit. */
  CHARRANGE *gaps = NULL;
  int gapsUsed = 0;
  if (!g_edit && g_links.n) {
    gaps = malloc((size_t)g_links.n * sizeof *gaps);
    if (!gaps) oom();
    LONG out = 0, rawStart = start;
    for (LONG i = 0; i < len;) {
      if (gapsUsed < g_links.n && text[i] == 'H' && !wcsncmp(text + i, L"HYPERLINK \"", 11)) {
        wchar_t *end = wcschr(text + i + 11, '"');
        if (end) {
          LONG next = (LONG)(end - text) + 1;
          gaps[gapsUsed++] = (CHARRANGE){i, next};
          if (i < rawStart) start -= (next < rawStart ? next : rawStart) - i;
          i = next;
          continue;
        }
      }
      text[out++] = text[i++];
    }
    len = out;
  }
  if (start > len) start = len;
  LONG pos = search_range(text, len, start, query, size, flags);
  if (pos < 0 && start != (down ? 0 : len))
    pos = search_range(text, len, down ? 0 : len, query, size, flags);
  free(text);
  if (pos >= 0) {
    sel = (CHARRANGE){pos, pos + size};
    for (int i = 0; i < gapsUsed; i++) {
      LONG width = gaps[i].cpMax - gaps[i].cpMin;
      if (sel.cpMin >= gaps[i].cpMin) sel.cpMin += width;
      if (sel.cpMax > gaps[i].cpMin) sel.cpMax += width;
    }
    SendMessageW(g_re, EM_EXSETSEL, 0, (LPARAM)&sel);
    SendMessageW(g_re, EM_SCROLLCARET, 0, 0);
    uncover_match(sel);
  }
  free(gaps);
  return pos >= 0;
}

static void cmd_find(void) {
  wchar_t selected[ARRAYSIZE(findQuery)];
  GETTEXTEX gt = { sizeof selected, GT_SELECTION | GT_NOHIDDENTEXT, 1200, NULL, NULL };
  LRESULT n = SendMessageW(g_re, EM_GETTEXTEX, (WPARAM)&gt, (LPARAM)selected);
  int useSelection = n > 0 && n < (LRESULT)ARRAYSIZE(selected) - 1 && !wcspbrk(selected, L"\r\n\v");
  if (findDialog && GetActiveWindow() == findDialog) useSelection = 0;
  if (useSelection) wcscpy(findQuery, selected);
  if (!findDialog) {
    findOptions.lStructSize = sizeof findOptions;
    findOptions.hwndOwner = g_wnd;
    findOptions.lpstrFindWhat = findQuery;
    findOptions.wFindWhatLen = ARRAYSIZE(findQuery);
    findOptions.Flags = FR_DOWN | (findOptions.Flags & (FR_MATCHCASE | FR_WHOLEWORD));
    findDialog = FindTextW(&findOptions);
    if (!findDialog) { MessageBeep(MB_ICONERROR); return; }
  } else if (useSelection) SetDlgItemTextW(findDialog, edt1, findQuery);
  SetActiveWindow(findDialog);
  SetFocus(GetDlgItem(findDialog, edt1));
  SendDlgItemMessageW(findDialog, edt1, EM_SETSEL, 0, -1);
}

/* ------------------------------------------------------------------ */
/* links                                                                */
/* ------------------------------------------------------------------ */
static Visit current_visit(void) {
  return (Visit){wdup(g_path, (int)wcslen(g_path)), reading_place(), g_dpi};
}

static void record_visit(Visit from) {
  while (navCount > navPos) free(visits[--navCount].path);
  if (navPos == (int)ARRAYSIZE(visits)) {
    free(visits[0].path);
    navPos--;
    memmove(visits, visits + 1, navPos * sizeof *visits);
  }
  visits[navPos++] = from;
  navCount = navPos;
  navigation_buttons();
}

static void navigate(int forward) {
  int i = forward ? navPos : navPos - 1;
  if (g_edit || i < 0 || i >= navCount) return;
  Visit to = visits[i];
  int changeFile = _wcsicmp(to.path, g_path) != 0;
  if (changeFile && !confirm_discard()) return;
  Visit from = current_visit();
  if (changeFile && !read_document(to.path)) {
    free(from.path);
    return;
  }
  visits[i] = from;
  navPos += forward ? 1 : -1;
  free(to.path);
  if (!to.place.clippedHeight) to.place.y = MulDiv(to.place.y, g_dpi, to.dpi);
  canReturn = 0;
  SetFocus(g_re);
  restore_place(to.place);
  navigation_buttons();
}

static int goto_anchor(const wchar_t *frag) {
  if (!*frag) {
    SendMessageW(g_re, EM_SETSEL, 0, 0);
    SendMessageW(g_re, WM_VSCROLL, SB_TOP, 0);
    return 1;
  }
  wchar_t dec[512];
  url_decode(frag, (int)wcslen(frag), dec, 512);
  wchar_t *slug = slugify(dec, (int)wcslen(dec));
  int idx = -1;
  for (int k = 0; k < g_heads.n; k++) if (!wcscmp(g_heads.v[k].b, slug)) { idx = k; break; }
  free(slug);
  if (idx < 0) return 0;
  const wchar_t *text = g_heads.v[idx].a;
  if (!*text) return 0;
  int skip = 0;                     /* headings with the same text before this one */
  for (int k = 0; k < idx; k++) if (!wcscmp(g_heads.v[k].a, text)) skip++;
  FINDTEXTEXW ft;
  ft.chrg.cpMin = 0; ft.chrg.cpMax = -1;
  ft.lpstrText = text;
  for (;;) {
    LRESULT cp = SendMessageW(g_re, EM_FINDTEXTEXW, FR_DOWN | FR_MATCHCASE, (LPARAM)&ft);
    if (cp < 0) return 0;
    CHARRANGE cr = ft.chrgText;
    wchar_t around[3] = { 0 };
    TEXTRANGEW tr;
    tr.chrg.cpMin = cr.cpMin > 0 ? cr.cpMin - 1 : 0;
    tr.chrg.cpMax = cr.cpMin;
    tr.lpstrText = around;
    if (cr.cpMin > 0) SendMessageW(g_re, EM_GETTEXTRANGE, 0, (LPARAM)&tr);
    int startPara = cr.cpMin == 0 || around[0] < 0x20 || (around[0] >= 0xFFF9 && around[0] <= 0xFFFB);
    SendMessageW(g_re, EM_EXSETSEL, 0, (LPARAM)&cr);
    CHARFORMAT2W cf;
    memset(&cf, 0, sizeof cf);
    cf.cbSize = sizeof cf;
    SendMessageW(g_re, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
    if (startPara && (cf.dwEffects & CFE_BOLD)) {
      if (skip-- == 0) {
        /* Line scrolling can overshoot a heading next to a table or image. */
        restore_place((ReadingPlace){ .sel = {cr.cpMin, cr.cpMin}, .anchor = cr.cpMin, .y = S(6) });
        return 1;
      }
    }
    ft.chrg.cpMin = cr.cpMax;
  }
}

static int ends_with_i(const wchar_t *s, const wchar_t *e) {
  size_t a = wcslen(s), b = wcslen(e);
  return a >= b && !_wcsicmp(s + a - b, e);
}

static void follow_link(const wchar_t *path, const wchar_t *frag) {
  int changeFile = _wcsicmp(path, g_path) != 0;
  if (changeFile && !confirm_discard()) return;
  Visit from = current_visit();
  if (changeFile) {
    if (!read_document(path)) { free(from.path); return; }
    if (frag && *frag) goto_anchor(frag);
    /* A discarded untitled document cannot be reopened from disk. */
    if (!*from.path) {
      free(from.path);
      clear_history();
      navigation_buttons();
      return;
    }
  } else if (!goto_anchor(frag ? frag : L"")) {
    restore_place(from.place);
    free(from.path);
    return;
  }
  canReturn = 0;
  record_visit(from);
}

static void activate_url(const wchar_t *u) {
  if (u[0] == '#') { follow_link(g_path, u + 1); return; }
  int un = (int)wcslen(u);
  if (!_wcsnicmp(u, L"http://", 7) || !_wcsnicmp(u, L"https://", 8) || !_wcsnicmp(u, L"mailto:", 7) || !_wcsnicmp(u, L"ftp://", 6)) {
    ShellExecuteW(g_wnd, L"open", u, NULL, NULL, SW_SHOWNORMAL);
    return;
  }
  if (has_scheme(u, un) && _wcsnicmp(u, L"file:", 5)) {
    show_err(ui_text(L"Unsupported link type:\n%ls", L"Этот тип ссылки не поддерживается:\n%ls"), u);
    return;
  }
  wchar_t raw[PATHMAX], path[PATHMAX];
  wcsncpy(raw, u, PATHMAX - 1);
  raw[PATHMAX - 1] = 0;
  wchar_t *frag = wcschr(raw, '#');
  if (frag) *frag++ = 0;
  if (!resolve_local(raw, (int)wcslen(raw), path, PATHMAX)) { show_err(ui_text(L"Invalid link:\n%ls", L"Неверная ссылка:\n%ls"), u); return; }
  DWORD at = GetFileAttributesW(path);
  if (at == INVALID_FILE_ATTRIBUTES) { show_err(ui_text(L"File not found:\n%ls", L"Файл не найден:\n%ls"), path); return; }
  if (!(at & FILE_ATTRIBUTE_DIRECTORY) && (ends_with_i(path, L".md") || ends_with_i(path, L".markdown") || ends_with_i(path, L".mdown") ||
                                           ends_with_i(path, L".mkd") || ends_with_i(path, L".txt"))) {
    follow_link(path, frag);
    return;
  }
  wchar_t msg[PATHMAX + 128];
  _snwprintf(msg, PATHMAX + 128, ui_text(L"Open this item with the default Windows program?\n\n%ls",
                                        L"Открыть в приложении по умолчанию?\n\n%ls"), path);
  msg[PATHMAX + 127] = 0;
  if (MessageBoxW(g_wnd, msg, APP_NAME, MB_YESNO | MB_ICONQUESTION) == IDYES)
    ShellExecuteW(g_wnd, L"open", path, NULL, NULL, SW_SHOWNORMAL);
}

/* extracts the URL from 'HYPERLINK "url"' */
static int parse_hyperlink(const wchar_t *t, int len, wchar_t *out, int cap, int *endpos) {
  const wchar_t *last = NULL;
  for (int i = 0; i + 11 <= len; i++) if (!wcsncmp(t + i, L"HYPERLINK \"", 11)) last = t + i;
  if (!last) return 0;
  const wchar_t *a = last + 11, *e = a;
  while (e < t + len && *e != '"') e++;
  if (e >= t + len) return 0;
  int k = (int)(e - a);
  if (k >= cap) k = cap - 1;
  memcpy(out, a, (size_t)k * sizeof(wchar_t));
  out[k] = 0;
  if (endpos) *endpos = (int)(e - t);
  return 1;
}

static void on_link(CHARRANGE cr) {
  static wchar_t url[PATHMAX], txt[4100];
  int a = cr.cpMin, b = cr.cpMax, found = 0;
  if (b - a > 4096) b = a + 4096;
  TEXTRANGEW tr;
  tr.chrg.cpMin = a; tr.chrg.cpMax = b; tr.lpstrText = txt;
  int len = (int)SendMessageW(g_re, EM_GETTEXTRANGE, 0, (LPARAM)&tr);
  if (parse_hyperlink(txt, len, url, PATHMAX, NULL)) found = 1;
  if (!found && a > 0) {                     /* hidden instruction right before the text */
    static wchar_t prev[2100];
    TEXTRANGEW tp;
    tp.chrg.cpMin = a > 2048 ? a - 2048 : 0; tp.chrg.cpMax = a; tp.lpstrText = prev;
    int pl = (int)SendMessageW(g_re, EM_GETTEXTRANGE, 0, (LPARAM)&tp), endp = 0;
    if (parse_hyperlink(prev, pl, url, PATHMAX, &endp) && endp >= pl - 3) found = 1;
  }
  if (!found) {
    for (int k = 0; k < g_links.n; k++) if (!wcscmp(g_links.v[k].a, txt)) { wcscpy(url, g_links.v[k].b); found = 1; break; }
  }
  if (!found) { wcsncpy(url, txt, PATHMAX - 1); url[PATHMAX - 1] = 0; }
  activate_url(url);
}

/* ------------------------------------------------------------------ */
/* window                                                               */
/* ------------------------------------------------------------------ */
static int CALLBACK font_cb(const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD t, LPARAM lp) {
  (void)lf; (void)tm; (void)t;
  *(int *)lp = 1;
  return 0;
}
static int font_exists(const wchar_t *name) {
  LOGFONTW lf;
  memset(&lf, 0, sizeof lf);
  lf.lfCharSet = DEFAULT_CHARSET;
  wcscpy(lf.lfFaceName, name);
  HDC dc = GetDC(NULL);
  int f = 0;
  EnumFontFamiliesExW(dc, &lf, (FONTENUMPROCW)font_cb, (LPARAM)&f, 0);
  ReleaseDC(NULL, dc);
  return f;
}
static HFONT icon_font(int pt10, const wchar_t *face) {
  return CreateFontW(-MulDiv(pt10, g_dpi, 720), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                     CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
}

/* ------------------------------------------------------------------ */
/* formatting bar (edit mode only)                                      */
/* Applies to the selection; without one, to the cursor's whole line.   */
/* Clicking an already applied format again removes it.                 */
/* ------------------------------------------------------------------ */
enum { ID_F_BOLD = 300, ID_F_ITALIC, ID_F_STRIKE, ID_F_MARK, ID_F_CODE, ID_F_H1, ID_F_H2, ID_F_H3,
       ID_F_UL, ID_F_OL, ID_F_TASK, ID_F_QUOTE, ID_F_LINK, ID_F_CODEBLOCK, ID_F_CLEAR, ID_F_LAST };
typedef struct { int id; const wchar_t *lab, *lab_ru; int group; const wchar_t *tip, *tip_ru; } Tool;
static const Tool TOOLS[] = {
  { ID_F_H1,        L"H1",  NULL,   0, L"Heading 1", L"Заголовок 1" },
  { ID_F_H2,        L"H2",  NULL,   0, L"Heading 2", L"Заголовок 2" },
  { ID_F_H3,        L"H3",  NULL,   0, L"Heading 3", L"Заголовок 3" },
  { ID_F_BOLD,      L"B",   L"Ж",   1, L"Bold", L"Полужирный" },
  { ID_F_ITALIC,    L"I",   L"К",   1, L"Italic", L"Курсив" },
  { ID_F_LINK,      L"↗",   NULL,   2, L"Link", L"Ссылка" },
  { ID_F_CODE,      L"</>", NULL,   2, L"Code", L"Код" },
  { ID_F_CODEBLOCK, L"{ }", NULL,   2, L"Code block", L"Блок кода" },
  { ID_F_UL,        L"•",   NULL,   3, L"List", L"Маркированный список" },
  { ID_F_OL,        L"1.",  NULL,   3, L"Numbered list", L"Нумерованный список" },
  { ID_F_TASK,      L"☑",   NULL,   3, L"Task list", L"Список задач" },
  { ID_F_QUOTE,     L"❝",   NULL,   3, L"Quote", L"Цитата" },
  { ID_F_STRIKE,    L"S",   L"абв", 4, L"Strikethrough", L"Зачёркнутый" },
  { ID_F_MARK,      L"ab",  L"аб",  4, L"Highlight", L"Выделить цветом" },
  { ID_F_CLEAR,     L"T×",  NULL,   4, L"Clear formatting", L"Очистить форматирование" },
};
#define NTOOLS ((int)(sizeof TOOLS / sizeof TOOLS[0]))
_Static_assert(NTOOLS == ID_F_LAST - ID_F_BOLD, "Formatting command count");
static const int mainActions[] = { ID_BACK, ID_FORWARD, ID_TOGGLE, ID_OPEN, ID_SAVE };
static const int sideActions[] = { ID_THEME, ID_ABOUT };
enum { ACTIONS_NORMAL, ACTIONS_TIGHT, ACTIONS_ICONS };
static int actionStyle;

/* Command IDs stay stable when the toolbar is rearranged. */
static const Tool *format_tool(int id) {
  for (int i = 0; i < NTOOLS; i++) if (TOOLS[i].id == id) return &TOOLS[i];
  return NULL;
}

static const wchar_t *command_label(int id) {
  const Tool *tool = format_tool(id);
  return tool ? ui_text(tool->tip, tool->tip_ru) : button_label(id);
}

/* Keep the common control's hit testing, text, accessibility and timers.
   WinUI uses mouse hover time, not the Win32 double-click interval. */
static void tooltip_delays(HWND tip) {
  if (!tip) return;
  UINT hover = 400, seconds = 5;
  SystemParametersInfoW(SPI_GETMOUSEHOVERTIME, 0, &hover, 0);
  SystemParametersInfoW(SPI_GETMESSAGEDURATION, 0, &seconds, 0);
  SendMessageW(tip, TTM_SETDELAYTIME, TTDT_INITIAL, min(2ULL * hover, 32767));
  SendMessageW(tip, TTM_SETDELAYTIME, TTDT_RESHOW, min(hover, 32767));
  SendMessageW(tip, TTM_SETDELAYTIME, TTDT_AUTOPOP, min(1000ULL * seconds, 32767));
}

static POINT tooltip_origin(POINT pt, RECT work, int width, int height) {
  int x = pt.x - width / 2, y = pt.y - S(20) - height;
  if (y < work.top) y = pt.y + S(20);
  return (POINT){maxi(work.left, min(x, work.right - width)),
                 maxi(work.top, min(y, work.bottom - height))};
}

static void place_tooltip(HWND h, WINDOWPOS *p) {
  if (p->flags & (SWP_NOMOVE | SWP_HIDEWINDOW)) return;
  POINT pt;
  MONITORINFO mi = { .cbSize = sizeof mi };
  if (!GetCursorPos(&pt) ||
      !GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &mi)) return;
  wchar_t text[128];
  int n = GetWindowTextW(h, text, ARRAYSIZE(text));
  if (!n) return;
  SIZE size;
  HDC dc = GetDC(h);
  if (!dc) return;
  HFONT old = SelectObject(dc, g_fUi);
  BOOL ok = GetTextExtentPoint32W(dc, text, n, &size);
  SelectObject(dc, old);
  ReleaseDC(h, dc);
  if (!ok) return;
  p->cx = size.cx + S(20);
  p->cy = size.cy + S(16);
  p->flags &= ~SWP_NOSIZE;
  POINT origin = tooltip_origin(pt, mi.rcWork, p->cx, p->cy);
  p->x = origin.x;
  p->y = origin.y;
}

/* A tooltip can be positioned twice: measurement, then the actual show. */
static LRESULT CALLBACK tooltip_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp,
                                     UINT_PTR id, DWORD_PTR data) {
  (void)data;
  if (msg == WM_NCDESTROY) RemoveWindowSubclass(h, tooltip_proc, id);
  if (highContrast || !g_fUi) return DefSubclassProc(h, msg, wp, lp);
  if (msg == WM_WINDOWPOSCHANGING) place_tooltip(h, (WINDOWPOS *)lp);
  LRESULT result = DefSubclassProc(h, msg, wp, lp);
  /* The visual style can replace the region after WM_SIZE. */
  if (msg == WM_WINDOWPOSCHANGED && (((WINDOWPOS *)lp)->flags & SWP_SHOWWINDOW)) {
    RECT r;
    GetClientRect(h, &r);
    HRGN shape = CreateRoundRectRgn(0, 0, r.right+1, r.bottom+1, S(8), S(8));
    if (shape && !SetWindowRgn(h, shape, FALSE)) DeleteObject(shape);
  }
  return result;
}

/* Keep real localized button names for tooltips and accessibility, even
   where the visible command is just a symbol. Windows owns hit testing,
   capture, hover, focus, keyboard navigation and command dispatch. */
static HWND create_toolbar(HWND parent, const int *ids, int count) {
  HWND bar = CreateWindowExW(0, TOOLBARCLASSNAMEW, NULL,
      WS_CHILD | WS_TABSTOP | TBSTYLE_FLAT | TBSTYLE_TOOLTIPS |
      CCS_NOPARENTALIGN | CCS_NORESIZE | CCS_NODIVIDER,
      0, 0, 0, 0, parent, NULL, g_inst, NULL);
  if (!bar) return NULL;
  SendMessageW(bar, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
  SendMessageW(bar, TB_SETMAXTEXTROWS, 0, 0);
  SendMessageW(bar, TB_SETEXTENDEDSTYLE, 0, TBSTYLE_EX_DOUBLEBUFFER | TBSTYLE_EX_MIXEDBUTTONS);
  for (int k = 0; k < count; k++) {
    if (!ids && (!k || TOOLS[k].group != TOOLS[k-1].group)) {
      TBBUTTON sep = { .iBitmap = S(8), .fsStyle = BTNS_SEP };
      SendMessageW(bar, TB_ADDBUTTONSW, 1, (LPARAM)&sep);
    }
    int id = ids ? ids[k] : TOOLS[k].id;
    TBBUTTON item = { .iBitmap = I_IMAGENONE, .idCommand = id, .fsState = TBSTATE_ENABLED,
                      .fsStyle = BTNS_BUTTON, .iString = (INT_PTR)command_label(id) };
    if (!SendMessageW(bar, TB_ADDBUTTONSW, 1, (LPARAM)&item)) {
      DestroyWindow(bar);
      return NULL;
    }
  }
  HWND tip = (HWND)SendMessageW(bar, TB_GETTOOLTIPS, 0, 0);
  if (tip) SetWindowSubclass(tip, tooltip_proc, 1, 0);
  return bar;
}

static void replace_font(HFONT *slot, HFONT font) {
  if (*slot) DeleteObject(*slot);
  *slot = font;
}

static void ui_metrics(void) {
  NONCLIENTMETRICSW metrics = { .cbSize = sizeof metrics };
  if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof metrics, &metrics, 0, g_dpi))
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof metrics, &metrics, 0);
  LOGFONTW face = metrics.lfMessageFont;
  HFONT ui = CreateFontIndirectW(&face);
  HFONT small = CreateFontIndirectW(&metrics.lfStatusFont);
  HWND bars[] = {g_mainBar, g_sideBar, g_formatBar};
  int glyph = GetSystemMetricsForDpi(SM_CYSMICON, g_dpi);
  buttonHeight = maxi(glyph + S(13), abs(face.lfHeight) + S(14));
  barHeight = buttonHeight + S(11);
  for (int i = 0; i < 3; i++) {
    SendMessageW(bars[i], WM_SETFONT, (WPARAM)ui, FALSE);
    SendMessageW(bars[i], TB_SETPADDING, 0, MAKELPARAM(S(6), buttonHeight - glyph));
    SendMessageW(bars[i], TB_SETBITMAPSIZE, 0, MAKELPARAM(glyph, glyph));
    SendMessageW(bars[i], TB_SETBUTTONSIZE, 0, MAKELPARAM(buttonHeight, buttonHeight));
  }
  /* Separators use physical pixels. Account for their actual widths,
     including after a move from a larger display scale to a smaller one. */
  separatorSpace = 0;
  for (int i = 0; i < NTOOLS; i++) {
    if (i && TOOLS[i].group == TOOLS[i-1].group) continue;
    int index = i + TOOLS[i].group;
    TBBUTTONINFOW sep = { .cbSize = sizeof sep, .dwMask = TBIF_BYINDEX | TBIF_SIZE, .cx = (WORD)S(8) };
    SendMessageW(g_formatBar, TB_SETBUTTONINFOW, index, (LPARAM)&sep);
    RECT r = {0};
    SendMessageW(g_formatBar, TB_GETITEMRECT, index, (LPARAM)&r);
    separatorSpace += r.right - r.left;
  }
  SendMessageW(g_status, WM_SETFONT, (WPARAM)small, FALSE);
  SendMessageW(g_status, SB_SETMINHEIGHT, maxi(S(21), abs(metrics.lfStatusFont.lfHeight) + S(8)), 0);
  replace_font(&g_fUi, ui);
  replace_font(&g_fSmall, small);
  LOGFONTW sample = face;
  sample.lfWeight = FW_BOLD;
  replace_font(&g_fBold, CreateFontIndirectW(&sample));
  sample = face;
  sample.lfItalic = TRUE;
  replace_font(&g_fItalic, CreateFontIndirectW(&sample));
  sample = face;
  sample.lfStrikeOut = TRUE;
  replace_font(&g_fStrike, CreateFontIndirectW(&sample));
  const wchar_t *symbols = font_exists(L"Segoe Fluent Icons") ? L"Segoe Fluent Icons" :
                           font_exists(L"Segoe MDL2 Assets") ? L"Segoe MDL2 Assets" : NULL;
  replace_font(&g_fIcon, symbols ? icon_font(115, symbols) : NULL);
  replace_font(&g_fSymbol, icon_font(120, L"Segoe UI Symbol"));
}

static void draw_tool(HDC dc, RECT r, const Tool *t) {
  int id = t->id;
  const wchar_t *lab = ui_ru && t->lab_ru ? t->lab_ru : t->lab;
  HFONT font = g_fUi;
  if (g_fIcon && (id == ID_F_UL || id == ID_F_LINK)) {
    font = g_fIcon;
    lab = id == ID_F_UL ? L"\uE8FD" : L"\uE71B";
  } else if (id == ID_F_TASK || id == ID_F_QUOTE) font = g_fSymbol;
  else if (id == ID_F_BOLD || id == ID_F_H1 || id == ID_F_H2 || id == ID_F_H3) font = g_fBold;
  else if (id == ID_F_ITALIC) font = g_fItalic;
  else if (id == ID_F_STRIKE) font = g_fStrike;
  SelectObject(dc, font ? font : g_fUi);
  if (id == ID_F_MARK) {
    SIZE size;
    GetTextExtentPoint32W(dc, lab, (int)wcslen(lab), &size);
    int x = (r.left + r.right - size.cx) / 2, y = (r.top + r.bottom - size.cy) / 2;
    RECT mark = { x - S(2), y, x + size.cx + S(2), y + size.cy };
    SetDCBrushColor(dc, colors.mark);
    FillRect(dc, &mark, (HBRUSH)GetStockObject(DC_BRUSH));
    SetTextColor(dc, colors.markInk);
  }
  if (id == ID_F_CLEAR) {
    int mid = (r.left + r.right) / 2;
    RECT first = { r.left, r.top, mid, r.bottom };
    RECT last = { mid, r.top + S(3), r.right, r.bottom + S(3) };
    DrawTextW(dc, lab, 1, &first, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    SetTextColor(dc, colors.alert);
    DrawTextW(dc, lab + 1, 1, &last, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    return;
  }
  DrawTextW(dc, lab, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

static int line_start(const wchar_t *t, int p) { while (p > 0 && t[p - 1] != '\r') p--; return p; }
static int line_end(const wchar_t *t, int len, int p) { while (p < len && t[p] != '\r') p++; return p; }

/* lines [ls, le) touched by the selection */
static void sel_block(const wchar_t *t, int len, CHARRANGE *sel, int *ls, int *le) {
  int a = sel->cpMin, b = sel->cpMax;
  if (a < 0) a = 0;
  if (a > len) a = len;
  if (b > len) b = len;
  if (b < a) b = a;
  sel->cpMin = a; sel->cpMax = b;
  int bb = (b > a && t[b - 1] == '\r') ? b - 1 : b;
  *ls = line_start(t, a);
  *le = line_end(t, len, bb);
}

static void replace_range(int a, int b, const wchar_t *s, int selA, int selB) {
  CHARRANGE cr = { a, b };
  SendMessageW(g_re, EM_EXSETSEL, 0, (LPARAM)&cr);
  SendMessageW(g_re, EM_REPLACESEL, TRUE, (LPARAM)s);
  CHARRANGE ns = { selA, selB };
  SendMessageW(g_re, EM_EXSETSEL, 0, (LPARAM)&ns);
  SetFocus(g_re);
}

/* list marker: 1 = "- ", 2 = "1. ", 3 = "- [ ] " ; returns its length */
static int list_mark(const wchar_t *s, int n, int *type) {
  int j = 0;
  *type = 0;
  if (n >= 2 && (s[0] == '-' || s[0] == '*' || s[0] == '+') && s[1] == ' ') { j = 2; *type = 1; }
  else {
    int d = 0;
    while (d < n && d < 9 && s[d] >= '0' && s[d] <= '9') d++;
    if (d && d + 1 < n && (s[d] == '.' || s[d] == ')') && s[d + 1] == ' ') { j = d + 2; *type = 2; }
  }
  if (*type == 1 && j + 3 <= n && s[j] == '[' && (s[j + 1] == ' ' || s[j + 1] == 'x' || s[j + 1] == 'X') && s[j + 2] == ']' &&
      (j + 3 == n || s[j + 3] == ' ')) { j += j + 3 < n ? 4 : 3; *type = 3; }
  return j;
}
static int head_mark(const wchar_t *s, int n, int *lvl) {
  int h = 0;
  while (h < n && s[h] == '#') h++;
  if (h < 1 || h > 6 || (h < n && s[h] != ' ')) { *lvl = 0; return 0; }
  *lvl = h;
  return h < n ? h + 1 : h;
}
/* block prefix (indent, '>', '#', list marker) that inline formatting skips */
static int line_prefix(const wchar_t *s, int n) {
  int i = 0, lvl, type;
  while (i < n && s[i] == ' ') i++;
  while (i < n && s[i] == '>') { i++; while (i < n && s[i] == ' ') i++; }
  int h = head_mark(s + i, n - i, &lvl);
  if (h) i += h;
  else i += list_mark(s + i, n - i, &type);
  while (i < n && s[i] == ' ') i++;
  return i;
}

static int run_fwd(const wchar_t *t, int p, int hi, wchar_t c) { int k = 0; while (p + k < hi && t[p + k] == c) k++; return k; }
static int run_bwd(const wchar_t *t, int p, int lo, wchar_t c) { int k = 0; while (p - k - 1 >= lo && t[p - k - 1] == c) k++; return k; }
static int run_ok(int r, int ml) { return r == ml || (ml < 3 && r == 3); }

typedef struct { int s0, s1, mode; } Seg;   /* mode: 0 no marker, 1 marker inside, 2 marker outside */

static void fmt_inline(const wchar_t *m) {
  int ml = (int)wcslen(m), len, ls, le;
  wchar_t c = m[0];
  CHARRANGE sel;
  SendMessageW(g_re, EM_EXGETSEL, 0, (LPARAM)&sel);
  wchar_t *t = re_text(&len);
  sel_block(t, len, &sel, &ls, &le);
  int a = sel.cpMin, b = sel.cpMax, empty = a == b, nl = 1;
  for (int k = ls; k < le; k++) if (t[k] == '\r') nl++;
  Seg *sg = (Seg *)malloc(sizeof(Seg) * (size_t)nl);
  if (!sg) oom();
  int ns = 0, allw = 1, any = 0;
  for (int p = ls; p <= le && ns < nl;) {
    int q = line_end(t, len, p);
    if (q > le) q = le;
    int pre = p + line_prefix(t + p, q - p);
    int s0 = empty ? p : (a > p ? a : p), s1 = empty ? q : (b < q ? b : q);
    if (s0 < pre) s0 = pre;
    while (s0 < s1 && t[s0] == ' ') s0++;
    while (s1 > s0 && t[s1 - 1] == ' ') s1--;
    Seg g = { s0, s1, 0 };
    if (s1 > s0) {
      any = 1;
      if (s1 - s0 >= 2 * ml && !wcsncmp(t + s0, m, (size_t)ml) && !wcsncmp(t + s1 - ml, m, (size_t)ml) &&
          run_ok(run_fwd(t, s0, s1, c), ml) && run_ok(run_bwd(t, s1, s0, c), ml)) g.mode = 1;
      else if (s0 - ml >= p && s1 + ml <= q && !wcsncmp(t + s0 - ml, m, (size_t)ml) && !wcsncmp(t + s1, m, (size_t)ml) &&
               run_ok(run_bwd(t, s0, p, c), ml) && run_ok(run_fwd(t, s1, q, c), ml)) g.mode = 2;
      else allw = 0;
    }
    sg[ns++] = g;
    p = q + 1;
  }
  if (!any) {   /* nothing to format: insert the marker pair and leave the cursor in the middle */
    int at = empty ? sg[0].s0 : a;
    wchar_t mm[16];
    _snwprintf(mm, 16, L"%ls%ls", m, m);
    mm[15] = 0;
    free(sg); free(t);
    replace_range(at, at, mm, at + ml, at + ml);
    return;
  }
  WBuf o = {0};
  wput(&o, L"", 0);
  int k = ls, selA = -1, selB = -1;
  for (int i = 0; i < ns; i++) {
    Seg g = sg[i];
    if (g.s1 <= g.s0) continue;
    int x0 = g.mode == 2 ? g.s0 - ml : g.s0, x1 = g.mode == 2 ? g.s1 + ml : g.s1, i0, i1;
    wput(&o, t + k, x0 - k);
    if (allw) {                               /* already formatted: remove */
      i0 = ls + o.n;
      if (g.mode == 1) wput(&o, t + g.s0 + ml, g.s1 - g.s0 - 2 * ml);
      else wput(&o, t + g.s0, g.s1 - g.s0);
      i1 = ls + o.n;
    } else if (g.mode) {                      /* this line already had it: keep */
      wput(&o, t + x0, x1 - x0);
      i0 = ls + o.n - (x1 - x0) + ml; i1 = ls + o.n - ml;
    } else {
      wput(&o, m, ml);
      i0 = ls + o.n;
      wput(&o, t + g.s0, g.s1 - g.s0);
      i1 = ls + o.n;
      wput(&o, m, ml);
    }
    if (selA < 0) selA = i0;
    selB = i1;
    k = x1;
  }
  wput(&o, t + k, le - k);
  replace_range(ls, le, o.p, selA, selB);
  free(o.p); free(sg); free(t);
}

enum { P_H1 = 1, P_H2, P_H3, P_UL, P_OL, P_TASK, P_QUOTE };

static int line_has(int kind, const wchar_t *s, int n) {
  int lvl, type;
  if (kind <= P_H3) { head_mark(s, n, &lvl); return lvl == kind; }
  if (kind == P_QUOTE) return n > 0 && s[0] == '>';
  list_mark(s, n, &type);
  return (kind == P_UL && type == 1) || (kind == P_OL && type == 2) || (kind == P_TASK && type == 3);
}

static void fmt_lines(int kind) {
  int len, ls, le;
  CHARRANGE sel;
  SendMessageW(g_re, EM_EXGETSEL, 0, (LPARAM)&sel);
  wchar_t *t = re_text(&len);
  sel_block(t, len, &sel, &ls, &le);
  int a = sel.cpMin, b = sel.cpMax, nl = 1, all = 1, nonblank = 0;
  for (int k = ls; k < le; k++) if (t[k] == '\r') nl++;
  for (int p = ls; p <= le;) {
    int q = line_end(t, len, p);
    if (q > le) q = le;
    int i = 0;
    while (p + i < q && t[p + i] == ' ') i++;
    if (p + i < q || nl == 1) { nonblank++; if (!line_has(kind, t + p + i, q - p - i)) all = 0; }
    p = q + 1;
  }
  if (!nonblank) all = 0;
  WBuf o = {0};
  wput(&o, L"", 0);
  int num = 1;
  for (int p = ls; p <= le;) {
    int q = line_end(t, len, p);
    if (q > le) q = le;
    if (p > ls) wputc(&o, '\r');
    int i = 0;
    while (p + i < q && t[p + i] == ' ') i++;
    if (p + i == q && nl > 1) { wput(&o, t + p, q - p); p = q + 1; continue; }
    const wchar_t *s = t + p + i;
    int n = q - p - i, lvl, type, cut = 0;
    if (kind == P_QUOTE) {
      if (all) { cut = 1; if (n > 1 && s[1] == ' ') cut = 2; wput(&o, t + p, i); wput(&o, s + cut, n - cut); }
      else { wput(&o, L"> ", 2); wput(&o, t + p, q - p); }
    } else {
      wput(&o, t + p, i);
      if (kind <= P_H3) cut = head_mark(s, n, &lvl);
      else cut = list_mark(s, n, &type);
      if (!all) {
        if (kind <= P_H3) { for (int h = 0; h < kind; h++) wputc(&o, '#'); wputc(&o, ' '); }
        else if (kind == P_UL) wput(&o, L"- ", 2);
        else if (kind == P_TASK) wput(&o, L"- [ ] ", 6);
        else { wchar_t nb[16]; int k = _snwprintf(nb, 16, L"%d. ", num++); wput(&o, nb, k); }
      }
      wput(&o, s + cut, n - cut);
    }
    p = q + 1;
  }
  int selA = ls, selB = ls + o.n;
  if (a == b && nl == 1) {                   /* keep the cursor at the same position in the text */
    int c = ls + o.n - (le - a);
    if (c < ls) c = ls;
    selA = selB = c;
  }
  replace_range(ls, le, o.p, selA, selB);
  free(o.p); free(t);
}

static int is_fence(const wchar_t *s, int n) {
  int i = 0;
  while (i < n && s[i] == ' ') i++;
  return n - i >= 3 && !wcsncmp(s + i, L"```", 3);
}

static void fmt_codeblock(void) {
  int len, ls, le;
  CHARRANGE sel;
  SendMessageW(g_re, EM_EXGETSEL, 0, (LPARAM)&sel);
  wchar_t *t = re_text(&len);
  sel_block(t, len, &sel, &ls, &le);
  if (ls > 0 && le < len) {                  /* already between ``` fences: remove */
    int pe = ls - 1, ps = line_start(t, pe), ns = le + 1, ne = line_end(t, len, ns);
    if (is_fence(t + ps, pe - ps) && is_fence(t + ns, ne - ns)) {
      wchar_t *inner = wdup(t + ls, le - ls);
      replace_range(ps, ne, inner, ps, ps + (le - ls));
      free(inner); free(t);
      return;
    }
  }
  WBuf o = {0};
  wput(&o, L"```\r", 4);
  wput(&o, t + ls, le - ls);
  wput(&o, L"\r```", 4);
  replace_range(ls, le, o.p, ls + 4, ls + 4 + (le - ls));
  free(o.p); free(t);
}

static void fmt_link(void) {
  int len, ls, le;
  CHARRANGE sel;
  SendMessageW(g_re, EM_EXGETSEL, 0, (LPARAM)&sel);
  wchar_t *t = re_text(&len);
  sel_block(t, len, &sel, &ls, &le);
  int a = sel.cpMin, b = sel.cpMax, s0, s1;
  if (a == b) {
    int q = line_end(t, len, ls);
    s0 = ls + line_prefix(t + ls, q - ls); s1 = q;
  } else {
    int q = line_end(t, len, a);
    s0 = a; s1 = b < q ? b : q;
  }
  while (s0 < s1 && t[s0] == ' ') s0++;
  while (s1 > s0 && t[s1 - 1] == ' ') s1--;
  WBuf o = {0};
  wputc(&o, '[');
  const wchar_t *placeholder = ui_text(L"text", L"текст");
  int tl = s1 > s0 ? s1 - s0 : (int)wcslen(placeholder);
  wput(&o, s1 > s0 ? t + s0 : placeholder, tl);
  wput(&o, L"](https://)", 11);
  if (s1 > s0) replace_range(s0, s1, o.p, s0 + tl + 3, s0 + tl + 11);   /* selects the URL */
  else replace_range(s0, s1, o.p, s0 + 1, s0 + 1 + tl);                  /* selects placeholder */
  free(o.p); free(t);
}

/* ---- clear formatting ---- */
static int blank_line(const wchar_t *s, int n) { for (int i = 0; i < n; i++) if (s[i] != ' ') return 0; return 1; }

/* line made only of ---, ***, ___ or === (horizontal rule / heading underline) */
static int rule_line(const wchar_t *s, int n) {
  wchar_t ch = 0;
  int c = 0;
  for (int i = 0; i < n; i++) {
    if (s[i] == ' ') continue;
    if (!ch) { if (!wcschr(L"-=*_", s[i])) return 0; ch = s[i]; }
    if (s[i] != ch) return 0;
    c++;
  }
  return c >= 3;
}

/* strips inline markup: **, *, _, ~~, ==, `, links, images and HTML tags */
static void strip_inline(const wchar_t *s, int n, WBuf *o) {
  for (int i = 0; i < n;) {
    wchar_t c = s[i];
    if (c == '\\' && i + 1 < n) { wput(o, s + i, 2); i += 2; continue; }
    if (c == '!' && i + 1 < n && s[i + 1] == '[') { i++; continue; }
    if (c == '[' && !(i + 1 < n && s[i + 1] == '^')) {
      int k = i, depth = 0;
      for (; k < n; k++) {
        if (s[k] == '\\') { k++; continue; }
        if (s[k] == '[') depth++;
        else if (s[k] == ']' && --depth == 0) break;
      }
      if (k < n && k + 1 < n && (s[k + 1] == '(' || s[k + 1] == '[')) {
        wchar_t cl = s[k + 1] == '(' ? ')' : ']';
        int q = k + 2, par = 0;
        while (q < n) {
          if (cl == ')' && s[q] == '(') par++;
          else if (s[q] == cl) { if (!par) break; par--; }
          q++;
        }
        if (q < n) { strip_inline(s + i + 1, k - i - 1, o); i = q + 1; continue; }
      }
    }
    if (c == '<' && i + 1 < n && (iswalpha(s[i + 1]) || s[i + 1] == '/' || s[i + 1] == '!')) {
      int q = i + 1;
      while (q < n && s[q] != '>' && s[q] != '<') q++;
      if (q < n && s[q] == '>') {
        int auto_link = 0;
        for (int k = i + 1; k < q; k++) if (s[k] == ':' || s[k] == '@') auto_link = 1;
        for (int k = i + 1; k < q; k++) if (s[k] == ' ') auto_link = 0;
        if (auto_link) wput(o, s + i + 1, q - i - 1);
        i = q + 1;
        continue;
      }
    }
    if (c == '`') { while (i < n && s[i] == '`') i++; continue; }
    if (c == '~' || c == '=') {
      int m = 0;
      while (i + m < n && s[i + m] == c) m++;
      if (m < 2) wput(o, s + i, m);
      i += m;
      continue;
    }
    if (c == '*' || c == '_') {
      int m = 0;
      while (i + m < n && s[i + m] == c) m++;
      wchar_t prev = i > 0 ? s[i - 1] : ' ', next = i + m < n ? s[i + m] : ' ';
      int keep = (iswspace(prev) && iswspace(next)) || (c == '_' && iswalnum(prev) && iswalnum(next));
      if (keep) wput(o, s + i, m);              /* "2 * 3" and snake_case stay as they are */
      i += m;
      continue;
    }
    wputc(o, c);
    i++;
  }
}

/* if the cursor is inside a ``` ... ``` block, returns the fence lines */
static int fence_around(const wchar_t *t, int len, int cur, int *fs, int *fe) {
  int open = -1;
  for (int p = 0; p <= len;) {
    int q = line_end(t, len, p);
    if (is_fence(t + p, q - p)) {
      if (open < 0) open = p;
      else { if (cur >= open && cur <= q) { *fs = open; *fe = q; return 1; } open = -1; }
    }
    if (p > cur && open < 0) break;
    p = q + 1;
  }
  return 0;
}

/* ---- formatting on a single line, removed one at a time ---- */
/* Tok: opening marker [o0,o1) and closing marker [c0,c1); line prefixes have no closing marker */
typedef struct { int o0, o1, c0, c1; } Tok;
#define MAXTOK 256

/* inline pairs ordered outside-in (the parent always before its children) */
static int scan_spans(const wchar_t *s, int from, int to, Tok *v, int n) {
  for (int i = from; i < to && n < MAXTOK - 1;) {
    wchar_t c = s[i];
    if (c == '\\') { i += 2; continue; }
    if (c == '`') {
      int m = 0;
      while (i + m < to && s[i + m] == '`') m++;
      int e = skip_code(s, to, i);
      if (e > i + m) { Tok t = { i, i + m, e - m, e }; v[n++] = t; i = e; continue; }
      i += m;
      continue;
    }
    if (c == '[' || (c == '!' && i + 1 < to && s[i + 1] == '[')) {     /* link / image */
      int p = c == '!' ? i + 1 : i, k, depth = 0;
      for (k = p; k < to; k++) {
        if (s[k] == '\\') { k++; continue; }
        if (s[k] == '[') depth++;
        else if (s[k] == ']' && --depth == 0) break;
      }
      if (k + 1 < to && s[k + 1] == '(') {
        int q = k + 2, par = 0;
        while (q < to) { if (s[q] == '(') par++; else if (s[q] == ')') { if (!par) break; par--; } q++; }
        if (q < to) {
          Tok t = { i, p + 1, k, q + 1 };
          v[n++] = t;
          n = scan_spans(s, p + 1, k, v, n);
          i = q + 1;
          continue;
        }
      }
      i++;
      continue;
    }
    if (c == '<' && i + 1 < to && s[i + 1] < 128 && iswalpha(s[i + 1])) {  /* <tag>...</tag> */
      int q = i + 1;
      while (q < to && s[q] < 128 && iswalnum(s[q])) q++;
      int nl = q - i - 1;
      if (nl < 16) {
        wchar_t name[16];
        for (int k = 0; k < nl; k++) name[k] = towlower(s[i + 1 + k]);
        name[nl] = 0;
        int e = q;
        while (e < to && s[e] != '>' && s[e] != '<') e++;
        if (e < to && s[e] == '>') {
          int after = 0, ce = find_close_tag(s, to, e + 1, name, &after);
          if (ce >= 0) {
            Tok t = { i, e + 1, ce, after };
            v[n++] = t;
            n = scan_spans(s, e + 1, ce, v, n);
            i = after;
            continue;
          }
        }
      }
      i++;
      continue;
    }
    if (c == '*' || c == '_' || ((c == '~' || c == '=') && i + 1 < to && s[i + 1] == c)) {
      int m = 0;
      while (i + m < to && s[i + m] == c) m++;
      if (((c == '~' || c == '=') && m != 2) || m > 3 || i + m >= to || issp(s[i + m]) ||
          (c == '_' && i > 0 && iswalnum(s[i - 1]))) { i += m; continue; }
      int j = find_run(s, to, i + m, c, m, 0);
      if (j < 0) { i += m; continue; }
      if (m == 3) {                              /* ***x*** = bold outside, italic inside */
        Tok a = { i, i + 2, j + 1, j + 3 }, b = { i + 2, i + 3, j, j + 1 };
        v[n++] = a; v[n++] = b;
      } else { Tok t = { i, i + m, j, j + m }; v[n++] = t; }
      n = scan_spans(s, i + m, j, v, n);
      i = j + m;
      continue;
    }
    i++;
  }
  return n;
}

/* line prefixes: each '>' and then a heading or list marker (the 1st includes the indent) */
static int prefix_tokens(const wchar_t *s, int n, Tok *v) {
  int i = 0, k = 0, lvl, type;
  while (i < n && s[i] == ' ') i++;
  while (i < n && s[i] == '>' && k < 8) {
    int e = i + 1;
    while (e < n && s[e] == ' ') e++;
    Tok t = { k ? i : 0, e, e, e };
    v[k++] = t;
    i = e;
  }
  int h = head_mark(s + i, n - i, &lvl);
  if (!h) h = list_mark(s + i, n - i, &type);
  if (h) {
    int e = i + h;
    while (e < n && s[e] == ' ') e++;
    Tok t = { k ? i : 0, e, e, e };
    v[k++] = t;
  }
  return k;
}

static int tok_at(const Tok *v, int n, int x) {
  for (int k = n - 1; k >= 0; k--)               /* innermost first */
    if ((x >= v[k].o0 && x < v[k].o1) || (x >= v[k].c0 && x < v[k].c1)) return k;
  return -1;
}

/* removes a Tok from line [p,q) and keeps the cursor at the same point in the text */
static void remove_tok(const wchar_t *t, int p, int q, int cur, Tok k) {
  int r[2][2] = { { p + k.o0, p + k.o1 }, { p + k.c0, p + k.c1 } };
  WBuf o = {0};
  wput(&o, L"", 0);
  int x = p, shift = 0;
  for (int i = 0; i < 2; i++) {
    if (r[i][1] <= r[i][0]) continue;
    wput(&o, t + x, r[i][0] - x);
    if (r[i][1] <= cur) shift += r[i][1] - r[i][0];
    else if (r[i][0] < cur) shift += cur - r[i][0];
    x = r[i][1];
  }
  wput(&o, t + x, q - x);
  replace_range(p, q, o.p, cur - shift, cur - shift);
  free(o.p);
}

static void fmt_clear(void) {
  int len, ls, le, fs, fe;
  CHARRANGE sel;
  SendMessageW(g_re, EM_EXGETSEL, 0, (LPARAM)&sel);
  wchar_t *t = re_text(&len);
  sel_block(t, len, &sel, &ls, &le);
  int a = sel.cpMin, b = sel.cpMax;
  WBuf o = {0};
  wput(&o, L"", 0);
  if (a == b) {
    /* Without a selection, one formatting per click:
       - cursor on a word: removes the formatting closest to the word; the following
         clicks move outward (line prefixes such as # and - go last);
       - cursor on a formatting character: removes only that formatting;
       - cursor on whitespace: removes all formatting from the line. */
    if (fence_around(t, len, a, &fs, &fe)) {      /* inside a ``` block: remove the fences */
      int is = line_end(t, len, fs) + 1, ie = line_start(t, fe) - 1;
      if (ie > is) wput(&o, t + is, ie - is);
      int c = a - is;
      if (c < 0) c = 0;
      if (c > o.n) c = o.n;
      replace_range(fs, fe, o.p, fs + c, fs + c);
      free(o.p); free(t);
      return;
    }
    int p = line_start(t, a), q = line_end(t, len, a), L = q - p, pos = a - p;
    const wchar_t *s = t + p;
    if (blank_line(s, L)) { free(o.p); free(t); return; }
    static Tok v[MAXTOK + 10];
    int np = prefix_tokens(s, L, v);
    int n = scan_spans(s, np ? v[np - 1].o1 : 0, L, v, np);
    int x = -1, word = 0;
    for (int side = 0; side < 2 && x < 0; side++) {   /* character right of the cursor, then left */
      int c = side ? pos - 1 : pos;
      if (c < 0 || c >= L) continue;
      if (tok_at(v, n, c) >= 0) { x = c; word = 0; }
      else if (!iswspace(s[c])) { x = c; word = 1; }
    }
    if (x >= 0 && !word) {
      remove_tok(t, p, q, a, v[tok_at(v, n, x)]);
    } else if (x >= 0) {
      int ws = x, we = x + 1;
      while (ws > 0 && !iswspace(s[ws - 1]) && tok_at(v, n, ws - 1) < 0) ws--;
      while (we < L && !iswspace(s[we]) && tok_at(v, n, we) < 0) we++;
      int k;                                     /* inside-out: the one closest to the word first */
      for (k = n - 1; k >= 0; k--) if (k < np || (v[k].o1 <= ws && we <= v[k].c0)) break;
      if (k >= 0) remove_tok(t, p, q, a, v[k]);
      else MessageBeep(MB_OK);                   /* word without formatting */
    } else {
      if (!rule_line(s, L)) {
        int pre = line_prefix(s, L);
        strip_inline(s + pre, L - pre, &o);
      }
      replace_range(p, q, o.p, p + o.n, p + o.n);
    }
    free(o.p); free(t);
    return;
  }
  /* with a selection: only the selected span (and the markers around it) */
  if (line_start(t, a) == line_start(t, b)) {
    int p = line_start(t, a), q = line_end(t, len, a);
    while (a > p && b < q && t[a - 1] == t[b] && wcschr(L"*_~=`", t[b])) { a--; b++; }
  }
  int k = ls, selA = -1;
  for (int p = ls; p <= le;) {
    int q = line_end(t, len, p);
    if (q > le) q = le;
    int cs = p + line_prefix(t + p, q - p), s0 = a > p ? a : p, s1 = b < q ? b : q;
    if (s0 < s1 || (s0 == s1 && s0 == p && a <= p && b >= q)) {
      int whole = s0 <= cs && s1 == q;
      if (whole && rule_line(t + p, q - p)) {        /* whole horizontal rule selected: remove it */
        wput(&o, t + k, p - k);
        if (selA < 0) selA = ls + o.n;
        k = q < le ? q + 1 : q;
      } else {
        int x0 = s0 <= cs ? p : s0;                    /* selection covers the line start: remove the prefix */
        wput(&o, t + k, x0 - k);
        if (selA < 0) selA = ls + o.n;
        int from = s0 > cs ? s0 : cs;
        if (from < s1) strip_inline(t + from, s1 - from, &o);
        k = s1;
      }
    }
    p = q + 1;
  }
  int selB = ls + o.n;
  wput(&o, t + k, le - k);
  replace_range(ls, le, o.p, selA < 0 ? ls : selA, selB);
  free(o.p); free(t);
}

static void apply_tool(int id) {
  switch (id) {
  case ID_F_BOLD: fmt_inline(L"**"); break;
  case ID_F_ITALIC: fmt_inline(L"*"); break;
  case ID_F_STRIKE: fmt_inline(L"~~"); break;
  case ID_F_MARK: fmt_inline(L"=="); break;
  case ID_F_CODE: fmt_inline(L"`"); break;
  case ID_F_H1: fmt_lines(P_H1); break;
  case ID_F_H2: fmt_lines(P_H2); break;
  case ID_F_H3: fmt_lines(P_H3); break;
  case ID_F_UL: fmt_lines(P_UL); break;
  case ID_F_OL: fmt_lines(P_OL); break;
  case ID_F_TASK: fmt_lines(P_TASK); break;
  case ID_F_QUOTE: fmt_lines(P_QUOTE); break;
  case ID_F_LINK: fmt_link(); break;
  case ID_F_CODEBLOCK: fmt_codeblock(); break;
  case ID_F_CLEAR: fmt_clear(); break;
  }
}

/* Measure with the same fonts and padding used to draw each caption. */
static int action_width(HDC dc, int id, const RECT *button) {
  HFONT iconFont = g_fIcon;
  if (id == ID_BACK || id == ID_FORWARD) {
    if (button) {
      const wchar_t *arrow = id == ID_BACK ? (iconFont ? L"\uE72B" : L"\u2190")
                                           : (iconFont ? L"\uE72A" : L"\u2192");
      RECT r = *button;
      SelectObject(dc, iconFont ? iconFont : g_fSymbol);
      DrawTextW(dc, arrow, 1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    return actionStyle == ACTIONS_ICONS ? buttonHeight : maxi(S(34), buttonHeight);
  }
  if (id == ID_ABOUT) {
    if (button) {
      SelectObject(dc, iconFont ? iconFont : g_fSymbol);
      RECT r = *button;
      DrawTextW(dc, iconFont ? L"\uE946" : L"\u24D8", 1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    return buttonHeight;
  }
  const wchar_t *icon = id == ID_TOGGLE ? (g_edit ? L"\uE890" : L"\uE70F") :
                        id == ID_OPEN ? L"\uE8E5" : id == ID_SAVE ? L"\uE74E" : L"\uE790";
  if (actionStyle == ACTIONS_ICONS) {
    if (button) {
      RECT r = *button;
      SelectObject(dc, iconFont ? iconFont : g_fUi);
      DrawTextW(dc, iconFont ? icon : button_label(id), 1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    return buttonHeight;
  }
  const wchar_t *parts[] = {iconFont ? icon : NULL, button_label(id)};
  HFONT fonts[] = {iconFont, g_fUi};
  int pad = actionStyle == ACTIONS_TIGHT ? S(5) : S(10);
  int x = pad;
  /* Reserve the longer action's width so Open and Save don't move on toggle. */
  int extra = 0;
  if (id == ID_TOGGLE && actionStyle == ACTIONS_NORMAL) {
    SIZE edit = {0}, view = {0};
    const wchar_t *a = toggle_action(0), *b = toggle_action(1);
    SelectObject(dc, g_fUi);
    GetTextExtentPoint32W(dc, a, (int)wcslen(a), &edit);
    GetTextExtentPoint32W(dc, b, (int)wcslen(b), &view);
    extra = maxi(edit.cx, view.cx) - (g_edit ? view.cx : edit.cx);
  }
  for (int i = 0; i < (int)ARRAYSIZE(parts); i++) {
    if (!parts[i]) continue;
    SIZE s = {0};
    int len = (int)wcslen(parts[i]);
    SelectObject(dc, fonts[i]);
    GetTextExtentPoint32W(dc, parts[i], len, &s);
    if (button)
      TextOutW(dc, button->left + x + extra/2, (button->top + button->bottom - s.cy) / 2, parts[i], len);
    x += s.cx;
    if (i == 0) x += actionStyle == ACTIONS_TIGHT ? S(5) : S(8);
  }
  return x + pad + extra;
}

static void fill_color(HDC dc, const RECT *r, COLORREF color) {
  COLORREF prev = SetDCBrushColor(dc, color);
  FillRect(dc, r, (HBRUSH)GetStockObject(DC_BRUSH));
  SetDCBrushColor(dc, prev);
}

static LRESULT tooltip_draw(NMTTCUSTOMDRAW *tip) {
  NMCUSTOMDRAW *d = &tip->nmcd;
  if (highContrast || !g_fUi || d->dwDrawStage != CDDS_PREPAINT ||
      (tip->uDrawFlags & DT_CALCRECT)) return CDRF_DODEFAULT;
  wchar_t text[128];
  int n = GetWindowTextW(d->hdr.hwndFrom, text, ARRAYSIZE(text));
  if (!n) return CDRF_DODEFAULT;
  RECT r;
  GetClientRect(d->hdr.hwndFrom, &r);
  HDC dc = d->hdc;
  int saved = SaveDC(dc);
  fill_color(dc, &r, darkControls ? RGB(43,43,43) : RGB(249,249,249));
  SelectObject(dc, g_fUi);
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, darkControls ? colors.label : RGB(26,26,26));
  DrawTextW(dc, text, n, &r, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
  RestoreDC(dc, saved);
  return CDRF_SKIPDEFAULT;
}

static LRESULT toolbar_draw(NMCUSTOMDRAW *d) {
  if (d->dwDrawStage == CDDS_PREPAINT) {
    if (!highContrast) {
      RECT r;
      GetClientRect(d->hdr.hwndFrom, &r);
      fill_color(d->hdc, &r, colors.bar);
    }
    return CDRF_NOTIFYITEMDRAW;
  }
  /* Leave hot/pressed state rendering to Windows in contrast themes. */
  if (d->dwDrawStage == CDDS_ITEMPREPAINT && highContrast) return CDRF_NOTIFYPOSTPAINT;
  if (d->dwDrawStage != (highContrast ? CDDS_ITEMPOSTPAINT : CDDS_ITEMPREPAINT))
    return CDRF_DODEFAULT;
  int id = (int)d->dwItemSpec;
  if (!id) return CDRF_DODEFAULT;
  int saved = SaveDC(d->hdc);
  RECT r = d->rc;
  IntersectClipRect(d->hdc, r.left, r.top, r.right, r.bottom);
  int arrow = id == ID_BACK || id == ID_FORWARD;
  int disabled = (d->uItemState & CDIS_DISABLED) != 0;
  if (!highContrast && !disabled && (d->uItemState & (CDIS_HOT | CDIS_SELECTED))) {
    SetDCBrushColor(d->hdc, d->uItemState & CDIS_SELECTED ? colors.pressed : colors.hover);
    SelectObject(d->hdc, GetStockObject(DC_BRUSH));
    SelectObject(d->hdc, GetStockObject(NULL_PEN));
    if (arrow) {
      int left = (r.left + r.right - buttonHeight) / 2;
      Ellipse(d->hdc, left, r.top, left + buttonHeight, r.bottom);
    } else RoundRect(d->hdc, r.left, r.top, r.right, r.bottom, S(8), S(8));
  }
  SetBkMode(d->hdc, TRANSPARENT);
  SetTextColor(d->hdc, disabled ? (highContrast ? GetSysColor(COLOR_GRAYTEXT) :
                                  blend(colors.bar, colors.label, 38)) : colors.label);
  const Tool *tool = format_tool(id);
  if (tool) draw_tool(d->hdc, r, tool);
  else action_width(d->hdc, id, &r);
  if (GetFocus() == d->hdr.hwndFrom &&
      SendMessageW(d->hdr.hwndFrom, TB_GETHOTITEM, 0, 0) ==
      SendMessageW(d->hdr.hwndFrom, TB_COMMANDTOINDEX, id, 0))
    DrawFocusRect(d->hdc, &r);
  RestoreDC(d->hdc, saved);
  return highContrast ? CDRF_DODEFAULT : CDRF_SKIPDEFAULT;
}

/* Coalesce RichEdit notifications. Don't fetch the document for every
   selection change, or while the editor is streaming in new content. */
#define UPDATE_STATUS (WM_APP + 2)
static BOOL statusPending;
static wchar_t statusText[4][96];

static void draw_status_text(HDC dc, RECT r, const wchar_t *text) {
  HFONT old = SelectObject(dc, g_fSmall);
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, colors.subtle);
  r.left += S(6);
  DrawTextW(dc, text, -1, &r, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
  SelectObject(dc, old);
}

/* Without SetWindowTheme the status control can paint a light frame outside
   each owner-drawn pane. Keep the native pane layout and paint one surface. */
static LRESULT CALLBACK status_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp,
                                    UINT_PTR id, DWORD_PTR data) {
  (void)data;
  if (msg == WM_NCDESTROY) RemoveWindowSubclass(h, status_proc, id);
  if (!darkControls || (msg != WM_PAINT && msg != WM_PRINTCLIENT))
    return DefSubclassProc(h, msg, wp, lp);
  PAINTSTRUCT ps;
  HDC dc = wp ? (HDC)wp : BeginPaint(h, &ps);
  int saved = SaveDC(dc);
  RECT r;
  GetClientRect(h, &r);
  fill_color(dc, &r, colors.bar);
  int ends[ARRAYSIZE(statusText)];
  int count = (int)SendMessageW(h, SB_GETPARTS, ARRAYSIZE(ends), (LPARAM)ends);
  for (int i = 0; i < count && i < (int)ARRAYSIZE(ends); i++) {
    RECT pane = r;
    if (i) pane.left = ends[i-1] + S(2);
    if (ends[i] >= 0) pane.right = ends[i];
    pane.top += S(2);
    pane.left += S(1);
    draw_status_text(dc, pane, statusText[i]);
  }
  RestoreDC(dc, saved);
  if (!wp) EndPaint(h, &ps);
  return 0;
}

static void refresh_status(void) {
  if (!statusPending && g_status) statusPending = PostMessageW(g_wnd, UPDATE_STATUS, 0, 0);
}

static void update_status(void) {
  statusPending = FALSE;
  if (!g_re || g_loading) return;

  CHARRANGE sel={0};
  SendMessageW(g_re,EM_EXGETSEL,0,(LPARAM)&sel);
  int row=(int)SendMessageW(g_re,EM_EXLINEFROMCHAR,0,sel.cpMax);
  if (countStale) {
    wchar_t *raw=g_edit?editor_text():NULL;
    const wchar_t *t=raw?raw:g_src;
    charCount=0;
    if(t) while(*t){
      if(t[0]>=0xd800 && t[0]<=0xdbff && t[1]>=0xdc00 && t[1]<=0xdfff) ++t;
      ++t; ++charCount;
    }
    free(raw);
    countStale=0;
  }
  DWORD n=0,d=0;
  SendMessageW(g_re,EM_GETZOOM,(WPARAM)&n,(LPARAM)&d);
  wchar_t a[96],z[32];
  swprintf(a,96,ui_text(L"Ln %d     Characters: %u", L"Стр. %d     Символов: %u"),row+1,charCount);
  swprintf(z,32,L"%d%%",n&&d?MulDiv(n,100,d):100);
  static const wchar_t *enc[]={L"UTF-8",L"UTF-8 BOM",L"UTF-16 LE",L"ANSI"};
  const wchar_t *items[]={a,z,g_crlf?L"Windows (CRLF)":L"Unix (LF)",enc[g_enc]};
  for (int i = 0; i < 4; i++) {
    if (!wcscmp(statusText[i], items[i])) continue;
    wcscpy(statusText[i], items[i]);
    if (darkControls)
      SendMessageW(g_status, SB_SETTEXTW, i | SBT_OWNERDRAW | SBT_NOBORDERS, (LPARAM)statusText[i]);
    else
      SendMessageW(g_status, SB_SETTEXTW, i, (LPARAM)statusText[i]);
  }
}

static void theme_controls(void) {
  HWND bars[] = {g_mainBar, g_sideBar, g_formatBar};
  for (int i = 0; i < 3; i++) {
    window_theme(bars[i], darkControls ? L"DarkMode_Explorer" : NULL);
    HWND tip = (HWND)SendMessageW(bars[i], TB_GETTOOLTIPS, 0, 0);
    if (tip) {
      SendMessageW(tip, TTM_POP, 0, 0);
      window_theme(tip, darkControls ? L"DarkMode_Explorer" : NULL);
      if (highContrast) SetWindowRgn(tip, NULL, FALSE);
      tooltip_delays(tip);
    }
  }
  window_theme(g_status, darkControls ? L"" : NULL);
  SendMessageW(g_status, SB_SETBKCOLOR, 0, darkControls ? colors.bar : CLR_DEFAULT);
  memset(statusText, 0, sizeof statusText);
  refresh_status();
}

static void paint_bar(HWND h) {
  PAINTSTRUCT ps;
  HDC dc = BeginPaint(h, &ps);
  RECT rc;
  GetClientRect(h, &rc);
  rc.bottom = barHeight;
  fill_color(dc, &rc, colors.bar);
  rc.top = rc.bottom - 1;
  fill_color(dc, &rc, colors.divider);
  EndPaint(h, &ps);
}

static void set_button_width(HWND bar, int id, int width) {
  TBBUTTONINFOW info = { .cbSize = sizeof info, .dwMask = TBIF_SIZE, .cx = (WORD)width };
  SendMessageW(bar, TB_SETBUTTONINFOW, id, (LPARAM)&info);
}

static void layout_actions(int width) {
  HDC dc = GetDC(g_wnd);
  int saved = SaveDC(dc);
  int mainWidths[ARRAYSIZE(mainActions)], sideWidths[ARRAYSIZE(sideActions)];
  int left, right, pad = S(8);
  int room = width - 2 * pad;
  int fixed = g_edit ? separatorSpace : 0;
  int minTools = g_edit ? fixed + NTOOLS * S(25) : 0;
  /* Keep all controls on one row. Tighten the captions before falling
     back to icons, without changing the accessible names or font size. */
  for (actionStyle = ACTIONS_NORMAL; ; actionStyle++) {
    left = right = 0;
    for (size_t i = 0; i < ARRAYSIZE(mainActions); i++) {
      mainWidths[i] = action_width(dc, mainActions[i], NULL);
      left += mainWidths[i];
    }
    for (size_t i = 0; i < ARRAYSIZE(sideActions); i++) {
      sideWidths[i] = action_width(dc, sideActions[i], NULL);
      right += sideWidths[i];
    }
    if (left + right + minTools <= room || actionStyle == ACTIONS_ICONS) break;
  }
  if (actionStyle == ACTIONS_ICONS) {
    int count = ARRAYSIZE(mainActions) + ARRAYSIZE(sideActions) + (g_edit ? NTOOLS : 0);
    int cell = maxi(1, min(buttonHeight, (room - fixed) / count));
    for (size_t i = 0; i < ARRAYSIZE(mainActions); i++) mainWidths[i] = cell;
    for (size_t i = 0; i < ARRAYSIZE(sideActions); i++) sideWidths[i] = cell;
    left = cell * ARRAYSIZE(mainActions);
    right = cell * ARRAYSIZE(sideActions);
  }
  for (size_t i = 0; i < ARRAYSIZE(mainActions); i++)
    set_button_width(g_mainBar, mainActions[i], mainWidths[i]);
  for (size_t i = 0; i < ARRAYSIZE(sideActions); i++)
    set_button_width(g_sideBar, sideActions[i], sideWidths[i]);
  RestoreDC(dc, saved);
  ReleaseDC(g_wnd, dc);
  int y = (barHeight - buttonHeight) / 2;
  MoveWindow(g_mainBar, pad, y, left, buttonHeight, TRUE);
  MoveWindow(g_sideBar, width - pad - right, y, right, buttonHeight, TRUE);
  if (g_edit) {
    int cell = maxi(1, min(S(32), (room - left - right - fixed) / NTOOLS));
    for (int k = 0; k < NTOOLS; k++)
      set_button_width(g_formatBar, TOOLS[k].id, cell);
    MoveWindow(g_formatBar, pad + left, y,
               cell * NTOOLS + separatorSpace, buttonHeight, TRUE);
  }
}

static void layout(void) {
  if (!g_re || IsIconic(g_wnd)) return;
  RECT rc, status;
  GetClientRect(g_wnd, &rc);
  layout_actions(rc.right);
  SendMessageW(g_status, WM_SIZE, 0, 0);
  GetWindowRect(g_status, &status);
  int parts[] = {rc.right - S(315), rc.right - S(240), rc.right - S(105), -1};
  SendMessageW(g_status, SB_SETPARTS, ARRAYSIZE(parts), (LPARAM)parts);
  int hh = rc.bottom - barHeight - (status.bottom - status.top);
  MoveWindow(g_re, 0, barHeight, rc.right, maxi(0, hh), TRUE);
  set_rect();
  refresh_status();
}

static void maybe_rerender(void) {
  if (!g_src || g_edit || IsIconic(g_wnd) || re_width() == g_renderW) return;
  render_view(0);
  restore_place(resizePlace);
}

/* Only the surface is a fallback. RichEdit still owns the scrollbar,
   including its thumb geometry, hit testing, capture and scrolling. */
static void paint_scroll_fallback(HWND h, HDC target) {
  SCROLLBARINFO sb = { .cbSize = sizeof sb };
  RECT window;
  if ((!target && !IsWindowVisible(h)) || !GetScrollBarInfo(h, OBJID_VSCROLL, &sb) ||
      (sb.rgstate[0] & STATE_SYSTEM_INVISIBLE) || IsRectEmpty(&sb.rcScrollBar) ||
      !GetWindowRect(h, &window)) return;
  POINT pt;
  BOOL hot = !target && GetCursorPos(&pt) && PtInRect(&sb.rcScrollBar, pt);
  RECT r = sb.rcScrollBar;
  OffsetRect(&r, -window.left, -window.top);
  HDC dc = target ? target : GetWindowDC(h);
  if (!dc) return;
  fill_color(dc, &r, RGB(23,23,23));
  if (sb.xyThumbBottom > sb.xyThumbTop && !(sb.rgstate[0] & STATE_SYSTEM_UNAVAILABLE)) {
    int width = min(r.right - r.left, S(hot ? 6 : 2));
    int x = (r.left + r.right - width + 1) / 2;
    RECT thumb = { x, r.top + sb.xyThumbTop, x + width, r.top + sb.xyThumbBottom };
    fill_color(dc, &thumb, RGB(133,133,133));
    InflateRect(&thumb, 0, -S(1));
    fill_color(dc, &thumb, RGB(149,149,149));
  }
  if (!target) ReleaseDC(h, dc);
}

static HMENU document_menu(HWND h) {
  HMENU menu = CreatePopupMenu();
  if (!menu) return NULL;
  CHARRANGE sel;
  SendMessageW(h, EM_EXGETSEL, 0, (LPARAM)&sel);
  UINT selection = sel.cpMin != sel.cpMax ? MF_ENABLED : MF_GRAYED;
  UINT all = GetWindowTextLengthW(h) ? MF_ENABLED : MF_GRAYED;

  /* Use RichEdit messages as command IDs so Paste follows the Ctrl+V path. */
  if (g_edit) {
    UINT undo = SendMessageW(h, EM_CANUNDO, 0, 0) ? MF_ENABLED : MF_GRAYED;
    AppendMenuW(menu, MF_STRING | undo, EM_UNDO, ui_text(L"&Undo", L"&Отменить"));
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING | selection, WM_CUT, ui_text(L"Cu&t", L"Выре&зать"));
  }
  AppendMenuW(menu, MF_STRING | selection, WM_COPY, ui_text(L"&Copy", L"&Копировать"));
  if (g_edit) {
    UINT paste = IsClipboardFormatAvailable(CF_UNICODETEXT) ? MF_ENABLED : MF_GRAYED;
    AppendMenuW(menu, MF_STRING | paste, WM_PASTE, ui_text(L"&Paste", L"Вст&авить"));
    AppendMenuW(menu, MF_STRING | selection, WM_CLEAR, ui_text(L"&Delete", L"&Удалить"));
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
  }
  AppendMenuW(menu, MF_STRING | all, EM_SETSEL, ui_text(L"Select &All", L"Выделить в&сё"));
  return menu;
}

static void show_document_menu(HWND h, LPARAM pos) {
  SetFocus(h);
  POINT pt = { (short)LOWORD(pos), (short)HIWORD(pos) };
  if (pt.x == -1 && pt.y == -1) { /* Menu key or Shift+F10 */
    RECT rc;
    GetClientRect(h, &rc);
    if (!GetCaretPos(&pt) || !PtInRect(&rc, pt)) {
      pt.x = rc.right / 2;
      pt.y = rc.bottom / 2;
    } else pt.y += S(18);
    ClientToScreen(h, &pt);
  }
  HMENU menu = document_menu(h);
  if (!menu) return;
  UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
                            pt.x, pt.y, 0, g_wnd, NULL);
  DestroyMenu(menu);
  if (cmd && (g_edit || cmd == WM_COPY || cmd == EM_SETSEL))
    SendMessageW(h, cmd, 0, cmd == EM_SETSEL ? -1 : 0);
}

static LRESULT CALLBACK re_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_CONTEXTMENU && (HWND)w == h) {
    show_document_menu(h, l);
    return 0;
  }
  /* RichEdit handles Ctrl+V on keydown, not necessarily via WM_PASTE. */
  BOOL ctrlV = m == WM_KEYDOWN && w == 'V' && (GetKeyState(VK_CONTROL) & 0x8000) &&
               !(GetKeyState(VK_MENU) & 0x8000);
  if (g_edit && (ctrlV || m == WM_PASTE)) {
    if (IsClipboardFormatAvailable(CF_UNICODETEXT))
      SendMessageW(h, EM_PASTESPECIAL, CF_UNICODETEXT, 0);
    return 0;
  }
  LRESULT r = CallWindowProcW(g_reProc, h, m, w, l);
  if (darkControls && !ux.set) {
    if (m == WM_NCMOUSEMOVE && w == HTVSCROLL) {
      TRACKMOUSEEVENT track = { sizeof track, TME_NONCLIENT | TME_LEAVE, h, 0 };
      TrackMouseEvent(&track);
    }
    if (m == WM_PRINT && (l & PRF_NONCLIENT)) paint_scroll_fallback(h, (HDC)w);
    else if (m == WM_NCPAINT || m == WM_PAINT || m == WM_VSCROLL ||
             m == WM_MOUSEWHEEL || m == WM_NCMOUSELEAVE || m == WM_NCMOUSEMOVE ||
             m == WM_NCLBUTTONDOWN) paint_scroll_fallback(h, NULL);
  }
  /* RichEdit shows the caret again at various moments; when switching back to edit
     mode the focus is recreated (toggle_mode), which resets the HideCaret count */
  if(m==WM_MOUSEWHEEL || m==EM_SETZOOM) refresh_status();
  if (!g_edit && m != WM_NCDESTROY && GetFocus() == h) HideCaret(h);
  return r;
}

static BOOL is_dark(void) {
  DWORD light=1, cb=sizeof light;
  RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",L"AppsUseLightTheme",RRF_RT_REG_DWORD,NULL,&light,&cb);
  return theme==2 || (!theme && light==0);
}

/* One change can generate several broadcasts. Never touch the editable
   document or its undo stack just because the accent changed. */
static void refresh_accent(COLORREF accent) {
  if (highContrast || accent == colors.accent) return;
  set_palette(accent, FALSE);
  if (!g_edit && g_src) render_view(1);
}

static void apply_theme(HWND h){
  if(!g_re) return;
  dark=is_dark();
  read_palette();
  theme_controls();
  DwmSetWindowAttribute(h,20,&darkControls,sizeof darkControls);
  window_theme(g_re, darkControls ? L"DarkMode_Explorer" : L"Explorer");
  SendMessageW(g_re,EM_SETBKGNDCOLOR,0,colors.page);
  if(g_edit){
    LRESULT modified=SendMessageW(g_re,EM_GETMODIFY,0,0);
    g_loading=1;
    CHARFORMAT2W cf={0};
    cf.cbSize=sizeof cf;
    cf.dwMask=CFM_COLOR;
    cf.crTextColor=colors.ink;
    SendMessageW(g_re,EM_SETCHARFORMAT,SCF_DEFAULT,(LPARAM)&cf);
    SendMessageW(g_re,EM_SETCHARFORMAT,SCF_ALL,(LPARAM)&cf);
    SendMessageW(g_re,EM_SETMODIFY,modified,0);
    g_loading=0;
  } else render_view(1);
  layout();
  RedrawWindow(h,NULL,NULL,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_FRAME);
}

#define REPOSITORY_URL L"https://github.com/akkawa/MD-Reader"

/* Keep the original copyright and permission notice available offline, even
   when only MDReader.exe is distributed. RCDATA isn't NUL-terminated. */
static wchar_t *license_text(void) {
  HRSRC resource = FindResourceW(g_inst, L"MIT_LICENSE", RT_RCDATA);
  if (!resource) return NULL;
  DWORD bytes = SizeofResource(g_inst, resource);
  HGLOBAL data = LoadResource(g_inst, resource);
  const char *utf8 = data ? (const char *)LockResource(data) : NULL;
  if (!utf8 || !bytes || bytes > INT_MAX) return NULL;
  wchar_t *text = malloc(((size_t)bytes + 1) * sizeof *text);
  if (!text) oom();
  int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, (int)bytes, text, (int)bytes);
  if (!n) { free(text); return NULL; }
  text[n] = 0;
  return text;
}

static void show_license(HWND parent) {
  wchar_t *text = license_text();
  if (!text) {
    MessageBoxW(parent, ui_text(L"Could not load the license.", L"Не удалось загрузить лицензию."),
                APP_NAME, MB_OK | MB_ICONERROR);
    return;
  }
  TASKDIALOGCONFIG dialog = {0};
  dialog.cbSize = sizeof dialog;
  dialog.hwndParent = parent;
  dialog.dwFlags = TDF_POSITION_RELATIVE_TO_WINDOW | TDF_ALLOW_DIALOG_CANCELLATION;
  dialog.dwCommonButtons = TDCBF_OK_BUTTON;
  dialog.pszWindowTitle = ui_text(L"MIT License", L"Лицензия MIT");
  dialog.pszContent = text;
  dialog.cxWidth = 320;
  if (FAILED(TaskDialogIndirect(&dialog, NULL, NULL, NULL)))
    MessageBoxW(parent, text, dialog.pszWindowTitle, MB_OK);
  free(text);
}

/* TaskDialog forces the system icon size. Give the logo a separate header
   and let Windows pick the matching frame from the application icon. */
static void layout_about(HWND h) {
  RECT owner, win, client;
  GetWindowRect(GetParent(h), &owner);
  GetWindowRect(h, &win);
  GetClientRect(h, &client);
  MONITORINFO mi = { .cbSize = sizeof mi };
  GetMonitorInfoW(MonitorFromWindow(GetParent(h), MONITOR_DEFAULTTONEAREST), &mi);
  RECT work = mi.rcWork;
  int width = win.right - win.left, height = win.bottom - win.top;
  int side = S(96), gap = S(2);
  int header = side + 2 * gap;
  height += header;
  int x = (owner.left + owner.right - width) / 2;
  int y = (owner.top + owner.bottom - height) / 2;
  SetWindowPos(h, NULL, maxi(work.left, min(x, work.right - width)),
               maxi(work.top, min(y, work.bottom - height)), width, height, SWP_NOZORDER);
  for (HWND child = GetWindow(h, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
    RECT r;
    GetWindowRect(child, &r);
    MapWindowPoints(NULL, h, (POINT *)&r, 2);
    SetWindowPos(child, NULL, r.left, r.top + header, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
  }
  HWND logo = CreateWindowW(L"STATIC", NULL, WS_CHILD | WS_VISIBLE | SS_ICON | SS_REALSIZEIMAGE,
                            (client.right - side) / 2, gap, side, side, h,
                            (HMENU)(INT_PTR)IDC_ABOUT_LOGO, g_inst, NULL);
  HICON icon = (HICON)LoadImageW(g_inst, MAKEINTRESOURCEW(IDI_MDREADER), IMAGE_ICON, side, side, 0);
  if (logo) SendMessageW(logo, STM_SETICON, (WPARAM)icon, 0);
  else if (icon) DestroyIcon(icon);

  /* The Windows text document used for .md and .txt, not the application logo. */
  HMODULE icons = LoadLibraryExW(L"imageres.dll", NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (icons) {
    HICON doc = NULL;
    if (SUCCEEDED(LoadIconMetric(icons, MAKEINTRESOURCEW(102), LIM_LARGE, &doc)))
      SendDlgItemMessageW(h, IDC_ABOUT_DOCUMENT, STM_SETICON, (WPARAM)doc, 0);
    FreeLibrary(icons);
  }
}

static const wchar_t *about_heading(void) {
  return ui_text(APP_NAME L"\r\nVersion " MD_VERSION_STRING,
                 APP_NAME L"\r\nВерсия " MD_VERSION_STRING);
}

/* Keep the standard Windows dialog appearance independent of the editor theme. */
static INT_PTR CALLBACK about_proc(HWND h, UINT message, WPARAM wp, LPARAM lp) {
  switch (message) {
  case WM_INITDIALOG:
    SetWindowTextW(h, button_label(ID_ABOUT));
    SetDlgItemTextW(h, IDC_ABOUT_NAME, about_heading());
    SetDlgItemTextW(h, IDC_ABOUT_DETAILS, (const wchar_t *)lp);
    SetDlgItemTextW(h, IDC_ABOUT_LINKS, ui_text(
      L"<a href=\"" REPOSITORY_URL L"\">GitHub repository</a>   ·   <a href=\"license\">MIT License</a>",
      L"<a href=\"" REPOSITORY_URL L"\">Репозиторий на GitHub</a>   ·   <a href=\"license\">Лицензия MIT</a>"));
    layout_about(h);
    SetFocus(GetDlgItem(h, IDOK));
    return FALSE;
  case WM_NOTIFY: {
    const NMLINK *link = (const NMLINK *)lp;
    if (link->hdr.idFrom != IDC_ABOUT_LINKS ||
        (link->hdr.code != NM_CLICK && link->hdr.code != NM_RETURN)) return FALSE;
    const wchar_t *target = link->item.szUrl;
    if (!wcscmp(target, L"license")) show_license(h);
    else if (!wcscmp(target, REPOSITORY_URL) &&
             (INT_PTR)ShellExecuteW(h, L"open", REPOSITORY_URL, NULL, NULL, SW_SHOWNORMAL) <= 32)
      MessageBoxW(h, ui_text(L"Could not open the repository:\n" REPOSITORY_URL,
                             L"Не удалось открыть репозиторий:\n" REPOSITORY_URL), APP_NAME, MB_ICONERROR);
    return TRUE;
  }
  case WM_COMMAND:
    if (LOWORD(wp) != IDOK && LOWORD(wp) != IDCANCEL) return FALSE;
    EndDialog(h, LOWORD(wp));
    return TRUE;
  case WM_DESTROY: {
    HICON doc = (HICON)SendDlgItemMessageW(h, IDC_ABOUT_DOCUMENT, STM_SETICON, 0, 0);
    HICON logo = (HICON)SendDlgItemMessageW(h, IDC_ABOUT_LOGO, STM_SETICON, 0, 0);
    if (doc) DestroyIcon(doc);
    if (logo) DestroyIcon(logo);
    return FALSE;
  }
  }
  return FALSE;
}

static void show_about(HWND h) {
  const wchar_t *details = ui_text(
    L"Notepad for Markdown\n\nDeveloped by akkawa with OpenAI Codex.",
    L"Блокнот для Markdown\n\nРазработчик: akkawa\nПри участии OpenAI Codex");
  if (DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_ABOUT), h, about_proc, (LPARAM)details) == -1) {
    wchar_t text[512];
    swprintf(text, ARRAYSIZE(text), L"%ls\n\n%ls\n\n" REPOSITORY_URL
             L"\nMIT · © 2026 Luigi Ciccone", about_heading(), details);
    MessageBoxW(h, text, button_label(ID_ABOUT), MB_OK | MB_ICONINFORMATION);
  }
}

static void theme_menu(HWND h){
  HMENU menu=CreatePopupMenu();
  AppendMenuW(menu, MF_STRING, 1, ui_text(L"&System", L"&Системная"));
  AppendMenuW(menu, MF_STRING, 2, ui_text(L"&Light", L"С&ветлая"));
  AppendMenuW(menu, MF_STRING, 3, ui_text(L"&Dark", L"&Тёмная"));
  CheckMenuRadioItem(menu,1,3,theme+1,MF_BYCOMMAND);
  RECT rc;
  SendMessageW(g_sideBar, TB_GETRECT, ID_THEME, (LPARAM)&rc);
  MapWindowPoints(g_sideBar, NULL, (POINT *)&rc, 2);
  int id=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTALIGN|TPM_NONOTIFY,rc.right,rc.bottom,0,h,NULL);
  DestroyMenu(menu);
  if(id>=1 && id<=3){
    theme=id-1;
    RegSetKeyValueW(HKEY_CURRENT_USER,placementKey,L"Theme",REG_DWORD,&theme,sizeof theme);
    apply_theme(h);
  }
  SetFocus(g_re);
}

static LRESULT CALLBACK wnd_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
  if (findMessage && msg == findMessage && lp == (LPARAM)&findOptions) {
    if (findOptions.Flags & FR_DIALOGTERM) {
      findDialog = NULL;
      SetFocus(g_re);
    } else if ((findOptions.Flags & FR_FINDNEXT) && !find_next(findQuery, findOptions.Flags)) {
      MessageBoxW(findDialog, ui_text(L"Text not found.", L"Текст не найден."), APP_NAME, MB_OK | MB_ICONINFORMATION);
    }
    return 0;
  }
  switch (msg) {
  case WM_CREATE: {
    read_palette();
    g_wnd = h;
    findMessage = RegisterWindowMessageW(FINDMSGSTRINGW);
    g_dpi = GetDpiForWindow(h);
    g_mainBar = create_toolbar(h, mainActions, ARRAYSIZE(mainActions));
    g_sideBar = create_toolbar(h, sideActions, ARRAYSIZE(sideActions));
    g_formatBar = create_toolbar(h, NULL, NTOOLS);
    g_status = CreateWindowExW(0, STATUSCLASSNAMEW, NULL, WS_CHILD | WS_VISIBLE | CCS_BOTTOM,
                               0, 0, 0, 0, h, NULL, g_inst, NULL);
    if (!g_mainBar || !g_sideBar || !g_formatBar || !g_status) return -1;
    navigation_buttons();
    if (!ux.set) SetWindowSubclass(g_status, status_proc, 1, 0);
    ui_metrics();
    theme_controls();
    ShowWindow(g_mainBar, SW_SHOWNA);
    ShowWindow(g_sideBar, SW_SHOWNA);

    g_re = CreateWindowExW(0, MSFTEDIT_CLASS, L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_NOHIDESEL | ES_DISABLENOSCROLL,
                           0, 0, 0, 0, h, (HMENU)(INT_PTR)ID_EDIT, g_inst, NULL);
    if (!g_re) { MessageBoxW(h, ui_text(L"Could not create the RichEdit control.", L"Не удалось создать поле редактирования RichEdit."), APP_NAME, MB_ICONERROR); return -1; }
    SendMessageW(g_re, EM_EXLIMITTEXT, 0, 0x7FFFFFFE);
    SendMessageW(g_re, EM_SETEVENTMASK, 0, ENM_SELCHANGE | ENM_CHANGE | ENM_LINK | ENM_DROPFILES);
    SendMessageW(g_re, EM_AUTOURLDETECT, 0, 0);
    SendMessageW(g_re, EM_SETTYPOGRAPHYOPTIONS, TO_ADVANCEDTYPOGRAPHY, TO_ADVANCEDTYPOGRAPHY);
    SendMessageW(g_re, EM_SETBKGNDCOLOR, 0, colors.page);
    SendMessageW(g_re, EM_SETEDITSTYLE, SES_HIDEGRIDLINES, SES_HIDEGRIDLINES);
    g_reProc = (WNDPROC)SetWindowLongPtrW(g_re, GWLP_WNDPROC, (LONG_PTR)re_proc);
    DragAcceptFiles(g_re, TRUE);
    return 0;
  }
  case WM_SIZE:
    if (wp == SIZE_MINIMIZED) return 0;
    /* Capture before layout reflows the old RTF. During a drag, keep the
       original anchor and defer the expensive stream until the drag ends. */
    if (!g_inSizeMove && g_src && !g_edit) resizePlace = reading_place();
    layout();
    if (!g_inSizeMove) maybe_rerender();
    return 0;
  case WM_DPICHANGED: {
    const RECT *bounds = (const RECT *)lp;
    int oldDpi = g_dpi;
    int sizing = g_inSizeMove;
    ReadingPlace place = sizing && g_src && !g_edit ? resizePlace :
                         g_src ? reading_place() : (ReadingPlace){0};
    g_dpi = HIWORD(wp);
    if (g_re) ui_metrics();
    g_inSizeMove = 1; /* The nested WM_SIZE must not stream the document twice. */
    SetWindowPos(h, NULL, bounds->left, bounds->top, bounds->right - bounds->left,
                 bounds->bottom - bounds->top, SWP_NOZORDER | SWP_NOACTIVATE);
    g_inSizeMove = sizing;
    layout();
    if (g_src) {
      canReturn = 0;
      if (!g_edit) render_view(0);
      if (!place.clippedHeight) place.y = MulDiv(place.y, g_dpi, oldDpi);
      restore_place(place);
      if (sizing && !g_edit) resizePlace = place;
    }
    InvalidateRect(h, NULL, FALSE);
    return 0;
  }
  case WM_ENTERSIZEMOVE:
    if (g_src && !g_edit) resizePlace = reading_place();
    g_inSizeMove = 1;
    return 0;
  case WM_EXITSIZEMOVE: g_inSizeMove = 0; maybe_rerender(); return 0;
  case WM_GETMINMAXINFO: {
    MINMAXINFO *mm = (MINMAXINFO *)lp;
    mm->ptMinTrackSize.x = S(600);
    mm->ptMinTrackSize.y = S(300);
    return 0;
  }
  case WM_ERASEBKGND: return 1;
  case WM_PAINT: paint_bar(h); return 0;
  case UPDATE_STATUS: update_status(); return 0;
  case WM_DRAWITEM: {
    DRAWITEMSTRUCT *d = (DRAWITEMSTRUCT *)lp;
    if (d->hwndItem != g_status) break;
    int saved = SaveDC(d->hDC);
    RECT r = d->rcItem;
    fill_color(d->hDC, &r, colors.bar);
    draw_status_text(d->hDC, r, (LPCWSTR)d->itemData);
    RestoreDC(d->hDC, saved);
    return TRUE;
  }
  case WM_APPCOMMAND:
    if (GET_APPCOMMAND_LPARAM(lp) == APPCOMMAND_BROWSER_BACKWARD ||
        GET_APPCOMMAND_LPARAM(lp) == APPCOMMAND_BROWSER_FORWARD) {
      navigate(GET_APPCOMMAND_LPARAM(lp) == APPCOMMAND_BROWSER_FORWARD);
      return TRUE;
    }
    break;
  case WM_COMMAND:
    if (LOWORD(wp) >= ID_F_BOLD && LOWORD(wp) < ID_F_LAST) {
      if (g_edit) apply_tool(LOWORD(wp));
      return 0;
    }
    switch (LOWORD(wp)) {
    case ID_BACK: case ID_FORWARD: navigate(LOWORD(wp) == ID_FORWARD); return 0;
    case ID_THEME: theme_menu(h); return 0;
    case ID_ABOUT: show_about(h); SetFocus(g_re); return 0;
    case ID_TOGGLE: toggle_mode(); return 0;
    case ID_FIND: cmd_find(); return 0;
    case ID_OPEN: cmd_open(); SetFocus(g_re); return 0;
    case ID_SAVE: cmd_save(); SetFocus(g_re); return 0;
    case ID_EDIT:
      if (HIWORD(wp) == EN_CHANGE && g_edit && !g_loading) {
        canReturn = 0;
        countStale = 1;
        refresh_status();
        if (!g_dirty) { g_dirty = 1; update_title(); }
      }
      return 0;
    }
    break;
  case WM_NOTIFY: {
    const NMHDR *nh = (const NMHDR *)lp;
    if (nh->hwndFrom == g_mainBar || nh->hwndFrom == g_sideBar || nh->hwndFrom == g_formatBar) {
      if (nh->code == NM_CUSTOMDRAW) return toolbar_draw((NMCUSTOMDRAW *)lp);
      if (nh->code == TBN_GETINFOTIPW) {
        NMTBGETINFOTIPW *tip = (NMTBGETINFOTIPW *)lp;
        const wchar_t *text = command_label(tip->iItem);
        switch (tip->iItem) {
        case ID_BACK: text = ui_text(L"Back (Alt+←)", L"Назад (Alt+←)"); break;
        case ID_FORWARD: text = ui_text(L"Forward (Alt+→)", L"Вперёд (Alt+→)"); break;
        case ID_OPEN: text = ui_text(L"Open (Ctrl+O)", L"Открыть (Ctrl+O)"); break;
        case ID_SAVE: text = ui_text(L"Save (Ctrl+S)", L"Сохранить (Ctrl+S)"); break;
        }
        lstrcpynW(tip->pszText, text, tip->cchTextMax);
        return 0;
      }
      break;
    }
    if (nh->code == NM_CUSTOMDRAW) {
      DWORD_PTR data;
      if (GetWindowSubclass(nh->hwndFrom, tooltip_proc, 1, &data))
        return tooltip_draw((NMTTCUSTOMDRAW *)lp);
    }
    if (nh->hwndFrom != g_re) break;
    if(nh->code==EN_SELCHANGE) refresh_status();
    if (nh->code == EN_LINK && !g_edit) {
      const ENLINK *e = (const ENLINK *)lp;
      if (e->msg == WM_LBUTTONUP) {
        CHARRANGE sel;
        SendMessageW(g_re, EM_EXGETSEL, 0, (LPARAM)&sel);
        if (sel.cpMin == sel.cpMax) on_link(e->chrg);
      }
      return 0;
    }
    if (nh->code == EN_DROPFILES) {
      const ENDROPFILES *df = (const ENDROPFILES *)lp;
      wchar_t p[PATHMAX];
      if (DragQueryFileW((HDROP)df->hDrop, 0, p, PATHMAX) && confirm_discard()) load_file(p);
      return 0;
    }
    break;
  }
  case WM_SETFOCUS: SetFocus(g_re); return 0;
  case WM_THEMECHANGED:
  case WM_SYSCOLORCHANGE: if (g_src) apply_theme(h); break;
  case WM_DWMCOLORIZATIONCOLORCHANGED:
    if (g_re && !highContrast) refresh_accent(system_accent());
    break;
  case WM_SETTINGCHANGE:
    if (g_re && (wp == SPI_SETMOUSEHOVERTIME || wp == SPI_SETMESSAGEDURATION || !wp)) {
      HWND bars[] = {g_mainBar, g_sideBar, g_formatBar};
      for (int i = 0; i < 3; i++)
        tooltip_delays((HWND)SendMessageW(bars[i], TB_GETTOOLTIPS, 0, 0));
    }
    if (g_re && (wp == SPI_SETNONCLIENTMETRICS || wp == SPI_SETICONMETRICS || !wp)) {
      ui_metrics();
      layout();
      RedrawWindow(h, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
    }
    if (g_src && (wp == SPI_SETHIGHCONTRAST || dark != is_dark())) apply_theme(h);
    else if (g_re && !highContrast) refresh_accent(system_accent());
    break;
  case WM_CLOSE:
    if (confirm_discard()) { save_position(h); DestroyWindow(h); }
    return 0;
  case WM_DESTROY: PostQuitMessage(0); return 0;
  case WM_NCDESTROY:
    clear_history();
    replace_font(&g_fUi, NULL);
    replace_font(&g_fBold, NULL);
    replace_font(&g_fItalic, NULL);
    replace_font(&g_fStrike, NULL);
    replace_font(&g_fIcon, NULL);
    replace_font(&g_fSymbol, NULL);
    replace_font(&g_fSmall, NULL);
    break;
  }
  return DefWindowProcW(h, msg, wp, lp);
}

static HACCEL create_shortcuts(void) {
  ACCEL acc[] = {
    { FVIRTKEY | FALT, VK_LEFT, ID_BACK },
    { FVIRTKEY | FALT, VK_RIGHT, ID_FORWARD },
    { FVIRTKEY | FCONTROL, 'F', ID_FIND },
    { FVIRTKEY | FCONTROL, 'O', ID_OPEN },
    { FVIRTKEY | FCONTROL, 'S', ID_SAVE },
  };
  return CreateAcceleratorTableW(acc, (int)ARRAYSIZE(acc));
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE hp, LPWSTR cmd, int show) {
  (void)hp; (void)cmd;
  load_theme_api();
  set_ui_language(GetUserDefaultUILanguage());
  DWORD cb=sizeof theme;
  if(RegGetValueW(HKEY_CURRENT_USER,placementKey,L"Theme",RRF_RT_REG_DWORD,NULL,&theme,&cb)!=ERROR_SUCCESS || theme>2) theme=0;
  dark=is_dark();
  g_inst = hi;
  INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_WIN95_CLASSES | ICC_LINK_CLASS };
  InitCommonControlsEx(&icc);
  if (!LoadLibraryW(L"Msftedit.dll")) { MessageBoxW(NULL, ui_text(L"Msftedit.dll not found.", L"Не удалось загрузить Msftedit.dll."), APP_NAME, MB_ICONERROR); return 1; }
  g_dpi = GetDpiForSystem();

  WNDCLASSEXW wc;
  memset(&wc, 0, sizeof wc);
  wc.cbSize = sizeof wc;
  wc.lpfnWndProc = wnd_proc;
  wc.hInstance = hi;
  LoadIconMetric(hi, MAKEINTRESOURCEW(IDI_MDREADER), LIM_LARGE, &wc.hIcon);
  LoadIconMetric(hi, MAKEINTRESOURCEW(IDI_MDREADER), LIM_SMALL, &wc.hIconSm);
  wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
  wc.lpszClassName = L"MDReaderWnd";
  RegisterClassExW(&wc);

  RECT wa;
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
  int ww = S(1470), wh = S(735);
  if (ww > wa.right - wa.left) ww = wa.right - wa.left;
  if (wh > wa.bottom - wa.top - S(20)) wh = wa.bottom - wa.top - S(20);
  HWND h = CreateWindowExW(WS_EX_ACCEPTFILES, wc.lpszClassName, APP_NAME, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                           CW_USEDEFAULT, CW_USEDEFAULT, ww, wh, NULL, NULL, hi, NULL);
  if (!h) return 1;
  if(darkControls){
    DwmSetWindowAttribute(h,20,&darkControls,sizeof darkControls);
    window_theme(g_re, L"DarkMode_Explorer");
  }
  layout();

  int argc = 0;
  LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  show_reader(h,show);
  UpdateWindow(h);
  /* with a file: opens formatted; without one: opens straight in edit mode */
  if (argc < 2 || !load_file(argv[1])) {
    g_src = wdup(L"", 0);
    enter_edit();
    update_title();
    SetFocus(NULL);   /* recreates the text caret */
    SetFocus(g_re);
  }
  LocalFree(argv);

  HACCEL ha = create_shortcuts();
  MSG m;
  while (GetMessageW(&m, NULL, 0, 0) > 0) {
    if (findDialog && IsDialogMessageW(findDialog, &m)) continue;
    if (m.message == WM_KEYDOWN && (m.wParam == VK_F6 ||
        (m.wParam == VK_TAB && m.hwnd != g_re))) {
      HWND cycle[] = {g_re, g_mainBar, g_edit ? g_formatBar : g_sideBar, g_sideBar};
      int count = g_edit ? 4 : 3;
      int step = GetKeyState(VK_SHIFT) < 0 ? count - 1 : 1;
      for (int i = 0; i < count; i++) {
        if (cycle[i] != m.hwnd) continue;
        HWND next = cycle[(i + step) % count];
        SetFocus(next);
        if (next != g_re) {
          int first = next == g_formatBar ? 1 : 0; /* Skip the divider before H1. */
          if (next == g_mainBar)
            while (first < 2 && !SendMessageW(next, TB_ISBUTTONENABLED, mainActions[first], 0)) first++;
          SendMessageW(next, TB_SETHOTITEM, first, 0);
        }
        break;
      }
      continue;
    }
    if (m.message == WM_KEYDOWN && m.wParam == VK_ESCAPE && m.hwnd != g_re) {
      SetFocus(g_re);
      continue;
    }
    if (!TranslateAcceleratorW(h, ha, &m)) {
      TranslateMessage(&m);
      DispatchMessageW(&m);
    }
  }
  DestroyAcceleratorTable(ha);
  if (ux.module) FreeLibrary(ux.module);
  return (int)m.wParam;
}
