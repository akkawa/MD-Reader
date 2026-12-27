# MD Reader — Notepad for Markdown

[Русский](README-ru.md) · [What's new](CHANGELOG.md)

Markdown reader and editor for Windows. Open a `.md` file to see the formatted text. Click **Edit** to edit the source and **View** to return to the preview. Both modes show the source character count.

MD Reader uses the Windows display language at startup. The app uses Russian for Russian Windows profiles and English otherwise. Windows controls the language of system dialogs.

## Quick start

1. Download [MDReader-1.1-win-x64.zip](https://github.com/akkawa/MD-Reader/releases/download/v1.1.0.0/MDReader-1.1-win-x64.zip) for 64-bit Windows.
2. Unzip it and run **MDReader.exe**. No installation required.
3. Drag a file into the window or press **Ctrl+O**. If you open the app without a file, it starts with a blank document.
4. To open Markdown files by double-clicking, move the app to its permanent folder. Right-click a `.md` file and use **Open with** to set **MDReader.exe** as the default.

## Editing and display

- Switch between preview and editing without losing your place, cursor, or selection.
- Press **Ctrl+F** in either mode to search. Selected text fills the search box. Press **Enter** for the next match or **Esc** to close the dialog.
- Use **Theme** on the right to follow your system settings or choose light or dark mode.
- The editing toolbar lets you add headings, lists, links, block quotes, and code blocks.
- The status bar shows the current line, character count, zoom level, line endings, and encoding.
- The count includes spaces and Markdown syntax. For example, `**test**` has 8 characters. Each line break counts as one character (CRLF or LF). A single emoji can contain multiple Unicode code points.
- MD Reader saves the theme and window position in the Windows registry under `HKCU\Software\MDReader`.

## License

MIT. Original project by Luigi Ciccone. This fork was developed with OpenAI Codex.
