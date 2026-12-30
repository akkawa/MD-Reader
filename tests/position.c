/* Standalone Win32 regression test. Build as a console program instead of
   src/main.c with the same resources and libraries (omit -mwindows and -municode). */
#include "../src/main.c"

static int failures;

static void check(const char *name, int expected, int actual, int tolerance) {
  if (abs(actual - expected) > tolerance) {
    printf("FAIL %s: %d, expected %d (+/- %d)\n", name, actual, expected, tolerance);
    failures++;
  }
}

static void init_test(void) {
  g_inst = GetModuleHandleW(NULL);
  INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_WIN95_CLASSES };
  InitCommonControlsEx(&icc);
  LoadLibraryW(L"Msftedit.dll");
  WNDCLASSW wc = {0};
  wc.lpfnWndProc = wnd_proc;
  wc.hInstance = g_inst;
  wc.lpszClassName = L"MDReaderPositionTest";
  RegisterClassW(&wc);
  CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"Test",
                  WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, -15000, -15000, 820, 570,
                  NULL, NULL, g_inst, NULL);
  if (!g_re) exit(2);
  ShowWindow(g_wnd, SW_SHOWNOACTIVATE);
  layout();
}

static LONG find_text(const wchar_t *text) {
  FINDTEXTEXW f = {{0,-1}, text, {0}};
  LONG cp = (LONG)SendMessageW(g_re, EM_FINDTEXTEXW, FR_DOWN | FR_MATCHCASE, (LPARAM)&f);
  if (cp < 0) { printf("Missing %ls\n", text); exit(3); }
  return cp;
}

static void check_command(HWND bar, int id, const wchar_t *expected) {
  wchar_t label[128] = {0};
  TBBUTTONINFOW info = { .cbSize = sizeof info, .dwMask = TBIF_TEXT,
                         .pszText = label, .cchText = ARRAYSIZE(label) };
  check("command found", 1, SendMessageW(bar, TB_GETBUTTONINFOW, id, (LPARAM)&info) >= 0, 0);
  check("localized command", 0, wcscmp(label, expected), 0);
}

static void check_tooltips(void) {
  UINT hover = 400, seconds = 5;
  SystemParametersInfoW(SPI_GETMOUSEHOVERTIME, 0, &hover, 0);
  SystemParametersInfoW(SPI_GETMESSAGEDURATION, 0, &seconds, 0);
  HWND bars[] = {g_mainBar, g_sideBar, g_formatBar};
  for (int i = 0; i < 3; i++) {
    HWND tip = (HWND)SendMessageW(bars[i], TB_GETTOOLTIPS, 0, 0);
    DWORD_PTR data;
    check("native tooltip", 1, tip && GetWindowSubclass(tip, tooltip_proc, 1, &data), 0);
    check("initial hover", min(2ULL*hover, 32767), SendMessageW(tip, TTM_GETDELAYTIME, TTDT_INITIAL, 0), 0);
    check("adjacent hover", min(hover, 32767), SendMessageW(tip, TTM_GETDELAYTIME, TTDT_RESHOW, 0), 0);
    check("tooltip duration", min(1000ULL*seconds, 32767), SendMessageW(tip, TTM_GETDELAYTIME, TTDT_AUTOPOP, 0), 0);
  }
}

static RECT command_rect(HWND bar, int id) {
  RECT r = {0};
  check("command rect", 1, !!SendMessageW(bar, TB_GETRECT, id, (LPARAM)&r), 0);
  return r;
}

static void click_command(HWND bar, int id) {
  RECT r = command_rect(bar, id);
  LPARAM pt = MAKELPARAM((r.left + r.right)/2, (r.top + r.bottom)/2);
  SendMessageW(bar, WM_LBUTTONDOWN, MK_LBUTTON, pt);
  SendMessageW(bar, WM_LBUTTONUP, 0, pt);
}

