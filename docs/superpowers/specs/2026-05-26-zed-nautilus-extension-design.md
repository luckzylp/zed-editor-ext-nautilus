# Design Spec: Zed Nautilus Extension

A native C extension for Nautilus (GNOME Files) that adds an "Open in Zed" context menu item.

## 1. Goal
Provide a fast, native way to open files and folders in the Zed editor directly from the Nautilus file manager on Debian 13 (GNOME 43+).

## 2. Architecture
The extension is a shared object (`.so`) that Nautilus loads dynamically. It implements the `NautilusMenuProvider` interface from `libnautilus-extension-4`.

### 2.1 Components
- **`zed-extension.c`**: 
    - Registers `ZedExtension` GObject.
    - Implements `get_file_items` to inject the menu entry.
    - Uses `GSimpleAction` to handle click events.
    - Executes `zed [paths]` via `system()` or `g_spawn_command_line_async()`.
- **`Makefile`**:
    - Compiler: `gcc`.
    - Flags: `-shared -fPIC` with `pkg-config`.
    - Targets: `all` (build), `clean` (remove artifacts), `install` (deploy to user extensions dir).

## 3. Deployment
- **Target Path**: `~/.local/share/nautilus/extensions-4/`
- **Dependency**: Requires `libnautilus-extension-dev` for building and `zed` in the system PATH for execution.

## 4. Implementation Details
- **Menu Item**: "Open in Zed"
- **Icon**: `zed-editor` (if available) or generic text.
- **Path Handling**: Uses `g_shell_quote` for safety against special characters in filenames.
- **Language**: C (with English comments).

## 5. Success Criteria
1. `make` produces `zed-editor-ext-nautilus.so`.
2. `make install` deploys the file to the correct local directory.
3. After restarting Nautilus (`nautilus -q`), the "Open in Zed" menu appears and functions correctly.
