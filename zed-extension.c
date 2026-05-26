#include <nautilus-extension.h>
#include <glib-object.h>
#include <gio/gio.h>

/* Define the ZedExtension type */
#define ZED_TYPE_EXTENSION (zed_extension_get_type())
G_DECLARE_FINAL_TYPE (ZedExtension, zed_extension, ZED, EXTENSION, GObject)

struct _ZedExtension {
    GObject parent_instance;
};

/* Initialize the MenuProvider interface */
static void zed_extension_menu_provider_iface_init (NautilusMenuProviderInterface *iface);

/* Helper to free the file list when the signal connection is destroyed */
static void
free_file_list (gpointer data, GClosure *closure)
{
    g_list_free_full ((GList *)data, g_object_unref);
}

/* Dynamic type registration */
G_DEFINE_DYNAMIC_TYPE_EXTENDED (ZedExtension, zed_extension, G_TYPE_OBJECT, 0,
                                G_IMPLEMENT_INTERFACE_DYNAMIC (NAUTILUS_TYPE_MENU_PROVIDER,
                                                               zed_extension_menu_provider_iface_init))

/**
 * Callback function for the "Open in Zed" action.
 * Iterates through selected files and launches Zed.
 */
static void
on_open_in_zed_activated (NautilusMenuItem *item,
                          gpointer          user_data)
{
    GList *files = (GList *)user_data;
    GString *cmd = g_string_new ("zed");
    GError *error = NULL;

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
    if (!g_spawn_command_line_async (cmd->str, &error)) {
        g_warning ("Failed to launch Zed: %s", error->message);
        g_error_free (error);
    }
    g_string_free (cmd, TRUE);
}

/**
 * Creates the menu item and binds it to a callback.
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

    /* Deep copy file list to pass to the callback */
    GList *files_copy = g_list_copy_deep (files, (GCopyFunc)g_object_ref, NULL);

    /* Connect the activation signal directly to the menu item */
    g_signal_connect_data (item, "activate", G_CALLBACK (on_open_in_zed_activated),
                           files_copy, (GClosureNotify)free_file_list, 0);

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
}

/**
 * Entry point for Nautilus to list the types provided by the module.
 */
void
nautilus_module_list_types (const GType **types,
                            int          *num_types)
{
    static GType extension_types[1];

    extension_types[0] = ZED_TYPE_EXTENSION;

    *types = extension_types;
    *num_types = 1;
}

/**
 * Entry point for Nautilus to shutdown the module.
 */
void
nautilus_module_shutdown (void) {}
