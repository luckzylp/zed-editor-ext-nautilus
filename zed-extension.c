/**
 * Zed Nautilus Extension
 * ======================
 *
 * A Nautilus file manager extension that adds "Open with Zed" context menu
 * items for files and directories. This allows users to quickly open selected
 * items in the Zed editor directly from Nautilus.
 *
 * Build Requirements:
 *   - nautilus-extensions >= 3.0 (NautilusMenuProvider interface)
 *   - gio/Gio.h, glib-object.h (GLib/GObject type system)
 *
 * Installation:
 *   Compile: gcc $(pkg-config --cflags --libs nautilus-extension glib-2.0 gio-2.0) -shared -o zed-editor-ext-nautilus.so zed-extension.c
 *   Copy: cp zed-editor-ext-nautilus.so ~/.local/share/nautilus-python/extensions/
 *   Restart Nautilus: nautilus -q && nautilus &
 *
 * API Level: GObject + NautilusMenuProvider interface (GTypeModule-based)
 */

#include <gio/gio.h>
#include <glib-object.h>
#include <nautilus-extension.h>

/**
 * Type declaration macro for compile-time type checking.
 * Allows G_TYPE_CHECK_INSTANCE_CAST() and similar macros to work with ZedExtension.
 */
#define ZED_TYPE_EXTENSION (zed_extension_get_type())

/**
 * ZedExtension instance structure.
 * Each instance represents a unique instantiation of this extension.
 * Since Nautilus extensions are typically singleton, only one instance exists.
 */
typedef struct {
  GObject parent;  /**< Parent instance (GObject base) */
} ZedExtension;

/**
 * ZedExtension class structure.
 * Contains only parent class reference since this extension stores no class-level data.
 * All state is carried per-instance or obtained from NautilusMenuItem parameters.
 */
typedef struct {
  GObjectClass parent_class;  /**< Parent class (GObjectClass base) */
} ZedExtensionClass;

/**
 * Interface initialization stub for NautilusMenuProvider.
 * Called by G_DEFINE_DYNAMIC_TYPE_EXTENDED to wire up the interface vtable.
 * Implementation is provided separately to allow C-level interface patching.
 */
static void
zed_extension_menu_provider_iface_init(NautilusMenuProviderInterface *iface);

/**
 * G_DEFINE_DYNAMIC_TYPE_EXTENDED macro expansion:
 *   - Registers ZedExtension as a dynamic GType at runtime
 *   - Implements NautilusMenuProvider interface via zed_extension_menu_provider_iface_init
 *   - Creates proper casting macros (ZED_EXTENSION(), ZED_IS_EXTENSION(), etc.)
 *
 * Dynamic registration is required because Nautilus loads extensions via GModule,
 * requiring types to be registered on demand rather than at link time.
 */
G_DEFINE_DYNAMIC_TYPE_EXTENDED(
    ZedExtension, zed_extension, G_TYPE_OBJECT, 0,
    G_IMPLEMENT_INTERFACE_DYNAMIC(NAUTILUS_TYPE_MENU_PROVIDER,
                                  zed_extension_menu_provider_iface_init))

/**
 * Frees the file list copied for menu item activation.
 *
 * Called as a GClosure notify when the menu item is destroyed or the signal
 * handler disconnects. Ensures no memory leaks from the deep-copied file list.
 *
 * @param data  Pointer to the GList containing NautilusFileInfo references
 * @param closure Unused (passed by GSignal system)
 */
static void free_files(gpointer data, GClosure *closure) {
  g_list_free_full(data, g_object_unref);
}

/**
 * Locates the Zed application in the system's application registry.
 *
 * Searches g_app_info_get_all() for an application matching "zed" in either:
 *   - Application ID (e.g., "org.zedindustries.Zed.desktop")
 *   - Display name (e.g., "Zed")
 *
 * @return GAppInfo reference to Zed, or NULL if not found. Caller owns the
 *         returned reference (caller must call g_object_unref()).
 */