static void switch_mode(void) {
  const wchar_t *action = ui_ru ? (g_edit ? L"Просмотр" : L"Редактировать") : (g_edit ? L"View" : L"Edit");
  check_command(g_mainBar, ID_TOGGLE, action);
  int before = g_edit;
  click_command(g_mainBar, ID_TOGGLE);
  check("toolbar switched mode", !before, g_edit, 0);
  UpdateWindow(g_re);
}

static int screen_y(LONG cp) {
  POINT pt = {0, char_y(cp)};
  MapWindowPoints(g_re, g_wnd, &pt, 1);
  return pt.y;
}

static void check_text_top(void) {
  RECT text = {0};
  SendMessageW(g_re, EM_GETRECT, 0, (LPARAM)&text);
  MapWindowPoints(g_re, g_wnd, (POINT *)&text, 2);
  check("text reaches toolbar", barHeight + (g_edit ? formatHeight : 0), text.top, 0);
}

static void exercise(int count, int line) {
  free(g_src);
  WBuf b = {0};
  for (int i = 0; i < count; i++) {
    wchar_t text[256];
    int n = swprintf(text, 256, L"## Chapter %d\n\n- **Line%04d** [site](https://test.com/%d) "
                     L"\u0422\u0435\u043a\u0441\u0442 `code` %d\n\n> Quote%d\n\n", i, i, i, i, i);
    wput(&b, text, n);
  }
  g_src = b.p;
  render_view(0);
  wchar_t word[48];
  swprintf(word, 48, L"Line%04d", line);
  LONG cp = find_text(word) + 3;
  LONG src = (LONG)(wcsstr(g_src, word) - g_src) + 3;
  for (int mode = 0; mode < 2; mode++) {
    SendMessageW(g_re, EM_SETSEL, 0, 0);
    SendMessageW(g_re, EM_SCROLLCARET, 0, 0);
    cmd_find();
    SetDlgItemTextW(findDialog, edt1, word);
    SendMessageW(findDialog, WM_COMMAND, IDOK, 0);
    ReadingPlace match = reading_place();
    RECT client;
    GetClientRect(g_re, &client);
    int top = char_y(match.sel.cpMin);
    check("distant match", (mode ? src : cp) - 3, match.sel.cpMin, 0);
    check("match scrolled into view", 1, top >= 0 && top < client.bottom, 0);
    SendMessageW(findDialog, WM_CLOSE, 0, 0);
    switch_mode();
  }
  SendMessageW(g_re, EM_SETSEL, 0, 0);
  SendMessageW(g_re, EM_SCROLLCARET, 0, 0);
  POINT scroll = {0, char_y(cp) - 240};
  SendMessageW(g_re, EM_SETSCROLLPOS, 0, (LPARAM)&scroll);
  check_text_top();
  int y = screen_y(cp);
  check("scrolled to target", barHeight + 240, y, 20);
  for (int i = 0; i < 5; i++) {
    switch_mode();
    check("scroll without clicking", y, screen_y(src), 60);
    switch_mode();
    check("no drift", y, screen_y(cp), 3);
  }
  SendMessageW(g_re, EM_SETSEL, cp, cp);
  switch_mode();
  check("editor caret", src, reading_place().sel.cpMin, 0);
  check("editor position", y, screen_y(src), 20);
  SendMessageW(g_re, EM_SETSEL, src - 3, src + 5);
  switch_mode();
  check("selection start", cp - 3, reading_place().sel.cpMin, 0);
  check("selection end", cp + 5, reading_place().sel.cpMax, 0);
  check("preview position", y, screen_y(cp), 25);
  switch_mode();
  SendMessageW(g_re, EM_REPLACESEL, TRUE, (LPARAM)L"NewWord");
  y = screen_y(src);
  switch_mode();
  cp = find_text(L"NewWord") + 7;
  check("edited text", cp, reading_place().sel.cpMin, 0);
  check("edited position", y, screen_y(cp), 25);
  switch_mode();
  check("edited caret", src + 4, reading_place().sel.cpMin, 0);
  SendMessageW(g_re, EM_SETSEL, src - 4, src - 4); /* inside ** */
  switch_mode();
  switch_mode();
  check("hidden syntax", src - 4, reading_place().sel.cpMin, 0);

  /* Move elsewhere in edit mode while the previous caret is off screen. */
  swprintf(word, 48, L"Line%04d", line / 2);
  src = find_text(word) + 3;
  SendMessageW(g_re, EM_GETSCROLLPOS, 0, (LPARAM)&scroll);
  scroll.y += char_y(src) - 190;
  SendMessageW(g_re, EM_SETSCROLLPOS, 0, (LPARAM)&scroll);
  y = screen_y(src);
  switch_mode();
  check("scroll from editor", y, screen_y(find_text(word) + 3), 65);
  switch_mode();
  check("return to editor", y, screen_y(src), 3);
}

