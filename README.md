# MD Reader — Notepad for Markdown

[Download MD Reader 1.1 for Windows x64](https://github.com/akkawa/MD-Reader/releases/download/v1.1.0.0/MDReader-1.1-win-x64.zip) · [What's new](CHANGELOG.md) · [Русский](README-ru.md)

Somewhere in 300 lines of notes for a photo walk, one word needs changing. The group is meeting at the **south** entrance to the park. The notes still say “north.”

MD Reader is a native Markdown reader and editor for Windows. Select “north” while reading and click **Edit**. The Markdown source opens with **the same word still selected**. Start typing.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/en/view-dark.png">
  <img src="docs/en/view-light.png" alt="MD Reader preview with the word “north” selected under A morning by the river, line 108.">
</picture>

**One click later.** Line 108 in the preview is line 215 in the source. Only “north” is selected. The Markdown asterisks stay outside the selection, so the new meeting point will still be bold.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/en/edit-dark.png">
  <img src="docs/en/edit-light.png" alt="MD Reader editor with the same word selected inside **north entrance** on line 215.">
</picture>

Click **View** and pick up where you left off. Switching modes also preserves a longer selection or a single caret position. Even if you scroll a few screens without clicking in the document, MD Reader keeps the passage you're reading in view.

## A minimalist UI in the spirit of Windows Notepad

MD Reader borrows a simple idea from minimalist web design: give the text the full width of the window. One slim toolbar stays visible while you read. A second row of formatting tools appears only when you edit.

The preview renders headings, quotes, tables, task lists and code blocks. Links can take you to a section or another Markdown file. In the editor, you can turn several lines into a checklist or insert a link without remembering which brackets come first.

MD Reader is written in C using Win32 and RichEdit. Windows supplies the text document icon and the Open, Save and Find dialogs. The small **ⓘ** on the right opens **About**, with the version number, a link to this repository and the [MIT license](LICENSE).

## Find a word, then edit it

Select “entrance” and press **Ctrl+F**. The Find dialog opens with the word filled in. Press **Enter** for the next match. If you spot the one you want in preview, press **Esc**, then click **Edit**. The match is still selected in the source.

- **Preview** searches the text you see. A link labelled “city map” won't turn up just because its hidden URL contains your search term.
- **Edit** searches the source, including URLs and Markdown syntax such as `**` or `[ ]`.
- Search wraps in either direction, with options for case and whole words. If the dialog covers a match, it moves out of the way. Close it and there's no search box taking up space.

## Language and appearance

**Language.** At startup, MD Reader checks the Windows display language. A Russian profile gets Russian controls, tooltips and status labels. All other profiles get English. Windows handles the language of its own dialogs.

**Theme.** The default, **Theme → System**, follows the Windows app theme at launch and while MD Reader is running. You can also choose **Light** or **Dark** independently of Windows. MD Reader remembers your choice, window size and position.

Here's the schedule further down the same document, shown in the other theme. Good thing someone checked the table before heading to the north entrance at 7:30.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/en/route-light.png">
  <img src="docs/en/route-dark.png" alt="The route in the other MD Reader theme, with a map link, a schedule showing the south entrance and a highlighted breakfast reminder.">
</picture>

## What the status bar counts

The line number belongs to the current view. **The character count always comes from the Markdown source.** That's why the first two screenshots show different line numbers but the same count. For example, `**test**` counts as eight characters, even though only four letters appear in preview. Spaces count, and each line break counts once, whether it's CRLF or LF.

The status bar also shows zoom level, line endings and file encoding.

## Run it

Extract the [Windows x64 ZIP](https://github.com/akkawa/MD-Reader/releases/download/v1.1.0.0/MDReader-1.1-win-x64.zip) and run `MDReader.exe`. No installation required. Drop a file into the window or press **Ctrl+O** to open it. **Ctrl+S** saves changes. Launching without a file opens a blank document.

To open `.md` files by double-clicking, move `MDReader.exe` to its permanent folder first, then choose it via **Open with**. Theme and window settings live under `HKCU\Software\MDReader`.

[Sample Markdown](example/example.md) · [Release history](https://github.com/akkawa/MD-Reader/releases)

---

Developed and maintained by [akkawa](https://github.com/akkawa) with assistance from OpenAI Codex. Original project by Luigi Ciccone. [MIT license](LICENSE).
