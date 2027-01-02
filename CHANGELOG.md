# Changelog

## MD Reader 1.3 (v1.3.0.0)

- **Back** and **Forward** return you to your reading position after you follow a link to another section or Markdown file. Use the toolbar arrows, **Alt+←** and **Alt+→**, or the side buttons on your mouse.
- Right-click in preview to **Copy** or **Select All**. The editor also offers **Undo**, **Cut**, **Paste** and **Delete**.
- Formatting buttons now sit next to **Save**. Switching to the editor no longer adds a second toolbar row. The buttons show their effects, including bold, italic and strikethrough.
- The highlighter now uses black text on bright yellow in both themes. In high contrast mode, it uses Windows system colors.
- Local images now respect the `width` and `height` attributes of `<img>`. Set just one dimension to keep the original proportions.
- Fixed images disappearing when resizing or maximizing the window. Your reading position and selection stay intact.

## MD Reader 1.2 (v1.2.0.0)

- MD Reader now has its own `.md` icon, with a separate 16×16 design for small views. The app leaves Windows file icons unchanged.
- **Ctrl+V** pastes plain text in the editor. Fonts, sizes and colors from the clipboard are discarded. Markdown characters stay intact.
- The toolbars and status bar use native Windows controls and system fonts. Press **F6** or **Shift+F6** to move between the document and the toolbars.
- Buttons have a neutral hover highlight. Links follow the Windows accent color, adjusted for contrast. Dark mode has a fallback palette when Windows visual styles are unavailable.
- Improved layout on narrow windows and when moving between displays with different scaling. Fixed the blank strip below the toolbar when scrolling after a resize.
- The **About** dialog shows the app icon and version in a standard light Windows dialog, even when the editor uses the dark theme.

## MD Reader 1.1 (v1.1.0.0)

- Switching between preview and editing keeps your place in the document, including the caret and selected text. The button now says **Edit** in preview and **View** in the editor.
- **Ctrl+F** opens the Windows Find dialog in either mode. Search starts with the selected text, wraps in both directions, and moves the dialog out of the way when it covers a match.
- The interface follows the Windows display language: Russian for Russian profiles and English otherwise.
- Updated the light and dark palettes and simplified the toolbar. The system theme now follows Windows at startup.
- The **About** icon opens the version information, GitHub repository link, and MIT license.

## MD Reader 1.0 — First release of this fork

- You can choose a light or dark theme or follow your system settings. MD Reader remembers your choice.
- When you reopen the app, the window goes back to its last position and size. If it was maximized, it opens maximized again.
- The status bar shows the current line number, the character count of the Markdown source, the zoom level, the line ending format, and the file encoding.
- The View, Open, and Save buttons now have the same look. The window uses the Windows text document icon when available.
- Everything runs from a single `.exe` file.
