<img src="docs/icon.png" width="128" alt="MD Reader logo">

# MD Reader

**Notepad for Markdown**

Read and edit Markdown on Windows. Switch between the formatted page and the source without losing your place or your selection.

A minimalist interface with just the essentials.

[![MD Reader 1.2](https://img.shields.io/badge/release-1.2-057093)](https://github.com/akkawa/MD-Reader/releases/tag/v1.2.0.0)
![Windows x64](https://img.shields.io/badge/Windows-x64-0078D4)
![Language: C](https://img.shields.io/badge/language-C-475569?logo=c&logoColor=white)
![UI: Win32 + RichEdit](https://img.shields.io/badge/UI-Win32_%2B_RichEdit-057093)
![Portable: single EXE](https://img.shields.io/badge/portable-single_EXE-475569)
[![ZIP 118 KiB](https://img.shields.io/badge/ZIP-118_KiB-237D51)](https://github.com/akkawa/MD-Reader/releases/download/v1.2.0.0/MDReader-1.2-win-x64.zip)
[![MIT](https://img.shields.io/badge/license-MIT-475569)](LICENSE)

**[Download for Windows x64](https://github.com/akkawa/MD-Reader/releases/download/v1.2.0.0/MDReader-1.2-win-x64.zip)** · [What’s new](CHANGELOG.md) · [Русский](README-ru.md)

## From reading to editing

Somewhere in 300 lines of notes for a photo walk, one word needs changing. The group is meeting at the **south** entrance to the park. The notes still say “north.”

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/en/view-dark.png">
  <img src="docs/en/view-light.png" alt="MD Reader preview with the word “north” selected under A morning by the river, line 108.">
</picture>

Select “north” and click **Edit**. Line 108 in the preview is line 215 in the source. Only “north” is selected, so you can type “south” without touching the Markdown that makes it bold.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/en/edit-dark.png">
  <img src="docs/en/edit-light.png" alt="MD Reader editor with the same word selected inside **north entrance** on line 215.">
</picture>

Click **View** to return to the same passage. MD Reader also keeps your place if you just scroll without clicking.

## Features

- **Preview** headings, quotes, tables, task lists and code blocks. Follow links to sections or other Markdown files.
- **Edit** with a formatting toolbar that appears only when you need it. Turn several lines into a checklist or insert a link.
- **Find** visible text in preview, or search the source for URLs and Markdown syntax. Select a word before pressing **Ctrl+F** to fill in the search field.
- **Appearance** follows Windows by default. Choose a light or dark theme independently. The interface uses Russian when the Windows display language is Russian, and English otherwise.

<details>
<summary>See the route in the other theme</summary>

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/en/route-light.png">
  <img src="docs/en/route-dark.png" alt="The route in the other MD Reader theme, with a map link, a schedule showing the south entrance and a highlighted breakfast reminder.">
</picture>

</details>

## Getting started

Extract the ZIP and run `MDReader.exe`. No installation required. Drop a file into the window or try the [sample document](example/example.md).

To open `.md` files by double-clicking, move the executable to its permanent folder first, then select it via **Open with**. Window and theme settings are stored in `HKCU\Software\MDReader`.

| Shortcut | Action |
| --- | --- |
| Ctrl+O | Open a file |
| Ctrl+S | Save changes |
| Ctrl+V | Paste plain text in the editor |
| Ctrl+F | Find text |
| F6 / Shift+F6 | Move between the document and toolbars |
| Enter | Find the next match in the Find dialog |
| Esc | Close the Find dialog |
| Ctrl+mouse wheel | Zoom in or out |

The status bar shows the line number in the current view, zoom, line endings and encoding. The character count always uses the source: `**test**` counts as eight characters in both modes.

## Build from source

MD Reader is written in C using Win32 and RichEdit. Use 64-bit [MinGW-w64](https://www.mingw-w64.org/downloads/) with `gcc` and `windres` on your `PATH`. In Command Prompt, run this from the repository root:

```bat
build.bat
```

The script creates `MDReader.exe` in the repository root.

[Release history](https://github.com/akkawa/MD-Reader/releases) · [Feedback](https://github.com/akkawa/MD-Reader/issues)

---

Developed and maintained by [akkawa](https://github.com/akkawa) with assistance from OpenAI Codex. Based on [Markdown Reader](https://github.com/luigicpereira/markdown-reader) by Luigi Ciccone. [MIT license](LICENSE).
