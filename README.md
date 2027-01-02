![MD Reader — Read The Fucking Markdown. RTFM spelled out in green squares on a GitHub contribution graph.](docs/rtfm.png)

**[↓ Download MD Reader 1.3 for Windows x64](https://github.com/akkawa/MD-Reader/releases/download/v1.3.0.0/MDReader-1.3-win-x64.zip)** · 122 KiB ZIP · [What’s new](CHANGELOG.md) · [Russian](README-ru.md)

I wanted Notepad for Markdown. So I wrote one.

You’re reading a setup guide in Markdown, spot some bullshit that needs fixing, select the word and switch to the editor. It’s already selected in the source. Fix it and get back to reading.

Unzip and run `MDReader.exe`. Nothing to install.

Yes, you just found the EXE on GitHub on your first try. Go buy a lottery ticket.

## Monday, 9:41 AM

Something broke over the weekend.

I went to check why the tests hadn’t caught it. Turns out someone had disabled the entire test suite. On Friday. At 5:59 PM.

Yeah, I know exactly who did that.

Started writing the [incident report](docs/en/incident.md).

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/en/view-dark.png">
  <img src="docs/en/view-light.png" alt="Report: “Who took a dump on main?” At 5:59 PM on Friday, the intern disabled the tests. “All green. I’m out. Have a good weekend, everyone!” The words “the intern” are selected. One task left: delete the message before anyone sees it.">
</picture>

**9:42 AM.** Ran `git blame`.

F#ck.

```diff
- At 5:59 PM on Friday, **the intern** disabled the tests.
+ At 5:59 PM on Friday, **I** disabled the tests.
```

Somehow I managed to spell “I” with nine letters and a space.

Anyway, since you’re here, let me show you how the editor works.

I select “the intern” and click **Edit**. The exact same words are already selected in the Markdown source, right between the asterisks.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/en/edit-dark.png">
  <img src="docs/en/edit-light.png" alt="The Markdown source with “the intern” still selected between the double asterisks. The formatting toolbar is now visible.">
</picture>

I type “I” and click **View**.

The asshole responsible is still in bold.

<details>
<summary><strong>9:43 AM. Did I delete the message in time?</strong></summary>

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/en/chat-dark.png">
  <img src="docs/en/chat-light.png" alt="Team chat. Me: “Which asshole disabled the tests on Friday?” Message deleted. Me: “You didn’t screenshot that, did you?” Intern: “What do you think you’re looking at?” Seen by 38 of 38. Action items: Re-enable the tests. Apologize to the intern. Run git blame before opening my mouth next time.">
</picture>

</details>

## Can I just read some damn Markdown?

Sure. That’s actually why I wrote this thing.

Drop a `.md` file into the window or hit **Ctrl+O**. Here’s a [sample document](example/example.md) to mess around with.

- **Reading.** Headings, quotes, tables, images, task lists and code blocks. Follow a link to another document, hit **Back** and you’re right where you left off.
- **Editing.** The formatting buttons stay out of your way until you need them. Switching modes keeps your selection, cursor position and scroll position.
- **Search.** Select a word and hit **Ctrl+F**. It’s already in the search box. In the editor, you can search the Markdown syntax and link destinations too.
- **Appearance.** Light, dark or whatever Windows is using. If your Windows display language is Russian, the interface is Russian. Otherwise, it’s English.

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

<!--
You’re reading the README source too?
Good. I need an alibi.
Friday, 5:59 PM. You and I were out fishing.
We clear?
-->
