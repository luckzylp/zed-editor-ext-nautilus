# Zed Nautilus Extension

A native C extension that adds **"Open with Zed"** context-menu entries to the
GNOME Nautilus file manager.

Right-click any file or folder in Nautilus and open it directly in
[Zed](https://zed.dev) — with support for both **Zed Stable** and
**Zed Preview** editions.

![Zed context-menu entries in Nautilus](assets/nautilus_zed.png)

## Why

Zed is a fast, modern code editor, but it ships without a Nautilus
integration: there is no "Open with Zed" entry in the GNOME file manager's
context menu. Opening a project from the file manager therefore means
launching Zed from a terminal or dragging folders into an existing window.

This extension closes that gap with a small, dependency-light native library
that plugs directly into Nautilus' extension system
(`libnautilus-extension`) — the same approach as our sibling
`vscode-ext-nautilus` project.

## Features

- **"Open with Zed" context-menu entry** for files and folders
- **Automatic edition detection** — finds installed Zed builds through the
  system application database (`GAppInfo`), no hard-coded paths; apps whose
  id/name merely contains "zed" as part of another word (e.g. "Customized
  Tool") are not matched, and entries whose executable is missing (e.g. a
  desktop file lingering after a manual uninstall) are already filtered out
  by GLib
- **Dual-edition support** — when both Zed Stable and Zed Preview are
  installed, both entries appear so you can pick the edition per use
- **Always a new workspace** — selections are opened with `zed --new`, so a
  right-click never replaces the project in an already-open window
- **Native and zero-dependency at runtime** — a single GObject-based shared
  library; no Python, no daemons, no extra runtime dependencies

## Requirements

| Tool | Purpose |
| --- | --- |
| GNOME Nautilus | Host file manager (tested on **Debian 13 / GNOME 47+**) |
| `libnautilus-extension-dev` | Nautilus extension API |
| `libglib2.0-dev`, `libgtk-3-dev` | GObject / GTK headers |
| `gcc` + `make` + `pkg-config` | Build toolchain |
| [Zed](https://zed.dev) | The editor to launch (Stable and/or Preview, with a desktop entry registered) |

## Build & Install

```bash
make                 # compile zed-editor-ext-nautilus.so
sudo make install    # copy to /usr/lib/x86_64-linux-gnu/nautilus/extensions-4/
nautilus -q          # restart Nautilus
```

To uninstall, remove the installed shared library:

```bash
sudo rm /usr/lib/x86_64-linux-gnu/nautilus/extensions-4/zed-editor-ext-nautilus.so
nautilus -q
```

## Usage

After installation, right-click one or more files/folders in Nautilus:

- **Open with Zed** — opens the selection in Zed Stable
- **Open with Zed Preview** — opens the selection in Zed Preview (shown only
  when Preview is installed)

Each launch uses `--new`, so a separate workspace is always created and your
current Zed session is left untouched.

## How It Works

1. When a context menu is requested, the extension probes the application
   database (`GAppInfo`) for entries whose ID or name contains `zed`, then
   distinguishes **Preview** from **Stable** by looking for the `preview`
   marker.
2. For every detected edition, a `NautilusMenuItem` is created and bound to
   the matching `GAppInfo` via `g_object_set_data_full()` — this lets one
   shared callback handle both editions without global state.
3. On activation, the menu item builds an argument vector
   `<zed> --new <paths...>` and launches it with `g_subprocess_newv()`.
   `g_app_info_launch()` is deliberately *not* used, because it cannot inject
   CLI flags such as `--new`.

Remote/non-local URIs are passed through as-is when they cannot be converted
to a local filesystem path.

## Development

### Project layout

```
├── Makefile                  # build / install / clean targets
├── zed-extension.c           # the Nautilus extension (GObject + NautilusMenuProvider)
├── test_harness.c            # standalone launcher-logic test (no Nautilus needed)
└── nautilus_zed.png          # context-menu screenshot used in this README
```

### Testing the launch logic

`test_harness.c` replicates the extension's Zed-discovery and `--new`
command-construction logic so it can be verified without a desktop session:

```bash
gcc -o test_harness test_harness.c $(pkg-config --cflags --libs gio-2.0 glib-2.0)
./test_harness /path/to/project
```

Exit codes:

| Code | Meaning |
| --- | --- |
| `0` | Zed found, command built with `--new`, launch succeeded |
| `1` | Zed not found |
| `2` | Launch failed |
| `3` | `--new` flag missing from command (the original bug) |

### Adding a change

```bash
make clean && make     # compile with -Wall
./test_harness <path>  # verify launch logic still holds
```

### Release checklist

- [ ] `make` builds cleanly with `-Wall`
- [ ] `test_harness` exits `0`
- [ ] Context menu verified in a live Nautilus session

## Compatibility

Currently tested **only** on:

- **Debian 13** (Trixie)
- **GNOME 47+** / Nautilus 47+
- x86_64 (install path `/usr/lib/x86_64-linux-gnu/nautilus/extensions-4/`)

Other distributions (Fedora, Arch, openSUSE, …) use different extension
directories; adjust `INSTALL_DIR` in the `Makefile` accordingly. Older Nautilus
versions with the legacy `extensions-3.0` directory are not supported.

## Known Limitations

- The extension depends on Zed being registered as a desktop application, so
  the `GAppInfo` database contains a `zed` entry.
- Launching is fire-and-forget: Zed starts in the background without a
  terminal attached, matching typical desktop-launcher behavior.
- Only the Nautilus context menu is provided; no drag-and-drop or file-type
  associations are registered.

## License

No license is declared yet. All rights reserved by default — if you intend to
redistribute or modify this project, contact the author first.
