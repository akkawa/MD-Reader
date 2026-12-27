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

static void switch_mode(void) {
  wchar_t label[16] = {0};
  GetWindowTextW(g_btnToggle, label, 16);
  const wchar_t *action = ui_ru ? (g_edit ? L"Просмотр" : L"Редактировать") : (g_edit ? L"View" : L"Edit");
  check("button action", 0, wcscmp(label, action), 0);
  SetFocus(g_btnToggle);
  SendMessageW(g_btnToggle, BM_CLICK, 0, 0);
  UpdateWindow(g_re);
}

static int screen_y(LONG cp) {
  POINT pt = {0, char_y(cp)};
  MapWindowPoints(g_re, g_wnd, &pt, 1);
  return pt.y;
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
  int y = screen_y(cp);
  check("scrolled to target", S(BAR_H) + 240, y, 20);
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
  GetWindowRect(g_btnSave, &save);
  GetWindowRect(themeBtn, &themeRect);
  GetWindowRect(aboutBtn, &about);
  check("About visible", 1, !!IsWindowVisible(aboutBtn), 0);
  check("About at minimum width", 1, save.right <= themeRect.left && themeRect.right <= about.left, 0);
  check("About is icon-sized", S(BTN_H), about.right - about.left, 0);
  SetWindowPos(g_wnd, NULL, 0, 0, window.right - window.left, window.bottom - window.top,
               SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOZORDER);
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
      check("theme mode", mode == 2, dark, 0);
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
  set_ui_language(MAKELANGID(LANG_FRENCH, SUBLANG_DEFAULT));
  check("English fallback", 0, ui_ru, 0);
  LANGID lang = GetUserDefaultUILanguage();
  if (argc > 1) lang = !strcmp(argv[1], "ru") ? 0x0419 : 0x0409;
  set_ui_language(lang);
  check("display language", PRIMARYLANGID(lang) == LANG_RUSSIAN, ui_ru, 0);
  init_test();
  check_label(g_btnOpen, ui_ru ? L"Открыть" : L"Open");
  check_label(g_btnSave, ui_ru ? L"Сохранить" : L"Save");
  check_label(themeBtn, ui_ru ? L"Тема" : L"Theme");
  check_label(aboutBtn, ui_ru ? L"О программе MD Reader" : L"About MD Reader");
  check_about_layout();
  check_label(g_tools[0], ui_ru ? L"Полужирный" : L"Bold");
  update_title();
  check_label(g_wnd, ui_ru ? L"Без имени — MD Reader" : L"Untitled — MD Reader");
  theme_test();
  exercise(50, 34);
  exercise(1000, 880);
  free(g_src);
  g_src = wdup(L"", 0);
  render_view(0);
  switch_mode();
  check("new empty document", 0, reading_place().sel.cpMin, 0);
  fmt_link();
  check("localized placeholder", ui_ru ? 5 : 4, reading_place().sel.cpMax - reading_place().sel.cpMin, 0);
  SetWindowTextW(g_re, L"");
  switch_mode();
  check("empty preview", 0, reading_place().sel.cpMin, 0);
  check("empty search", 0, find_next(L"word", FR_DOWN), 0);
  search_test();
  DestroyWindow(g_wnd); /* bypass WM_CLOSE: never save test window placement */
  printf("UI %04x, localization / theme / position / search failures: %d\n", lang, failures);
  return failures != 0;
}
