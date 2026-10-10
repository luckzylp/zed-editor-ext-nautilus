/**
 * Zed Nautilus Extension
 * ======================
 *
 * A Nautilus file manager extension that adds "Open with Zed" context menu entries
 * for selected files and folders. Designed and optimized for Debian 13 with GNOME 47+.
 *
 * Key Features:
 *   - Dynamically detects installed Zed editions (Stable and/or Preview)
 *   - Supports running both Zed Stable and Zed Preview simultaneously when both are installed
 *   - Uses GAppInfo for application discovery, launches via g_subprocess with --new flag
 *     to always open a new workspace (instead of replacing the current project)
 *   - Follows Nautilus extension GObject-based type system with GTypeModule registration
 *
 * Build Requirements:
 *   - GTK+ 3.0 (gio, glib-object)
 *   - nautilus-extension (libnautilus-extension-dev on Debian/Ubuntu)
 *
 * Installation:
 *   Compile: gcc -shared -fPIC -Wall $(pkg-config --cflags --libs gio-2.0 glib-2.0 nautilus-extension) -o zed-editor-ext-nautilus.so
 *   Install to: ~/.local/share/nautilus-python/extensions/ or /usr/lib/nautilus/extensions-4/
 */

#include <string.h>

#include <gio/gio.h>
#include <glib-object.h>
#include <nautilus-extension.h>

/**
 * Type registration macro that expands to the get_type() function declaration.
 * ZED_TYPE_EXTENSION is used throughout to reference this extension's GType.
 */
#define ZED_TYPE_EXTENSION (zed_extension_get_type())

/**
 * ZedExtension instance structure.
 * Follows the GObject pattern: embeds GObject as the first member.
 * Instance data is minimal since most state is passed via signal callbacks.
 */
typedef struct {
  GObject parent;
} ZedExtension;

/**
 * ZedExtensionClass class structure.
 * Follows the GObject pattern: embeds GObjectClass as the first member.
 * No class data is needed since we only implement the NautilusMenuProvider interface.
 */
typedef struct {
  GObjectClass parent_class;
} ZedExtensionClass;

/**
 * Forward declaration of the interface initialization function.
 * This function is called by G_DEFINE_DYNAMIC_TYPE_EXTENDED below to register
 * the NautilusMenuProvider interface vtable with our implementation.
 */
static void
zed_extension_menu_provider_iface_init(NautilusMenuProviderInterface *iface);

/**
 * Macro that generates all the boilerplate for a dynamically registerable GObject type:
 *   - zed_extension_get_type() function declaration
 *   - ZedExtension and ZedExtensionClass structure definitions
 *   - Parent class reference in the class structure (parent_class field)
 *
 * G_IMPLEMENT_INTERFACE_DYNAMIC registers NautilusMenuProvider as an implemented
 * interface, calling zed_extension_menu_provider_iface_init() at class init time
 * to populate the interface vtable with our callbacks.
 */
G_DEFINE_DYNAMIC_TYPE_EXTENDED(
    ZedExtension, zed_extension, G_TYPE_OBJECT, 0,
    G_IMPLEMENT_INTERFACE_DYNAMIC(NAUTILUS_TYPE_MENU_PROVIDER,
                                  zed_extension_menu_provider_iface_init))

/**
 * Destructor callback for the file list passed to menu item activation signals.
 *
 * This function serves as a GClosureNotify callback for the g_signal_connect_data()
 * call in zed_get_file_items(). When the signal connection is destroyed (either when
 * the menu item is freed or the signal is disconnected), this function is invoked
 * to properly release the deep-copied file list.
 *
 * @param data    The GList* of NautilusFileInfo* items to free (owned by signal)
 * @param closure Unused - the GClosure that was destroyed
 */
static void free_files(gpointer data, GClosure *closure) {
  g_list_free_full(data, g_object_unref);
}

/**
 * Enum representing which Zed edition to search for.
 * Uses bitmask values to allow flexible version matching:
 *   - ZED_VERSION_STABLE: matches only stable (non-preview) Zed builds
 *   - ZED_VERSION_PREVIEW: matches only Zed Preview editions
 * The bitmask design allows future extension to search for "any Zed" if needed.
 */
typedef enum {
  ZED_VERSION_NONE = 0,
  ZED_VERSION_STABLE = 1 << 0,  /**< Match Zed Stable (non-preview builds) */
  ZED_VERSION_PREVIEW = 1 << 1  /**< Match Zed Preview (preview/beta builds) */
} ZedVersion;

