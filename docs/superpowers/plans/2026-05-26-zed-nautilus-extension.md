# Zed Nautilus Extension Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Create a native C extension for Nautilus that adds an "Open in Zed" context menu item.

**Architecture:** A shared library (`.so`) implementing the `NautilusMenuProvider` interface. It uses GLib/GIO to handle actions and shell out to the `zed` command.

**Tech Stack:** C, GLib 2.0, GIO 2.0, libnautilus-extension-4.

---

### Task 1: Environment Preparation

**Files:**
- Modify: `README.md` (Create if not exists)

- [ ] **Step 1: Verify dependencies**

Run: `sudo apt update && sudo apt install -y build-essential pkg-config libnautilus-extension-dev glib-2.0`
Expected: Packages installed successfully.

- [ ] **Step 2: Create a basic README**

```markdown
# Zed Nautilus Extension

A native C extension for Nautilus to open files in Zed.

## Build
make

## Install
make install

## Restart Nautilus
nautilus -q
```

- [ ] **Step 3: Commit**

```bash
git add README.md
git commit -m "chore: initial project setup"
```

---

### Task 2: Implement C Extension

**Files:**
- Create: `zed-extension.c`

- [ ] **Step 1: Write the C source code with English comments**

```c
#include <nautilus-extension.h>
#include <glib-object.h>
#include <gio/gio.h>
#include <stdlib.h>

/* Define the ZedExtension type */
#define ZED_TYPE_EXTENSION (zed_extension_get_type())
G_DECLARE_FINAL_TYPE (ZedExtension, zed_extension, ZED, EXTENSION, GObject)

struct _ZedExtension {
    GObject parent_instance;
};

/* Initialize the MenuProvider interface */
static void zed_extension_menu_provider_iface_init (NautilusMenuProviderInterface *iface);

/* Dynamic type registration */
G_DEFINE_DYNAMIC_TYPE_EXTENDED (ZedExtension, zed_extension, G_TYPE_OBJECT, 0,
                                G_IMPLEMENT_INTERFACE_DYNAMIC (NAUTILUS_TYPE_MENU_PROVIDER,
                                                               zed_extension_menu_provider_iface_init))

/**
 * Callback function for the "Open in Zed" action.
 * Iterates through selected files and launches Zed.
 */
static void
on_open_in_zed_activated (GSimpleAction *action, GVariant *parameter, gpointer user_data)
{
    GList *files = (GList *)user_data;
    GString *cmd = g_string_new("zed");

    for (GList *l = files; l != NULL; l = l->next) {
        NautilusFileInfo *file_info = NAUTILUS_FILE_INFO (l->data);
        char *uri = nautilus_file_info_get_uri (file_info);
        
        /* Only handle local files */
        if (g_str_has_prefix (uri, "file://")) {
            char *path = g_filename_from_uri (uri, NULL, NULL);
            if (path) {
                /* Quote path for shell safety */
                char *quoted_path = g_shell_quote (path);
                g_string_append_printf (cmd, " %s", quoted_path);
                g_free (quoted_path);
                g_free (path);
            }
        }
        g_free (uri);
    }

    /* Execute zed in background */
    g_string_append (cmd, " &");
    system (cmd->str);
    g_string_free (cmd, TRUE);
}

/**
 * Creates the menu item and binds it to a GAction.
 */
static GList *
zed_extension_get_file_items (NautilusMenuProvider *provider,
                              GList                *files)
{
    if (files == NULL) {
        return NULL;
    }

    /* Create the menu item */
    NautilusMenuItem *item = nautilus_menu_item_new ("ZedExtension::open_in_zed",
                                                     "Open in Zed",
                                                     "Open selected items in Zed editor",
                                                     "zed-editor");

    /* Create the action that will be triggered */
    GSimpleAction *action = g_simple_action_new ("open-in-zed", NULL);
    
    /* Deep copy file list to pass to the callback */
    GList *files_copy = g_list_copy_deep (files, (GCopyFunc)g_object_ref, NULL);
    
    /* Connect the activation signal */
    g_signal_connect_data (action, "activate", G_CALLBACK (on_open_in_zed_activated), 
                           files_copy, (GClosureNotify)g_list_free_full, 0);

    /* Bind the action to the menu item */
    nautilus_menu_item_set_action (item, G_ACTION (action));
    g_object_unref (action);

    return g_list_append (NULL, item);
}

static void
zed_extension_menu_provider_iface_init (NautilusMenuProviderInterface *iface)
{
    iface->get_file_items = zed_extension_get_file_items;
}

static void zed_extension_init (ZedExtension *self) {}
static void zed_extension_class_init (ZedExtensionClass *klass) {}
static void zed_extension_class_finalize (ZedExtensionClass *klass) {}

/**
 * Entry point for Nautilus to initialize the module.
 */
void
nautilus_module_initialize (GTypeModule *module)
{
    zed_extension_register_type (module);
    nautilus_module_add_type (ZED_TYPE_EXTENSION);
}

/**
 * Entry point for Nautilus to shutdown the module.
 */
void
nautilus_module_shutdown (void) {}
```

- [ ] **Step 2: Commit**

```bash
git add zed-extension.c
git commit -m "feat: implement Zed Nautilus extension core"
```

---

### Task 3: Create Makefile

**Files:**
- Create: `Makefile`

- [ ] **Step 1: Write the Makefile**

```makefile
CC = gcc
CFLAGS = -Wall -shared -fPIC `pkg-config --cflags libnautilus-extension-4 glib-2.0 gio-2.0`
LIBS = `pkg-config --libs libnautilus-extension-4 glib-2.0 gio-2.0`
TARGET = zed-editor-ext-nautilus.so
INSTALL_DIR = $(HOME)/.local/share/nautilus/extensions-4

all: $(TARGET)

$(TARGET): zed-extension.c
	$(CC) $(CFLAGS) zed-extension.c -o $(TARGET) $(LIBS)

install: $(TARGET)
	mkdir -p $(INSTALL_DIR)
	cp $(TARGET) $(INSTALL_DIR)/

clean:
	rm -f $(TARGET)

.PHONY: all install clean
```

- [ ] **Step 2: Test building**

Run: `make`
Expected: `zed-editor-ext-nautilus.so` is created.

- [ ] **Step 3: Commit**

```bash
git add Makefile
git commit -m "build: add Makefile for compilation and installation"
```

---

### Task 4: Deployment and Verification

- [ ] **Step 1: Install the extension**

Run: `make install`
Expected: File copied to `~/.local/share/nautilus/extensions-4/`.

- [ ] **Step 2: Restart Nautilus**

Run: `nautilus -q`
Expected: Nautilus process terminates.

- [ ] **Step 3: Manual Verification**
1. Open Nautilus.
2. Right-click any file.
3. Verify "Open in Zed" appears.
4. Click it and ensure Zed opens the file.

- [ ] **Step 4: Commit progress**

```bash
git commit --allow-empty -m "docs: verification complete"
```