static GAppInfo *find_zed(void) {
  GList *apps = g_app_info_get_all();

  for (GList *l = apps; l; l = l->next) {

    GAppInfo *app = G_APP_INFO(l->data);

    /** Retrieve application identifier from desktop entry file (e.g., "org.zedindustries.Zed") */
    const char *id = g_app_info_get_id(app);

    /** Retrieve human-readable application name from desktop entry file */
    const char *name = g_app_info_get_name(app);

    /**
     * Match strategy:
     *   1. Check if 'id' contains "zed" substring (case-sensitive search via glib)
     *   2. Fallback to exact name match "Zed" for display-name-based detection
     *
     * Using g_strrstr() handles partial IDs like "zed-beta" gracefully.
     * g_strcmp0() handles NULL safely (both NULLs are considered equal, which
     * would only happen if the desktop file is malformed).
     */
    if ((id && g_strrstr(id, "zed")) ||

        (name && g_strcmp0(name, "Zed") == 0)) {
      g_object_ref(app);  /**< Acquire owning reference before returning */

      g_list_free_full(apps, g_object_unref);  /**< Release app list (non-owning loop variable) */

      return app;
    }
  }

  g_list_free_full(apps, g_object_unref);  /**< Release app list on search failure */

  return NULL;
}

/**
 * Signal handler for the "activate" signal on the Nautilus menu item.
 * Called when the user clicks "Open with Zed" in the context menu.
 *
 * Iterates over the selected files, converts each NautilusFileInfo to a GFile,
 * and launches Zed with all files as arguments via GAppInfo.launch().
 *
 * @param item     The NautilusMenuItem that was activated (unused)
 * @param user_data Pointer to the deep-copied GList of NautilusFileInfo objects
 */
static void open_with_zed(NautilusMenuItem *item, gpointer user_data) {
  GAppInfo *app = find_zed();

  if (!app) {
    /** Warn user if Zed is not installed (no notification API in Nautilus extension) */
    g_warning("Zed not installed");

    return;
  }

  GList *selected = user_data;

  /** Convert each selected file's URI to a GFile for app launch */
  GList *launch = NULL;

  for (GList *l = selected; l; l = l->next) {
    NautilusFileInfo *f = NAUTILUS_FILE_INFO(l->data);

    /** Get URI string (owned by NautilusFileInfo, must not be freed) */
    char *uri = nautilus_file_info_get_uri(f);

    if (!uri)
      continue;  /**< Skip files with no URI (e.g., special:// locations) */

    /** g_file_new_for_uri() creates an unowned GFile reference; GList owns the copy */
    launch = g_list_append(launch, g_file_new_for_uri(uri));

    g_free(uri);  /**< Free URI string (owned by NautilusFileInfo) */
  }

  /**
   * Launch Zed with the constructed file list.
   * GAppInfo.launch() handles:
   *   - Application activation via D-Bus (single-instance if Zed supports it)
   *   - File opening in existing instance or new window
   *   - Error reporting (permissions, file not found, etc.)
   */
  GError *error = NULL;

  if (!g_app_info_launch(app, launch, NULL, &error)) {
    g_warning("launch failed: %s", error->message);

    g_error_free(error);
  }

  g_list_free_full(launch, g_object_unref);  /**< Free GList and unref each GFile */

  g_object_unref(app);  /**< Release reference acquired in find_zed() */
}

/**
 * Returns menu items to be displayed in the Nautilus context menu.
 *
 * Called by Nautilus when the user right-clicks on files. This function
 * creates a single menu item "Open with Zed" and attaches the file list
 * to its activation signal.
 *
 * @param provider Unused (the instance is implicit via GObject casting)
 * @param files    GList of NautilusFileInfo objects representing selected items
 * @return GList containing the constructed NautilusMenuItem (caller owns the list)
 */
