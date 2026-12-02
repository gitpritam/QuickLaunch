# QuickLaunch

A fast, lightweight, native Win32 **Quick Launcher & Smart Clipboard Manager** for Windows, built in C++ with zero external runtime dependencies.

---

## Features

### Quick Launch
- **Instant Search (`O(1)` / Fuzzy):** Search applications, files, folders, and shortcuts with partial names or typos.
- **Profiles / Categories:** Organize shortcuts into custom profiles (`Default`, `Work`, `Dev`, etc.) with horizontal tab scrolling.
- **Compact & Full Card Modes:** Toggle path visibility (`Show Path`) for ultra-compact or detailed cards.
- **Drag & Drop:** Drop files or folders directly onto the launcher to add them.
- **Import / Export:** Back up and restore settings, profiles, and shortcuts.

### Smart Clipboard Manager
- **Automatic Capture:** Records text, rich text (RTF), images (PNG), and files/folders (`CF_HDROP`) with source app tracking and duplicate detection.
- **Organization:** Pin items to the top (with custom reordering), mark favorites, assign custom collections (`+ New Collection`, rename, delete), add `#tags`, and bulk-select/delete/export.
- **Smart Content Detection:** Automatically recognizes URLs, Emails, Phone numbers, JSON, SQL, HTML, CSS, Hex Colors, IPv4, UUID, JWT, Base64, Windows Paths, and Code snippets—offering one-click contextual actions (Format/Minify JSON, Convert to YAML, Decode JWT/Base64, Open URL, Copy Domain, Copy RGB, Add to Quick Launch).
- **Text Transformer:** Uppercase, Lowercase, Title Case, Sentence Case, Remove Extra Spaces/Empty Lines/Duplicate Lines, Sort Lines, Reverse Text/Lines, Extract Emails/URLs, Convert to Markdown, and Text Stats.
- **Templates & Snippets:** Save reusable templates with dynamic `{{date}}`, `{{time}}`, and custom `{{variable}}` prompts.
- **Direct Paste:** Pressing `Enter` or choosing **Paste Directly / Paste as Plain Text** restores the item, hides QuickLaunch, and pastes into your previously active window.
- **Privacy & Security:** Private Mode (pause recording), Sensitive Content Detection & Masking (OTPs, API keys, passwords), Auto Expiration, Max History Limit, and Clear History on Exit.

---

## Default Shortcuts

| Shortcut | Action |
|---|---|
| Configured Global Hotkey | Toggle **Quick Launch** |
| `Ctrl + Shift + V` (configurable) | Toggle **Clipboard History** |
| `↑` / `↓` | Navigate items |
| `Enter` | Launch shortcut / Direct Paste clipboard item |
| `Esc` | Hide window |

---

## Building from Source (MSYS2 / MinGW-w64)

```powershell
windres resources.rc -o obj\Debug\resources.o
g++ -g -Wall -Wextra -DUNICODE -D_UNICODE -mwindows -c *.cpp
g++ -o bin\Debug\QuickLaunch.exe *.o obj\Debug\resources.o -mwindows -lshell32 -lole32 -luuid -lcomctl32 -lcomdlg32 -lgdiplus -ldwmapi -lshlwapi -luxtheme -luser32 -lgdi32
```

---

## License

MIT License