/* Exercise RichEdit's EN_LINK path without opening an external application. */
static void anchor_test(void) {
  free(g_src);
  g_src = _wcsdup(L"[Jump](#target)\n\n## Target\n\nText");
  g_dirty = 0;
  render_view(0);
  LONG link = find_text(L"Jump"), target = find_text(L"Target");
  POINTL pt = {0};
  SendMessageW(g_re, EM_POSFROMCHAR, (WPARAM)&pt, link + 1);
  LPARAM xy = MAKELPARAM(pt.x + 1, pt.y + S(6));
  SendMessageW(g_re, WM_MOUSEMOVE, 0, xy);
  SendMessageW(g_re, WM_LBUTTONDOWN, MK_LBUTTON, xy);
  SendMessageW(g_re, WM_LBUTTONUP, 0, xy);
  check("internal link jumps to heading", target, reading_place().sel.cpMin, 0);
}

static void search_test(void) {
  const wchar_t *word = L"\u0422\u0435\u043a\u0441\u0442";
  const wchar_t *lower = L"\u0442\u0435\u043a\u0441\u0442";
  free(g_src);
  g_src = _wcsdup(L"# Title\n\n**\u0422\u0435\u043a\u0441\u0442** [label](https://hidden.test)\n\n"
                  L"\u0422\u0435\u043a\u0441\u0442\n\nLast");
  g_dirty = 0;
  render_view(0);
  check("no URL in preview", 0, find_next(L"hidden.test", FR_DOWN), 0);
  check("phrase across link", 1, find_next(L"\u0422\u0435\u043a\u0441\u0442 label", FR_DOWN), 0);
  check("case sensitive", 0, find_next(lower, FR_DOWN | FR_MATCHCASE), 0);
  check("whole word", 0, find_next(L"lab", FR_DOWN | FR_WHOLEWORD), 0);
  HACCEL keys = create_shortcuts();
  for (int mode = 0; mode < 2; mode++) {
    LONG first = find_text(word);
    SendMessageW(g_re, EM_SETSEL, first, first + 5);
    /* Simulate Ctrl+F on this thread only, without sending system keystrokes. */
    BYTE saved[256], state[256] = {0};
    GetKeyboardState(saved);
    state[VK_CONTROL] = 0x80;
    SetKeyboardState(state);
    MSG key = {0};
    key.hwnd = g_re; key.message = WM_KEYDOWN; key.wParam = 'F';
    int handled = TranslateAcceleratorW(g_wnd, keys, &key);
    SetKeyboardState(saved);
    check("Ctrl+F", 1, handled && findDialog, 0);
    if (!findDialog) break;
    wchar_t buf[64] = {0};
    GetDlgItemTextW(findDialog, edt1, buf, ARRAYSIZE(buf));
    check("prefill", 0, wcscmp(buf, word), 0);
    SetDlgItemTextW(findDialog, edt1, lower);
    key.hwnd = GetDlgItem(findDialog, edt1);
    key.wParam = VK_RETURN;
    IsDialogMessageW(findDialog, &key);
    LONG second = reading_place().sel.cpMin;
    check("Enter advances", 1, second > first, 0);
    IsDialogMessageW(findDialog, &key);
    check("wrap", first, reading_place().sel.cpMin, 0);
    key.wParam = VK_ESCAPE;
    IsDialogMessageW(findDialog, &key);
    check("Esc", 1, findDialog == NULL, 0);
    check("reverse search", 1, find_next(lower, 0), 0);
    check("reverse wrap", second, reading_place().sel.cpMin, 0);
    check("find preserves document", 0, g_dirty, 0);
    if (!mode) {
      switch_mode();
      check("search selection after toggle", 5, reading_place().sel.cpMax - reading_place().sel.cpMin, 0);
      check("URL in source", 1, find_next(L"hidden.test", FR_DOWN), 0);
    }
  }
  DestroyAcceleratorTable(keys);
}

