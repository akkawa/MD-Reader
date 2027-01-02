![MD Reader — Read The Fucking Markdown. RTFM spelled out in green squares on a GitHub contribution graph.](docs/rtfm.png)

**[↓ Download MD Reader 1.3 for Windows x64](https://github.com/akkawa/MD-Reader/releases/download/v1.3.0.0/MDReader-1.3-win-x64.zip)** · 122 KiB ZIP · [What’s new](CHANGELOG.md) · [Russian](README-ru.md)

**MD Reader** is a Markdown notepad for Windows. Spot a typo while reading? Select the word and switch to the editor. It’s already selected in the source.

Unzip and run `MDReader.exe`. No installation needed. Yes, you found the EXE on GitHub on your first try.

## Monday, 9:41 AM

You’re writing the [incident report](docs/en/incident.md). Pretty obvious who did it.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/en/view-dark.png">
  <img src="docs/en/view-light.png" alt="Preview of “Who took a dump on main?” with “the intern” selected. One task left: delete the message before anyone sees it.">
</picture>

**9:42 AM.** A quick `git blame` suggests a minor correction.

```diff
- … **the intern** disabled the tests.
+ … **I** disabled the tests.
```

Click **Edit**. Only “the intern” is selected, right between the asterisks.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/en/edit-dark.png">
  <img src="docs/en/edit-light.png" alt="The Markdown source with “the intern” still selected between the double asterisks. The formatting toolbar is now visible.">
</picture>

Type “I” and click **View**. The confession is still in bold.

<details>
<summary><strong>9:43 AM. Did you delete the message in time?</strong></summary>

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/en/chat-light.png">
  <img src="docs/en/chat-dark.png" alt="Team chat. Me: “Which asshole disabled the tests?” Message deleted. Me: “You didn't screenshot that, did you?” Intern: “It's already in the README.” Seen by 38 of 38.">
</picture>

</details>

## What if I just want to read?

Drop a `.md` file into the window or press **Ctrl+O**. Here’s a [sample with all the formatting options](example/example.md).

- **Read** headings, quotes, tables, task lists and code blocks. Follow links to sections or other Markdown files, then click **Back** to return to where you left off.
- **Edit** with a formatting toolbar that stays out of sight while you read. Switching modes keeps your selection and cursor position. Even if you just scroll without clicking, you’ll come back to the same passage.
- **Find** a word by selecting it and pressing **Ctrl+F**. Preview searches visible text. The editor also searches Markdown syntax and link destinations.
- **Appearance** follows Windows by default. You can also pick light or dark mode yourself. The interface is in Russian if your Windows display language is Russian, and English otherwise.

<details>
<summary><strong>Keyboard shortcuts and status bar</strong></summary>

| Shortcut | Action |
| --- | --- |
| Ctrl+O | Open a file |
| Ctrl+S | Save changes |
| Ctrl+V | Paste plain text in the editor |
| Ctrl+F | Find text |
| Alt+← / Alt+→ | Go back or forward through links in preview |
| Enter | Find the next match in the Find dialog |
| Esc | Close the Find dialog |
| F6 / Shift+F6 | Move between the document and toolbars |
| Ctrl+mouse wheel | Zoom in or out |

The status bar shows the line number in the current view, zoom, line endings and encoding. Characters are always counted in the source: `**test**` counts as eight.

</details>

<details>
<summary><strong>Default app for .md files and saved settings</strong></summary>

Move `MDReader.exe` to its permanent folder. Right-click a `.md` file, choose **Open with** and set MD Reader as the default app.

Window and theme settings live in `HKCU\Software\MDReader`.

</details>

<details>
<summary><strong>Build from source · C, Win32, RichEdit</strong></summary>

Use 64-bit [MinGW-w64](https://www.mingw-w64.org/downloads/) with `gcc` and `windres` on your `PATH`. In Command Prompt, run this from the repository root:

```bat
build.bat
```

The script creates `MDReader.exe` in the repository root.

</details>

---

[All releases](https://github.com/akkawa/MD-Reader/releases) · [Report a bug](https://github.com/akkawa/MD-Reader/issues) · [MIT license](LICENSE)

Developed and maintained by [akkawa](https://github.com/akkawa) with assistance from OpenAI Codex. Based on [Markdown Reader](https://github.com/luigicpereira/markdown-reader) by Luigi Ciccone.

<!-- You read the README source too? Fine. Friday at 5:59 PM, we were down by the river together. Stick to the story. -->