/**
 * Case-insensitive whole-word substring search on a lowercased haystack.
 *
 * Used instead of plain strstr() so that apps whose id or name merely
 * contains "zed" as part of another word (e.g. "Customized Tool",
 * "Organizer Pro") are not misidentified as Zed. Word boundaries are the
 * string edges or any non-alphanumeric character (".", "-", "_", space),
 * so ids like "dev.zed.Zed.desktop" and names like "Zed Preview" match.
 *
 * @param haystack  Lowercased string to search (may be NULL)
 * @param needle    Lowercased word to find
 * @return          TRUE if needle occurs as a whole word
 */
static gboolean contains_word(const char *haystack, const char *needle) {
  if (!haystack)
    return FALSE;

  size_t needle_len = strlen(needle);
  for (const char *p = haystack; (p = strstr(p, needle)) != NULL; p++) {
    gboolean before_ok = (p == haystack) || !g_ascii_isalnum(p[-1]);
    gboolean after_ok =
        (p[needle_len] == '\0') || !g_ascii_isalnum(p[needle_len]);
    if (before_ok && after_ok)
      return TRUE;
  }
  return FALSE;
}

/**
 * Finds an installed Zed application matching the specified version criteria.
 *
 * Searches the system's application database (via GAppInfo) for Zed
 * installations. Matching is performed by examining both the application ID
 * and display name, converted to lowercase, using whole-word matching of
 * "zed". The presence of "preview" in either string (also word-matched)
 * distinguishes Preview from Stable builds.
 *
 * Note: g_app_info_get_all() only returns desktop entries whose Exec=
 * executable actually exists, so a lingering desktop file after a manual
 * uninstall is already filtered out by GLib.
 *
 * @param target_version  Bitmask specifying which version to search for
 *                        (ZED_VERSION_STABLE or ZED_VERSION_PREVIEW)
 * @return                A new GAppInfo reference for the matching Zed edition,
 *                        or NULL if no matching installation is found.
 *                        Caller owns a reference and must call g_object_unref().
 */
static GAppInfo *find_zed_by_version(ZedVersion target_version) {
  GList *apps = g_app_info_get_all();
  GAppInfo *matched_app = NULL;

  for (GList *l = apps; l; l = l->next) {
    GAppInfo *app = G_APP_INFO(l->data);
    const char *id = g_app_info_get_id(app);
    const char *name = g_app_info_get_name(app);

    if (!id && !name)
      continue;

    /* Convert to lowercase for case-insensitive whole-word matching.
     * g_utf8_strdown creates a newly-allocated string; must be freed. */
    gchar *id_lower = id ? g_utf8_strdown(id, -1) : NULL;
    gchar *name_lower = name ? g_utf8_strdown(name, -1) : NULL;

    /* Check if this application is "Zed" by checking ID or name for the
     * whole word "zed" */
    gboolean is_zed = contains_word(id_lower, "zed") ||
                      contains_word(name_lower, "zed");

    /* Distinguish Preview variant by looking for the word "preview" in
     * ID or name */
    gboolean is_preview = contains_word(id_lower, "preview") ||
                          contains_word(name_lower, "preview");

    g_free(id_lower);
    g_free(name_lower);

    if (is_zed) {
      /* Match based on target version and detected preview status.
       * Both conditions must align: user wants PREVIEW and we found PREVIEW,
       * or user wants STABLE and we found a non-preview build. */
      if (target_version == ZED_VERSION_PREVIEW && is_preview) {
        matched_app = g_object_ref(app);
        break;
      } else if (target_version == ZED_VERSION_STABLE && !is_preview) {
        matched_app = g_object_ref(app);
        break;
      }
    }
  }

  g_list_free_full(apps, g_object_unref);
  return matched_app;
}

/**
 * Generic activation callback for Zed menu items.
 *
 * Launches Zed with the selected files/folders as arguments, using the --new
 * flag to force a new workspace. This prevents Zed from replacing the project
 * in an already-open window.
 *
 * The Zed binary path is extracted from the GAppInfo (desktop file's Exec= line)
 * and launched via g_subprocess_newv(). This bypasses g_app_info_launch()
 * because that API does not allow injecting CLI flags like --new.
 *
 * @param item      The NautilusMenuItem that was activated
 * @param user_data The GList* of NautilusFileInfo* for selected files (owned by signal)
 */