static void check_label(HWND control, const wchar_t *expected) {
  wchar_t text[128] = {0};
  GetWindowTextW(control, text, ARRAYSIZE(text));
  check("localized label", 0, wcscmp(text, expected), 0);
}

static void check_about_layout(void) {
  wchar_t *license = license_text();
  check("embedded MIT notice", 1, license && wcsstr(license, L"Copyright (c) 2026 Luigi Ciccone") &&
        wcsstr(license, L"Permission is hereby granted") && wcsstr(license, L"USE OR OTHER DEALINGS"), 0);
  free(license);
  RECT window, save, themeRect, about;
  GetWindowRect(g_wnd, &window);
  SetWindowPos(g_wnd, NULL, 0, 0, S(600), S(420), SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOZORDER);
  save = command_rect(g_mainBar, ID_SAVE);
  themeRect = command_rect(g_sideBar, ID_THEME);
  about = command_rect(g_sideBar, ID_ABOUT);
  MapWindowPoints(g_mainBar, g_wnd, (POINT *)&save, 2);
  MapWindowPoints(g_sideBar, g_wnd, (POINT *)&themeRect, 2);
  MapWindowPoints(g_sideBar, g_wnd, (POINT *)&about, 2);
  check("About visible", 1, !!IsWindowVisible(g_sideBar), 0);
  check("About at minimum width", 1, save.right <= themeRect.left && themeRect.right <= about.left, 0);
  check("About is icon-sized", buttonHeight, about.right - about.left, 0);
  SetWindowPos(g_wnd, NULL, 0, 0, window.right - window.left, window.bottom - window.top,
               SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOZORDER);
}

/* Send the real window procedure a sequence of monitor transitions. This
   checks our own layout without changing the user's display settings. */