static GList *zed_get_file_items(NautilusMenuProvider *provider, GList *files) {
  if (!files)
    return NULL;  /**< No selection = no menu items */

  /**
   * Construct the menu item:
   *   - Unique ID: "zed::open" (namespace prefix prevents collisions)
   *   - Label: "Open with Zed" (user-visible)
   *   - Tooltip: "Open selection in Zed"
   *   - Icon: NULL (uses application icon if available)
   */
  NautilusMenuItem *item = nautilus_menu_item_new(
      "zed::open", "Open with Zed", "Open selection in Zed", NULL);

  /**
   * Deep-copy the file list for the signal handler.
   * This is required because:
   *   1. Nautilus may reuse the files list for multiple extension calls
   *   2. The signal handler needs to outlive this function call
   *   3. g_object_ref() increments reference count for each NautilusFileInfo
   */
  GList *copy = g_list_copy_deep(files, (GCopyFunc)g_object_ref, NULL);

  /**
   * Connect the "activate" signal:
   *   - Handler: open_with_zed
   *   - User data: deep-copied file list
   *   - Destroy notify: free_files (frees the copy when signal disconnects)
   *
   * G_CALLBACK() casts the C function pointer to GCallback for the signal system.
   * GConnectFlags: 0 = default (after normal signal emission)
   */
  g_signal_connect_data(item, "activate", G_CALLBACK(open_with_zed), copy,
                        free_files, 0);

  return g_list_append(NULL, item);  /**< Wrap item in a GList (NautilusMenuProvider API contract) */
}

/**
 * Wires up the NautilusMenuProvider interface vtable.
 *
 * Called during G_DEFINE_DYNAMIC_TYPE_EXTENDED initialization to patch
 * the interface's method pointers. This allows Nautilus to call our
 * zed_get_file_items() when building context menus.
 *
 * @param iface Pointer to the NautilusMenuProviderInterface vtable to patch
 */
static void
zed_extension_menu_provider_iface_init(NautilusMenuProviderInterface *iface) {
  iface->get_file_items = zed_get_file_items;  /**< Assign our implementation to the vtable slot */
}

/** Instance initializer. Called after GObject is constructed. No-op for singleton. */
static void zed_extension_init(ZedExtension *self) {}

/** Class initializer. Called once when the class is first referenced. No-op for data-less class. */
static void zed_extension_class_init(ZedExtensionClass *klass) {}

/** Class finalizer. Called when the class is unloaded (extension unload). No-op. */
static void zed_extension_class_finalize(ZedExtensionClass *klass) {}

/**
 * Extension entry point. Called by Nautilus when loading the extension module.
 *
 * Registers the ZedExtension GType with Nautilus's type system, making it
 * available for instantiation and interface implementation.
 *
 * @param module The GTypeModule provided by Nautilus for dynamic type registration
 *
 * Nautilus calls this symbol specifically (not a generic entry point) via dlsym().
 * The symbol name "nautilus_module_initialize" is a Nautilus extension contract.
 */
void nautilus_module_initialize(GTypeModule *module) {
  zed_extension_register_type(module);
}

/**
 * Returns the list of GType(s) provided by this extension module.
 *
 * Called by Nautilus after initialize to discover what types this module provides.
 * Nautilus uses this to know which interfaces to query on the extension.
 *
 * @param types     Output: array of GType pointers (filled with &t[0])
 * @param num_types Output: number of types in the array (filled with 1)
 *
 * Static local storage (t[1]) is safe because:
 *   - Nautilus calls this exactly once per module load
 *   - The GType persists for the lifetime of the process (until module unload)
 */
void nautilus_module_list_types(const GType **types, int *num_types) {
  static GType t[1];

  t[0] = ZED_TYPE_EXTENSION;  /**< Assign the registered GType */

  *types = t;       /**< Pass pointer to static array */

  *num_types = 1;   /**< Single type provided */
}

/**
 * Extension shutdown hook. Called by Nautilus when unloading the extension.
 *
 * Currently no-op because:
 *   - ZedExtension has no class-level resources to release
 *   - GTypeModule handles unregistering types automatically
 *
 * Kept for API completeness and potential future use (e.g., cleanup of caches).
 */
void nautilus_module_shutdown(void) {}