static void open_with_zed_generic(NautilusMenuItem *item, gpointer user_data) {
  GList *selected = user_data;

  /* Retrieve the GAppInfo instance bound to this specific menu item.
   * This binding allows a single callback to handle both Stable and Preview
   * without separate callbacks or global state. The "zed-app-info" key is
   * set during menu item construction in zed_get_file_items(). */
  GAppInfo *app = g_object_get_data(G_OBJECT(item), "zed-app-info");

  if (!app) {
    g_warning("Zed application info not found on menu item");
    return;
  }

  /* Resolve the Zed binary path from the desktop file's Exec= line.
   * g_app_info_get_executable() returns the first token of that line.
   * If it is not an absolute path, search PATH to resolve it so that
   * g_subprocess_newv() can find and execute it. */
  const char *exe = g_app_info_get_executable(app);
  if (!exe) {
    g_warning("Zed executable not found in application info");
    return;
  }

  gchar *exe_resolved = NULL;
  if (!g_path_is_absolute(exe)) {
    exe_resolved = g_find_program_in_path(exe);
    if (!exe_resolved) {
      g_warning("Zed executable '%s' not found in PATH", exe);
      return;
    }
    exe = exe_resolved;
  }

  /* Build the argument vector: <zed> --new <path1> <path2> ...
   *
   * The --new flag forces Zed to create a new workspace when opening a
   * project. Without it, Zed replaces the project in the currently active
   * window — which is the bug we are fixing. Using g_subprocess_newv()
   * instead of g_app_info_launch() allows us to inject this flag, which
   * the desktop file's default Exec= line does not include. */
  GPtrArray *args = g_ptr_array_new_with_free_func(g_free);
  g_ptr_array_add(args, g_strdup(exe));
  g_ptr_array_add(args, g_strdup("--new"));

  for (GList *l = selected; l; l = l->next) {
    NautilusFileInfo *f = NAUTILUS_FILE_INFO(l->data);
    char *uri = nautilus_file_info_get_uri(f);
    if (!uri)
      continue;

    /* Convert the Nautilus URI to a local filesystem path for the CLI.
     * For non-local URIs (remote shares, etc.) the path may be NULL;
     * in that case fall back to passing the URI directly. */
    GFile *file = g_file_new_for_uri(uri);
    char *path = g_file_get_path(file);
    if (path) {
      g_ptr_array_add(args, path);
    } else {
      g_ptr_array_add(args, g_strdup(uri));
    }
    g_object_unref(file);
    g_free(uri);
  }
  g_ptr_array_add(args, NULL); /* NULL-terminate the argv array */

  GError *error = NULL;
  GSubprocess *proc = g_subprocess_newv(
      (const gchar *const *)args->pdata, G_SUBPROCESS_FLAGS_NONE, &error);
  if (!proc) {
    g_warning("Launch failed: %s", error->message);
    g_error_free(error);
  } else {
    g_object_unref(proc);
  }

  g_ptr_array_free(args, TRUE);
  g_free(exe_resolved);
}

/**
 * Constructs the list of menu items to display in the Nautilus context menu.
 *
 * This function is the main entry point for the NautilusMenuProvider interface.
 * Called by Nautilus whenever the user right-clicks on files in the file manager.
 *
 * Dynamically detects which Zed editions are installed and creates appropriate
 * menu items. If both Stable and Preview are installed, both entries appear,
 * allowing the user to choose which edition to use.
 *
 * @param provider The NautilusMenuProvider instance (ZedExtension*)
 * @param files    GList of NautilusFileInfo* for the selected files/folders
 * @return         GList of NautilusMenuItem* to display, or NULL if no Zed installed
 */