static void dpi_layout_test(void) {
  RECT original;
  GetWindowRect(g_wnd, &original);
  int initial = g_dpi;
  int dpis[] = {96, 120, 144, 168, 192, 240, 288, 96, initial};
  check("per-monitor v2", 1, !!AreDpiAwarenessContextsEqual(
          GetWindowDpiAwarenessContext(g_wnd), DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2), 0);
  free(g_src);
  g_src = _wcsdup(L"An **example** paragraph.");
  render_view(0);
  for (int edit = 0; edit < 2; edit++) {
    LONG cp = find_text(L"example");
    SendMessageW(g_re, EM_SETSEL, cp, cp + 7);
    if (edit) {
      SendMessageW(g_re, EM_REPLACESEL, TRUE, (LPARAM)L"updated");
      SendMessageW(g_re, EM_SETSEL, cp, cp + 7);
    }
    for (int i = 0; i < (int)ARRAYSIZE(dpis); i++) {
      int dpi = dpis[i];
      RECT bounds = original;
      bounds.right = bounds.left + MulDiv(600, dpi, 96);
      bounds.bottom = bounds.top + MulDiv(420, dpi, 96);
      SendMessageW(g_wnd, WM_DPICHANGED, MAKELONG(dpi, dpi), (LPARAM)&bounds);
      check("DPI", dpi, g_dpi, 0);
      check_text_top();
      RECT work = {-1920, -100, 0, 980};
      POINT pt = tooltip_origin((POINT){-960, 400}, work, S(100), S(31));
      check("tip centered", -960, pt.x + S(100)/2, 0);
      check("tip above pointer", 400-S(20), pt.y + S(31), 0);
      pt = tooltip_origin((POINT){-1919, -99}, work, S(100), S(31));
      check("tip near left edge", work.left, pt.x, 0);
      check("tip below pointer at top", -99+S(20), pt.y, 0);
      pt = tooltip_origin((POINT){-1, 979}, work, S(100), S(31));
      check("tip near right edge", work.right, pt.x + S(100), 0);
      NONCLIENTMETRICSW metrics = { .cbSize = sizeof metrics };
      LOGFONTW lf = {0};
      check("read system fonts", 1, !!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS,
            sizeof metrics, &metrics, 0, dpi), 0);
      GetObjectW(g_fUi, sizeof lf, &lf);
      check("system UI font size", metrics.lfMessageFont.lfHeight, lf.lfHeight, 0);
      GetObjectW(g_fSmall, sizeof lf, &lf);
      check("status font size", metrics.lfStatusFont.lfHeight, lf.lfHeight, 0);
      ReadingPlace p = reading_place();
      check("DPI selection start", cp, p.sel.cpMin, 0);
      check("DPI selection end", cp + 7, p.sel.cpMax, 0);
      check("DPI dirty state", edit, g_dirty, 0);
      check("formatting row", edit, !!IsWindowVisible(g_formatBar), 0);
      RECT left, right;
      GetWindowRect(g_mainBar, &left);
      GetWindowRect(g_sideBar, &right);
      check("no command overlap", 1, left.right <= right.left, 0);
      check("status parts", 4, (int)SendMessageW(g_status, SB_GETPARTS, 0, 0), 0);
      update_status();
      check("status encoding", 0, wcscmp(statusText[3], L"UTF-8"), 0);
      if (edit) {
        RECT client;
        GetClientRect(g_formatBar, &client);
        int last = 0;
        for (int k = 0; k < NTOOLS; k++) {
          RECT r = command_rect(g_formatBar, TOOLS[k].id);
          check("format tool inside bar", 1, r.left >= last && r.right <= client.right &&
                r.top >= 0 && r.bottom <= client.bottom && r.bottom - r.top >= S(24) &&
                r.right - r.left >= S(29), 0);
          POINT center = {(r.left + r.right)/2, (r.top + r.bottom)/2};
          int hit = (int)SendMessageW(g_formatBar, TB_HITTEST, 0, (LPARAM)&center);
          check("format tool hit test", k + TOOLS[k].group, hit, 0);
          last = r.right;
        }
      }
    }
    if (edit) {
      check("DPI preserves undo", 1, !!SendMessageW(g_re, EM_CANUNDO, 0, 0), 0);
      check("DPI preserves edit", cp, find_text(L"updated"), 0);
      SetWindowTextW(g_re, L"**mark**");
      SendMessageW(g_re, EM_SETSEL, 0, -1);
      click_command(g_formatBar, ID_F_CLEAR);
      check_label(g_re, L"mark");
      click_command(g_formatBar, ID_F_CODEBLOCK);
      check("code fence", 0, find_text(L"\x60\x60\x60"), 0);
    }
    switch_mode();
  }
  g_dirty = 0;
  SetWindowPos(g_wnd, NULL, 0, 0, original.right - original.left, original.bottom - original.top,
               SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOZORDER);
}

