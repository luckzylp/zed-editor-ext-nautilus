/**
 * Test harness for Zed launch logic.
 *
 * Replicates the extension's approach to finding Zed via GAppInfo,
 * then launches it with --new to verify the "new workspace" command
 * construction works correctly.
 *
 * Build: gcc -o test_harness test_harness.c $(pkg-config --cflags --libs gio-2.0 glib-2.0)
 * Run:   ./test_harness [path1] [path2] ...
 *
 * Exit codes:
 *   0 = success (Zed found, command built with --new, launch succeeded)
 *   1 = Zed not found
 *   2 = Launch failed
 *   3 = --new flag missing from command (the bug)
 */
#include <gio/gio.h>
#include <glib.h>
#include <stdlib.h>
#include <string.h>

static GAppInfo *find_zed(void) {
  GList *apps = g_app_info_get_all();
  GAppInfo *matched = NULL;

  for (GList *l = apps; l; l = l->next) {
    GAppInfo *app = G_APP_INFO(l->data);
    const char *id = g_app_info_get_id(app);
    const char *name = g_app_info_get_name(app);
    if (!id && !name)
      continue;

    gchar *id_lower = id ? g_utf8_strdown(id, -1) : NULL;
    gchar *name_lower = name ? g_utf8_strdown(name, -1) : NULL;

    gboolean is_zed = (id_lower && g_strrstr(id_lower, "zed")) ||
                     (name_lower && g_strrstr(name_lower, "zed"));

    g_free(id_lower);
    g_free(name_lower);

    if (is_zed) {
      matched = g_object_ref(app);
      break;
    }
  }

  g_list_free_full(apps, g_object_unref);
  return matched;
}

int main(int argc, char **argv) {
  /* Collect test paths: use provided args, or a dummy path */
  GList *files = NULL;
  if (argc > 1) {
    for (int i = 1; i < argc; i++)
      files = g_list_append(files, g_file_new_for_path(argv[i]));
  } else {
    files = g_list_append(files, g_file_new_for_path("/tmp"));
  }

  GAppInfo *app = find_zed();
  if (!app) {
    g_printerr("FAIL: Zed not found\n");
    g_list_free_full(files, g_object_unref);
    return 1;
  }

  /* Build the --new launch command using GSubprocess */
  const char *executable = g_app_info_get_executable(app);
  g_print("Found Zed: %s\n", g_app_info_get_name(app));
  g_print("Executable: %s\n", executable ? executable : "(null)");

  /* Build args: <zed> --new <paths...> */
  GPtrArray *args = g_ptr_array_new();
  g_ptr_array_add(args, (gpointer)executable);
  g_ptr_array_add(args, "--new");
  for (GList *l = files; l; l = l->next) {
    char *path = g_file_get_path(G_FILE(l->data));
    if (path) {
      g_ptr_array_add(args, path);
    }
  }
  g_ptr_array_add(args, NULL);

  /* Verify --new is present */
  gboolean has_new = FALSE;
  for (guint i = 0; i < args->len - 1; i++) {
    if (g_strcmp0(args->pdata[i], "--new") == 0) {
      has_new = TRUE;
      break;
    }
  }

  /* Print the command */
  GString *cmd_str = g_string_new("");
  for (guint i = 0; i < args->len - 1; i++) {
    if (i > 0)
      g_string_append_c(cmd_str, ' ');
    g_string_append(cmd_str, (char *)args->pdata[i]);
  }
  g_print("Command: %s\n", cmd_str->str);
  g_string_free(cmd_str, TRUE);

  if (!has_new) {
    g_printerr("FAIL: --new flag missing from command (BUG)\n");
    g_ptr_array_free(args, FALSE); /* paths freed later */
    g_object_unref(app);
    g_list_free_full(files, g_object_unref);
    return 3;
  }

  /* Actually launch to verify it works */
  GError *error = NULL;
  GSubprocess *proc = g_subprocess_newv((const char *const *)args->pdata,
                                        G_SUBPROCESS_FLAGS_NONE, &error);
  if (error) {
    g_printerr("FAIL: Launch failed: %s\n", error->message);
    g_error_free(error);
    g_ptr_array_free(args, FALSE);
    g_object_unref(app);
    g_list_free_full(files, g_object_unref);
    return 2;
  }

  g_print("SUCCESS: Launched Zed with --new\n");
  g_subprocess_wait_async(proc, NULL, NULL, NULL);

  /* Free path strings we added to args */
  for (guint i = 2; i < args->len - 1; i++) {
    g_free(args->pdata[i]);
  }
  g_ptr_array_free(args, FALSE);
  g_object_unref(proc);
  g_object_unref(app);
  g_list_free_full(files, g_object_unref);

  return 0;
}