static GList *zed_get_file_items(NautilusMenuProvider *provider, GList *files) {
  if (!files)
    return NULL;

  GList *menu_items = NULL;

  /* Probe for both Zed editions that may be installed on the system.
   * Each function returns a new GAppInfo reference (or NULL if not found).
   * These references are transferred to menu items via g_object_set_data_full(). */
  GAppInfo *stable_app = find_zed_by_version(ZED_VERSION_STABLE);
  GAppInfo *preview_app = find_zed_by_version(ZED_VERSION_PREVIEW);

  /* If neither edition is installed, contribute no menu items.
   * Nautilus will simply not show our extension's entries. */
  if (!stable_app && !preview_app)
    return NULL;

  /* Create menu item for Zed Stable */
  if (stable_app) {
    NautilusMenuItem *item =
        nautilus_menu_item_new("zed::open_stable", "Open with Zed",
                               "Open selection in Zed Stable", NULL);

    /* Bind the GAppInfo to this menu item using object data.
     * g_object_set_data_full() takes ownership of one reference and will call
     * g_object_unref() when the menu item is destroyed. This avoids global
     * state and allows the single open_with_zed_generic callback to handle
     * both Stable and Preview menu items correctly. */
    g_object_set_data_full(G_OBJECT(item), "zed-app-info", stable_app,
                           g_object_unref);

    /* Deep-copy the file list for the signal callback.
     * The original 'files' list is owned by Nautilus and must not be modified.
     * free_files() will be called on this copy when the signal disconnects. */
    GList *copy = g_list_copy_deep(files, (GCopyFunc)g_object_ref, NULL);
    g_signal_connect_data(item, "activate", G_CALLBACK(open_with_zed_generic),
                          copy, free_files, 0);
    menu_items = g_list_append(menu_items, item);
  }

  /* Create menu item for Zed Preview */
  if (preview_app) {
    NautilusMenuItem *item =
        nautilus_menu_item_new("zed::open_preview", "Open with Zed Preview",
                               "Open selection in Zed Preview", NULL);

    /* Same binding pattern as Stable: AppInfo transferred with destroy notification.
     * When the menu item is destroyed, g_object_unref will release our reference. */
    g_object_set_data_full(G_OBJECT(item), "zed-app-info", preview_app,
                           g_object_unref);

    GList *copy = g_list_copy_deep(files, (GCopyFunc)g_object_ref, NULL);
    g_signal_connect_data(item, "activate", G_CALLBACK(open_with_zed_generic),
                          copy, free_files, 0);
    menu_items = g_list_append(menu_items, item);
  }

  return menu_items;
}

/**
 * Initializes the NautilusMenuProvider interface vtable for ZedExtension.
 *
 * Called by G_DEFINE_DYNAMIC_TYPE_EXTENDED during class initialization.
 * Populates the NautilusMenuProviderInterface struct with pointers to our
 * implementation functions, making the extension's menu provider functionality
 * available to Nautilus.
 *
 * @param iface The interface struct to populate (provided by GObject type system)
 */
static void
zed_extension_menu_provider_iface_init(NautilusMenuProviderInterface *iface) {
  iface->get_file_items = zed_get_file_items;
}

/* Instance initializer - no instance-specific initialization needed for this extension */
static void zed_extension_init(ZedExtension *self) {}

/* Class initializer - no class-wide initialization needed for this extension */
static void zed_extension_class_init(ZedExtensionClass *klass) {}

/* Class finalizer - called when the class is unregistered (not used in this simple extension) */
static void zed_extension_class_finalize(ZedExtensionClass *klass) {}

/**
 * Module initialization entry point.
 *
 * Called by Nautilus when the shared library is loaded. Registers the ZedExtension
 * type with GTypeModule, making it available to the Nautilus type system.
 * Must be explicitly exported as a C symbol since Nautilus loads this module
 * dynamically via dlopen()/g_module_open().
 *
 * @param module The GTypeModule instance provided by Nautilus for type registration
 */
void nautilus_module_initialize(GTypeModule *module) {
  zed_extension_register_type(module);
}

/**
 * Enumerates the GType instances provided by this extension module.
 *
 * Called by Nautilus during module loading to discover what types this extension
 * provides. Returns a static array containing our single extension type.
 *
 * @param types     Output: pointer to array of GType instances provided
 * @param num_types Output: number of types in the returned array
 */
void nautilus_module_list_types(const GType **types, int *num_types) {
  static GType t[1];
  t[0] = ZED_TYPE_EXTENSION;
  *types = t;
  *num_types = 1;
}

/**
 * Module shutdown handler.
 *
 * Called when Nautilus unloads the extension (e.g., on restart or when the
 * extension is disabled). In this implementation, no cleanup is needed since:
 *   - All GObject objects have proper reference counts managed via signal lifecycle
 *   - No external resources are held between sessions
 * This function exists to satisfy the Nautilus extension module API contract.
 */
void nautilus_module_shutdown(void) {}