/* Supply colors locally; never write the user's personalization settings. */
static void accent_test(void) {
  const COLORREF red = RGB(209,52,56), blue = RGB(0,120,212);
  COLORREF samples[] = {red, blue, RGB(255,255,0), RGB(255,255,255), RGB(0,0,0)};
  free(g_src);
  g_src = _wcsdup(L"Text [example](https://example.org)");
  for (int mode = 0; mode < 2; mode++) {
    dark = mode;
    set_palette(red, FALSE);
    COLORREF page = colors.page, bar = colors.bar;
    COLORREF hover = colors.hover, pressed = colors.pressed;
    if (mode && bar == RGB(25,25,25) && colors.label == RGB(255,255,255))
      check("Explorer dark hover", RGB(39,39,39), hover, 0);
    for (int i = 0; i < (int)ARRAYSIZE(samples); i++) {
      set_palette(samples[i], FALSE);
      double link = luminance(colors.rtf[1]) + 0.05;
      double header = luminance(colors.rtf[6]) + 0.05;
      check("link contrast", 1, mode ? link/header >= 4.5 : header/link >= 4.5, 0);
      check("neutral bar", bar, colors.bar, 0);
      check("accent-independent hover", hover, colors.hover, 0);
      check("accent-independent press", pressed, colors.pressed, 0);
      check("neutral document", page, colors.page, 0);
      check("distinct press", 1, colors.hover != colors.pressed && colors.hover != bar, 0);
    }
    set_palette(red, TRUE);
    refresh_accent(blue);
    check("high contrast link", GetSysColor(COLOR_HOTLIGHT), colors.rtf[1], 0);
    check("high contrast hover", colors.bar, colors.hover, 0);
  }
  set_palette(red, FALSE);
  render_view(0);
  SendMessageW(g_re, EM_SETSEL, 0, 4);
  refresh_accent(blue);
  check("blue link", 1, GetBValue(colors.rtf[1]) > GetRValue(colors.rtf[1]), 0);
  check("preview selection after accent", 4, reading_place().sel.cpMax, 0);
  check("preview link intact", 1, find_text(L"example") > 0, 0);
  switch_mode();
  SendMessageW(g_re, EM_SETSEL, 0, 4);
  SendMessageW(g_re, EM_REPLACESEL, TRUE, (LPARAM)L"Test");
  refresh_accent(red);
  check("accent during edit", red, colors.accent, 0);
  check("accent keeps dirty flag", 1, g_dirty, 0);
  check("accent keeps edit caret", 4, reading_place().sel.cpMin, 0);
  check("accent keeps undo", 1, !!SendMessageW(g_re, EM_UNDO, 0, 0), 0);
  check("undo restores text", 0, find_text(L"Text"), 0);
  SendMessageW(g_wnd, WM_DWMCOLORIZATIONCOLORCHANGED, 0, 0);
  check("DWM refresh", system_accent(), colors.accent, 0);
  refresh_accent(red);
  SendMessageW(g_wnd, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet");
  check("settings refresh", system_accent(), colors.accent, 0);
  switch_mode();
  g_dirty = 0;
  theme = 0;
  apply_theme(g_wnd);
}

/* Exercise the actual theme handler without writing the user's preferences. */
static void theme_test(void) {
  g_src = _wcsdup(L"An **example** paragraph.");
  render_view(0);
  for (int edit = 0; edit < 2; edit++) {
    LONG cp = find_text(L"example");
    SendMessageW(g_re, EM_SETSEL, cp, cp + 7);
    for (DWORD mode = 1; mode <= 2; mode++) {
      theme = mode;
      apply_theme(g_wnd);
      check_tooltips();
      check("theme mode", mode == 2, dark, 0);
      if (darkControls) {
        check("command bar below page brightness", 1,
              GetGValue(colors.bar) <= GetGValue(colors.page), 0);
        check("hover distinct from normal", 1, colors.hover != colors.bar, 0);
        if (!ux.module) {
          check("fallback toolbar", blend(GetSysColor(COLOR_WINDOWTEXT), RGB(56,56,56), 45), colors.bar, 0);
          check("fallback document", RGB(33,33,33), colors.page, 0);
          check("fallback label", RGB(255,255,255), colors.label, 0);
          check("fallback text", colors.label, colors.ink, 0);
          check("fallback hover", blend(colors.bar, colors.label, 6), colors.hover, 0);
          check("fallback pressed", blend(colors.bar, colors.label, 10), colors.pressed, 0);
        }
      }
      check("palette contrast", 1, colors.page != colors.ink, 0);
      check("preview and editor text color", colors.ink, colors.rtf[0], 0);
      ReadingPlace p = reading_place();
      check("theme preserves selection start", cp, p.sel.cpMin, 0);
      check("theme preserves selection end", cp + 7, p.sel.cpMax, 0);
      check("theme preserves clean state", 0, g_dirty, 0);
    }
    switch_mode();
  }
  theme = 0;
  apply_theme(g_wnd);
  check("system theme", is_dark(), dark, 0);
}

int main(int argc, char **argv) {
  /* Pass "no-ux" after the language to exercise startup without visual styles. */
  if (argc < 3 || strcmp(argv[2], "no-ux")) load_theme_api();
  set_ui_language(MAKELANGID(LANG_FRENCH, SUBLANG_DEFAULT));
  check("English fallback", 0, ui_ru, 0);
  LANGID lang = GetUserDefaultUILanguage();
  if (argc > 1) lang = !strcmp(argv[1], "ru") ? 0x0419 : 0x0409;
  set_ui_language(lang);
  check("display language", PRIMARYLANGID(lang) == LANG_RUSSIAN, ui_ru, 0);
  init_test();
  check_tooltips();
  SendMessageW((HWND)SendMessageW(g_mainBar, TB_GETTOOLTIPS, 0, 0), TTM_SETDELAYTIME, TTDT_INITIAL, 42);
  SendMessageW(g_wnd, WM_SETTINGCHANGE, SPI_SETMOUSEHOVERTIME, 0);
  check_tooltips();
  check_command(g_mainBar, ID_OPEN, ui_ru ? L"Открыть" : L"Open");
  check_command(g_mainBar, ID_SAVE, ui_ru ? L"Сохранить" : L"Save");
  check_command(g_sideBar, ID_THEME, ui_ru ? L"Тема" : L"Theme");
  check_command(g_sideBar, ID_ABOUT, ui_ru ? L"О программе MD Reader" : L"About MD Reader");
  check_about_layout();
  check_command(g_formatBar, ID_F_BOLD, ui_ru ? L"Полужирный" : L"Bold");
  update_title();
  check_label(g_wnd, ui_ru ? L"Без имени — MD Reader" : L"Untitled — MD Reader");
  theme_test();
  accent_test();
  dpi_layout_test();
  exercise(50, 34);
  exercise(1000, 880);
  free(g_src);
  g_src = wdup(L"", 0);
  render_view(0);
  switch_mode();
  check("new empty document", 0, reading_place().sel.cpMin, 0);
  fmt_link();
  check("localized placeholder", ui_ru ? 5 : 4, reading_place().sel.cpMax - reading_place().sel.cpMin, 0);
  SetWindowTextW(g_re, L"First\rSecond");
  int length;
  wchar_t *format = re_text(&length), *source = editor_text();
  check("formatting keeps RichEdit offsets", 12, length, 0);
  check("formatting uses CR", 0, wcscmp(format, L"First\rSecond"), 0);
  check("source uses LF", 0, wcscmp(source, L"First\nSecond"), 0);
  free(format);
  free(source);
  SetWindowTextW(g_re, L"");
  switch_mode();
  check("empty preview", 0, reading_place().sel.cpMin, 0);
  check("empty search", 0, find_next(L"word", FR_DOWN), 0);
  anchor_test();
  search_test();
  DestroyWindow(g_wnd); /* bypass WM_CLOSE: never save test window placement */
  if (ux.module) FreeLibrary(ux.module);
  printf("UI %04x, localization / theme / position / search failures: %d\n", lang, failures);
  return failures != 0;
}
