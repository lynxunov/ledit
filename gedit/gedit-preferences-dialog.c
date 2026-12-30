/*
 * This file is part of gedit
 *
 * Copyright (C) 2001-2005 Paolo Maggi
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, see <http://www.gnu.org/licenses/>.
 */

#include "gedit-preferences-dialog.h"
#include "obsidianite/gedit-obs-settings.h"
#include "obsidianite/gedit-obs-fonts.h"
#include "obsidianite/gedit-obs-session.h"
#include "obsidianite/gedit-obs-theme-picker.h"
#include <glib/gi18n.h>
#include <libpeas-gtk/peas-gtk.h>
#include "gedit-settings.h"

struct _GeditPreferencesDialogPrivate
{
	/* Text Wrapping */
	GtkToggleButton *wrap_text_checkbutton;
	GtkToggleButton *split_checkbutton;
};

#define PAGE_MARGINS (12)

G_DEFINE_TYPE_WITH_PRIVATE (GeditPreferencesDialog, gedit_preferences_dialog, TEPL_TYPE_PREFS_DIALOG)

/* Prototypes */
static void wrap_mode_setting_changed_cb (GSettings              *settings,
					  const gchar            *key,
					  GeditPreferencesDialog *dialog);

/* This resets *also* the hidden GSettings keys (not exposed in the prefs
 * dialog, but available in dconf-editor for example).
 * Rationale: IF a hidden gsetting was modified, but then much later on the user
 * doesn't understand why gedit behaves "strangely" and forgot about the hidden
 * gsettings, THEN the Reset All button is a good solution for the user. (It's
 * like a "Soft Factory Reset").
 */
static void
reset_all_preferences (void)
{
	GeditSettings *settings;
	GSettings *ui_settings;

	tepl_settings_reset_all ("org.example.GeditObsidianite.preferences.editor");

	settings = _gedit_settings_get_singleton ();

	/* Not all of ui_settings, some of its keys would be better located in
	 * the "state" sub-schema.
	 */
	ui_settings = _gedit_settings_peek_ui_settings (settings);
	g_settings_reset (ui_settings, GEDIT_SETTINGS_SHOW_TABS_MODE);
	g_settings_reset (ui_settings, GEDIT_SETTINGS_STATUSBAR_VISIBLE);
	g_settings_reset (ui_settings, GEDIT_SETTINGS_THEME_VARIANT);

	/* ledit */
	{
		GSettings *obs = g_settings_new (GEDIT_OBS_SCHEMA);

		g_settings_reset (obs, GEDIT_OBS_KEY_UI_THEME);
		g_settings_reset (obs, GEDIT_OBS_KEY_RECENT_FILES_ENABLED);
		g_settings_reset (obs, GEDIT_OBS_KEY_MARKDOWN_FONT_CUSTOM);
		g_settings_reset (obs, GEDIT_OBS_KEY_MARKDOWN_FONT);
		g_settings_reset (obs, GEDIT_OBS_KEY_EDITOR_FONT_SOURCE);
		g_settings_reset (obs, GEDIT_OBS_KEY_MARKDOWN_FONT_SOURCE);
		g_settings_reset (obs, GEDIT_OBS_KEY_INTERFACE_FONT_SOURCE);
		g_settings_reset (obs, GEDIT_OBS_KEY_INTERFACE_FONT);
		g_settings_reset (obs, GEDIT_OBS_KEY_MARKDOWN_INLINE_TITLE);
		g_settings_reset (obs, GEDIT_OBS_KEY_MARKDOWN_IMAGES);
		g_settings_reset (obs, GEDIT_OBS_KEY_HIGH_CONTRAST);
		g_settings_reset (obs, GEDIT_OBS_KEY_NEW_DOC_LANGUAGE);
		g_settings_reset (obs, GEDIT_OBS_KEY_DETECT_LANGUAGE);
		g_settings_reset (obs, GEDIT_OBS_KEY_RESTORE_SESSION);
		g_settings_reset (obs, GEDIT_OBS_KEY_LARGE_THRESHOLD_BYTES);
		g_settings_reset (obs, GEDIT_OBS_KEY_LARGE_THRESHOLD_LINES);
		g_settings_reset (obs, GEDIT_OBS_KEY_LARGE_THRESHOLD_LINE_LENGTH);
		g_object_unref (obs);
	}
}

/* 1.7.0: "Forget everything now", after confirmation (D-SES-3) */
static void
forget_clicked_cb (GtkButton *button,
                   gpointer   data)
{
	GtkWidget *toplevel = gtk_widget_get_toplevel (GTK_WIDGET (button));
	GtkWidget *dialog = gtk_message_dialog_new (GTK_IS_WINDOW (toplevel) ? GTK_WINDOW (toplevel) : NULL,
	                                            GTK_DIALOG_MODAL,
	                                            GTK_MESSAGE_WARNING, GTK_BUTTONS_NONE,
	                                            "%s", _("Forget everything ledit remembers?"));

	gtk_message_dialog_format_secondary_text (GTK_MESSAGE_DIALOG (dialog), "%s",
	                                          _("The positions in documents, the recently used and closed files, "
	                                            "and the stored unsaved changes of the session are deleted now. "
	                                            "Open documents stay open; their unsaved changes are stored again "
	                                            "at their next change. This cannot be undone."));
	gtk_window_set_destroy_with_parent (GTK_WINDOW (dialog), TRUE);
	gtk_dialog_add_button (GTK_DIALOG (dialog), _("_Cancel"), GTK_RESPONSE_CANCEL);
	gtk_dialog_add_button (GTK_DIALOG (dialog), _("_Forget Everything"), GTK_RESPONSE_ACCEPT);
	gtk_style_context_add_class (gtk_widget_get_style_context (
		gtk_dialog_get_widget_for_response (GTK_DIALOG (dialog), GTK_RESPONSE_ACCEPT)), "destructive-action");
	gtk_dialog_set_default_response (GTK_DIALOG (dialog), GTK_RESPONSE_CANCEL);
	if (gtk_dialog_run (GTK_DIALOG (dialog)) == GTK_RESPONSE_ACCEPT)
	{
		gedit_obs_session_forget_all ();
	}
	gtk_widget_destroy (dialog);
}

static GtkWidget *
create_obs_privacy_component (void)
{
	GSettings *obs = g_settings_new (GEDIT_OBS_SCHEMA);
	GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
	GtkWidget *check = gtk_check_button_new_with_mnemonic (_("Remember _recently used files (local files only)"));
	GtkWidget *restore = gtk_check_button_new_with_mnemonic (_("Restore the _session: windows, tabs and unsaved changes"));
	GtkWidget *forget = gtk_button_new_with_mnemonic (_("_Forget Everything Now…"));

	g_settings_bind (obs, GEDIT_OBS_KEY_RECENT_FILES_ENABLED, check, "active", G_SETTINGS_BIND_DEFAULT);
	g_settings_bind (obs, GEDIT_OBS_KEY_RESTORE_SESSION, restore, "active", G_SETTINGS_BIND_DEFAULT);
	gtk_widget_set_tooltip_text (restore, _("Also the last 20 closed files for Reopen Closed Tab. "
	                                        "Unsaved changes are stored encrypted; the key is kept in the system keyring. "
	                                        "Without a keyring they are not stored, and closing asks as before. "
	                                        "Turned off, everything stored of the session is deleted."));
	gtk_widget_set_halign (forget, GTK_ALIGN_START);
	gtk_widget_set_tooltip_text (forget, _("Positions in documents, recently used and closed files, stored unsaved changes."));
	g_signal_connect (forget, "clicked", G_CALLBACK (forget_clicked_cb), NULL);
	gtk_container_add (GTK_CONTAINER (box), check);
	gtk_container_add (GTK_CONTAINER (box), restore);
	gtk_container_add (GTK_CONTAINER (box), forget);
	g_object_set_data_full (G_OBJECT (box), "obs-settings", obs, g_object_unref);
	gtk_widget_show_all (box);
	return box;
}

/* ledit 1.7.0: the editor, Markdown and interface fonts (D-FONT-2). Each
 * has its own font, the system's, or follows another; choices that would
 * close a circle are greyed out. Each row of a menu is drawn in the font it
 * stands for. */
enum { FONT_COL_ID, FONT_COL_LABEL, FONT_COL_SENSITIVE, FONT_COL_FAMILY, FONT_N_COLS };

typedef struct
{
	GeditObsFontOption option;
	GtkWidget *combo;
	GtkWidget *button;
	GtkListStore *store;
	gulong changed_id;
} FontRow;

static const gchar *
font_option_label (GeditObsFontOption o)
{
	switch (o)
	{
		case GEDIT_OBS_FONT_EDITOR:
			return _("= Editor font");
		case GEDIT_OBS_FONT_MARKDOWN:
			return _("= Markdown font");
		case GEDIT_OBS_FONT_INTERFACE:
		case GEDIT_OBS_N_FONTS:
		default:
			return _("= Interface font");
	}
}

static gchar *
font_family_of (const gchar *font)
{
	PangoFontDescription *d = pango_font_description_from_string (font != NULL ? font : "");
	const gchar *f = pango_font_description_get_family (d);
	gchar *family = g_strdup (f != NULL ? f : "Sans");

	pango_font_description_free (d);
	return family;
}

static void
font_row_refresh (FontRow *row)
{
	const gchar *src = gedit_obs_fonts_get_source (row->option);
	GtkTreeIter iter;
	gboolean valid;

	g_signal_handler_block (row->combo, row->changed_id);
	valid = gtk_tree_model_get_iter_first (GTK_TREE_MODEL (row->store), &iter);
	while (valid)
	{
		gchar *id = NULL;
		gint target;
		gchar *font;
		gchar *family;

		gtk_tree_model_get (GTK_TREE_MODEL (row->store), &iter, FONT_COL_ID, &id, -1);
		target = gedit_obs_fonts_option_from_name (id);
		font = gedit_obs_fonts_font_for_source (row->option, id);
		family = font_family_of (font);
		gtk_list_store_set (row->store, &iter,
		                    FONT_COL_SENSITIVE, target < 0 ||
		                                        gedit_obs_fonts_can_follow (row->option, (GeditObsFontOption) target),
		                    FONT_COL_FAMILY, family,
		                    -1);
		g_free (family);
		g_free (font);
		g_free (id);
		valid = gtk_tree_model_iter_next (GTK_TREE_MODEL (row->store), &iter);
	}
	gtk_combo_box_set_active_id (GTK_COMBO_BOX (row->combo), src);
	gtk_widget_set_sensitive (row->button, g_strcmp0 (src, GEDIT_OBS_FONT_SOURCE_CUSTOM) == 0);
	g_signal_handler_unblock (row->combo, row->changed_id);
}

static void
font_row_changed_cb (GtkComboBox *combo,
                     FontRow     *row)
{
	const gchar *id = gtk_combo_box_get_active_id (combo);
	gint target = gedit_obs_fonts_option_from_name (id);
	GSettings *obs;

	if (id == NULL ||
	    (target >= 0 && !gedit_obs_fonts_can_follow (row->option, (GeditObsFontOption) target)))
	{
		font_row_refresh (row);
		return;
	}
	obs = g_settings_new (GEDIT_OBS_SCHEMA);
	g_settings_set_string (obs, gedit_obs_fonts_source_key (row->option), id);
	g_object_unref (obs);
}

static void
font_rows_fonts_changed_cb (GeditObsFonts *fonts,
                            GPtrArray     *rows)
{
	guint i;

	for (i = 0; i < rows->len; i++)
	{
		font_row_refresh (g_ptr_array_index (rows, i));
	}
}

static void
font_rows_destroy_cb (GtkWidget *component,
                      GPtrArray *rows)
{
	g_signal_handlers_disconnect_by_data (gedit_obs_fonts_get_default (), rows);
}

static void
font_row_free (gpointer data)
{
	FontRow *row = data;

	g_object_unref (row->store);
	g_free (row);
}

static GtkWidget *
create_obs_fonts_component (void)
{
	static const gchar *const own[] = {
		GEDIT_OBS_FONT_SOURCE_CUSTOM, GEDIT_OBS_FONT_SOURCE_SYSTEM,
	};
	GSettings *obs = g_settings_new (GEDIT_OBS_SCHEMA);
	GSettings *editor = g_settings_new ("org.example.GeditObsidianite.preferences.editor");
	GtkGrid *grid = GTK_GRID (gtk_grid_new ());
	GPtrArray *rows = g_ptr_array_new_with_free_func (font_row_free);
	gint o;

	/* the bundled fonts must be known before the font buttons look up
	 * their families */
	(void) gedit_obs_fonts_get_default ();
	gtk_grid_set_row_spacing (grid, 6);
	gtk_grid_set_column_spacing (grid, 12);

	for (o = 0; o < GEDIT_OBS_N_FONTS; o++)
	{
		static const gchar *const labels[] = {
			N_("_Editor font:"), N_("_Markdown font:"), N_("_Interface font:"),
		};
		static const gchar *const tips[] = {
			N_("The font of the text you edit. Code in Markdown uses it too when it is monospaced."),
			N_("The font of the rendered Markdown. Its source keeps the editor font."),
			N_("The font of menus, dialogs and tabs."),
		};
		FontRow *row = g_new0 (FontRow, 1);
		GtkWidget *label = gtk_label_new_with_mnemonic (_(labels[o]));
		GtkCellRenderer *cell = gtk_cell_renderer_text_new ();
		GtkTreeIter iter;
		gint i;

		row->option = (GeditObsFontOption) o;
		row->store = gtk_list_store_new (FONT_N_COLS, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_BOOLEAN, G_TYPE_STRING);
		gtk_list_store_insert_with_values (row->store, &iter, -1,
		                                   FONT_COL_ID, own[0], FONT_COL_LABEL, _("Own font"),
		                                   FONT_COL_SENSITIVE, TRUE, -1);
		gtk_list_store_insert_with_values (row->store, &iter, -1,
		                                   FONT_COL_ID, own[1], FONT_COL_LABEL, _("System font"),
		                                   FONT_COL_SENSITIVE, TRUE, -1);
		for (i = 0; i < GEDIT_OBS_N_FONTS; i++)
		{
			static const gchar *const names[] = {
				GEDIT_OBS_FONT_SOURCE_EDITOR, GEDIT_OBS_FONT_SOURCE_MARKDOWN, GEDIT_OBS_FONT_SOURCE_INTERFACE,
			};

			if (i != o)
			{
				gtk_list_store_insert_with_values (row->store, &iter, -1,
				                                   FONT_COL_ID, names[i],
				                                   FONT_COL_LABEL, font_option_label ((GeditObsFontOption) i),
				                                   FONT_COL_SENSITIVE, TRUE, -1);
			}
		}
		row->combo = gtk_combo_box_new_with_model (GTK_TREE_MODEL (row->store));
		gtk_combo_box_set_id_column (GTK_COMBO_BOX (row->combo), FONT_COL_ID);
		gtk_cell_layout_pack_start (GTK_CELL_LAYOUT (row->combo), cell, TRUE);
		gtk_cell_layout_set_attributes (GTK_CELL_LAYOUT (row->combo), cell,
		                                "text", FONT_COL_LABEL,
		                                "sensitive", FONT_COL_SENSITIVE,
		                                "family", FONT_COL_FAMILY,
		                                NULL);
		gtk_widget_set_tooltip_text (row->combo, _(tips[o]));
		gtk_label_set_mnemonic_widget (GTK_LABEL (label), row->combo);
		gtk_widget_set_halign (label, GTK_ALIGN_START);

		row->button = gtk_font_button_new ();
		gtk_font_button_set_use_font (GTK_FONT_BUTTON (row->button), TRUE);
		gtk_widget_set_hexpand (row->button, TRUE);
		if (o == GEDIT_OBS_FONT_EDITOR)
		{
			g_settings_bind (editor, "editor-font", row->button, "font", G_SETTINGS_BIND_DEFAULT);
		}
		else
		{
			g_settings_bind (obs, o == GEDIT_OBS_FONT_MARKDOWN ? GEDIT_OBS_KEY_MARKDOWN_FONT : GEDIT_OBS_KEY_INTERFACE_FONT,
			                 row->button, "font", G_SETTINGS_BIND_DEFAULT);
		}

		gtk_grid_attach (grid, label, 0, o, 1, 1);
		gtk_grid_attach (grid, row->combo, 1, o, 1, 1);
		gtk_grid_attach (grid, row->button, 2, o, 1, 1);
		row->changed_id = g_signal_connect (row->combo, "changed", G_CALLBACK (font_row_changed_cb), row);
		g_ptr_array_add (rows, row);
		font_row_refresh (row);
	}

	g_signal_connect (gedit_obs_fonts_get_default (), "changed", G_CALLBACK (font_rows_fonts_changed_cb), rows);
	g_signal_connect (grid, "destroy", G_CALLBACK (font_rows_destroy_cb), rows);
	g_object_set_data_full (G_OBJECT (grid), "obs-font-rows", rows, (GDestroyNotify) g_ptr_array_unref);
	g_object_set_data_full (G_OBJECT (grid), "obs-settings", obs, g_object_unref);
	g_object_set_data_full (G_OBJECT (grid), "obs-editor-settings", editor, g_object_unref);
	gtk_widget_show_all (GTK_WIDGET (grid));
	return GTK_WIDGET (grid);
}

/* ledit: the options of the rendered Markdown */
static GtkWidget *
create_obs_markdown_component (void)
{
	GSettings *obs = g_settings_new (GEDIT_OBS_SCHEMA);
	GtkGrid *component = GTK_GRID (gtk_grid_new ());
	GtkWidget *title;
	GtkWidget *images;
	GtkWidget *contrast;

	gtk_orientable_set_orientation (GTK_ORIENTABLE (component), GTK_ORIENTATION_VERTICAL);
	gtk_grid_set_row_spacing (component, 6);

	title = gtk_check_button_new_with_mnemonic (_("Show the file name as _title"));
	g_settings_bind (obs, GEDIT_OBS_KEY_MARKDOWN_INLINE_TITLE, title, "active", G_SETTINGS_BIND_DEFAULT);
	gtk_container_add (GTK_CONTAINER (component), title);

	images = gtk_check_button_new_with_mnemonic (_("Show _local images (remote images are never downloaded)"));
	g_settings_bind (obs, GEDIT_OBS_KEY_MARKDOWN_IMAGES, images, "active", G_SETTINGS_BIND_DEFAULT);
	gtk_container_add (GTK_CONTAINER (component), images);

	contrast = gtk_check_button_new_with_mnemonic (_("_High contrast (Obsidianite: brighter text, markup and borders)"));
	g_settings_bind (obs, GEDIT_OBS_KEY_HIGH_CONTRAST, contrast, "active", G_SETTINGS_BIND_DEFAULT);
	gtk_container_add (GTK_CONTAINER (component), contrast);

	g_object_set_data_full (G_OBJECT (component), "obs-settings", obs, g_object_unref);
	gtk_widget_show_all (GTK_WIDGET (component));
	return tepl_utils_get_titled_component (_("Markdown Preview"), GTK_WIDGET (component));
}

static void
gedit_preferences_dialog_class_init (GeditPreferencesDialogClass *klass)
{
}

static GtkGrid *
create_simple_grid_for_component (void)
{
	GtkGrid *component;

	component = GTK_GRID (gtk_grid_new ());
	gtk_orientable_set_orientation (GTK_ORIENTABLE (component), GTK_ORIENTATION_VERTICAL);

	/* To space out individual config widgets */
	gtk_grid_set_row_spacing (component, 6);

	return component;
}

static GtkGrid *
create_simple_grid_for_page (void)
{
	GtkGrid *page_vgrid;

	page_vgrid = GTK_GRID (gtk_grid_new ());
	gtk_orientable_set_orientation (GTK_ORIENTABLE (page_vgrid), GTK_ORIENTATION_VERTICAL);

	/* To space out components */
	gtk_grid_set_row_spacing (page_vgrid, 18);

	g_object_set (page_vgrid,
		      "margin", PAGE_MARGINS,
		      NULL);

	return page_vgrid;
}

static GtkWidget *
create_tab_stops_component (GSettings *editor_settings)
{
	GtkGrid *component;

	component = create_simple_grid_for_component ();

	gtk_container_add (GTK_CONTAINER (component),
			   tepl_prefs_create_tab_width_spinbutton (editor_settings,
								   GEDIT_SETTINGS_TABS_SIZE));
	gtk_container_add (GTK_CONTAINER (component),
			   tepl_prefs_create_checkbutton_simple (editor_settings,
								 GEDIT_SETTINGS_INSERT_SPACES,
								 _("Insert _spaces instead of tabs")));
	gtk_container_add (GTK_CONTAINER (component),
			   tepl_prefs_create_checkbutton_simple (editor_settings,
								 GEDIT_SETTINGS_AUTO_INDENT,
								 _("Automatic _indentation")));

	return tepl_utils_get_titled_component (_("Tab Stops"), GTK_WIDGET (component));
}

static void
set_spin_name (GtkWidget   *w,
               const gchar *name)
{
	AtkObject *acc = gtk_widget_get_accessible (w);

	if (acc != NULL)
	{
		atk_object_set_name (acc, name);
	}
}

/* 1.6.0: the type new documents start with */
static gint
compare_lang_names (gconstpointer a,
                    gconstpointer b)
{
	return g_utf8_collate (gtk_source_language_get_name (*(GtkSourceLanguage **) a),
	                       gtk_source_language_get_name (*(GtkSourceLanguage **) b));
}

static GtkWidget *
create_obs_new_document_component (void)
{
	GSettings *obs = g_settings_new (GEDIT_OBS_SCHEMA);
	GtkSourceLanguageManager *lm = gtk_source_language_manager_get_default ();
	const gchar * const *ids = gtk_source_language_manager_get_language_ids (lm);
	GtkGrid *grid = GTK_GRID (gtk_grid_new ());
	GtkWidget *label = gtk_label_new_with_mnemonic (_("_Type of new documents:"));
	GtkWidget *combo = gtk_combo_box_text_new ();
	GPtrArray *langs = g_ptr_array_new ();
	guint i;

	gtk_grid_set_column_spacing (grid, 12);
	gtk_combo_box_text_append (GTK_COMBO_BOX_TEXT (combo), "", _("Plain Text"));
	if (gtk_source_language_manager_get_language (lm, "markdown") != NULL)
	{
		gtk_combo_box_text_append (GTK_COMBO_BOX_TEXT (combo), "markdown", _("Markdown"));
	}
	for (i = 0; ids != NULL && ids[i] != NULL; i++)
	{
		GtkSourceLanguage *l = gtk_source_language_manager_get_language (lm, ids[i]);

		if (l != NULL && !gtk_source_language_get_hidden (l) && !g_str_equal (ids[i], "markdown"))
		{
			g_ptr_array_add (langs, l);
		}
	}
	g_ptr_array_sort (langs, compare_lang_names);
	for (i = 0; i < langs->len; i++)
	{
		GtkSourceLanguage *l = g_ptr_array_index (langs, i);
		gchar *text = g_strdup_printf ("%s (%s)", gtk_source_language_get_name (l),
		                               gtk_source_language_get_section (l));

		gtk_combo_box_text_append (GTK_COMBO_BOX_TEXT (combo), gtk_source_language_get_id (l), text);
		g_free (text);
	}
	g_ptr_array_free (langs, TRUE);
	gtk_combo_box_set_wrap_width (GTK_COMBO_BOX (combo), 0);
	gtk_widget_set_tooltip_text (combo, _("Opened files take the type of their name and content. "
	                                      "Change the type of one document with the language button in the status bar."));
	gtk_label_set_mnemonic_widget (GTK_LABEL (label), combo);
	g_settings_bind (obs, GEDIT_OBS_KEY_NEW_DOC_LANGUAGE, combo, "active-id", G_SETTINGS_BIND_DEFAULT);
	/* an unknown id (language removed): show plain text */
	if (gtk_combo_box_get_active_id (GTK_COMBO_BOX (combo)) == NULL)
	{
		gtk_combo_box_set_active (GTK_COMBO_BOX (combo), 0);
	}
	gtk_grid_set_row_spacing (grid, 6);
	gtk_grid_attach (grid, label, 0, 0, 1, 1);
	gtk_grid_attach (grid, combo, 1, 0, 1, 1);
	/* 1.7.0: the type detection (D-DET-1) */
	{
		GtkWidget *detect = gtk_check_button_new_with_mnemonic (_("_Detect the type while writing (documents without a file)"));

		gtk_widget_set_tooltip_text (detect, _("After a paste or a short pause, the type is set when the text clearly shows it. "
		                                       "Never once you chose a type for the document; Undo in the message counts as your choice."));
		g_settings_bind (obs, GEDIT_OBS_KEY_DETECT_LANGUAGE, detect, "active", G_SETTINGS_BIND_DEFAULT);
		gtk_grid_attach (grid, detect, 0, 1, 2, 1);
	}
	g_object_set_data_full (G_OBJECT (grid), "obs-settings", obs, g_object_unref);
	gtk_widget_show_all (GTK_WIDGET (grid));
	return tepl_utils_get_titled_component (_("New Documents"), GTK_WIDGET (grid));
}

/* 1.6.0: when files open in the fast read-only viewer */
static gboolean
mib_get (GValue *value, GVariant *variant, gpointer data)
{
	g_value_set_double (value, (gdouble) (g_variant_get_uint64 (variant) >> 20));
	return TRUE;
}

static GVariant *
mib_set (const GValue *value, const GVariantType *type, gpointer data)
{
	return g_variant_new_uint64 ((guint64) g_value_get_double (value) << 20);
}

static gboolean
u64_get (GValue *value, GVariant *variant, gpointer data)
{
	g_value_set_double (value, (gdouble) g_variant_get_uint64 (variant));
	return TRUE;
}

static GVariant *
u64_set (const GValue *value, const GVariantType *type, gpointer data)
{
	return g_variant_new_uint64 ((guint64) g_value_get_double (value));
}

static GtkWidget *
create_obs_large_files_component (void)
{
	GSettings *obs = g_settings_new (GEDIT_OBS_SCHEMA);
	GtkGrid *grid = GTK_GRID (gtk_grid_new ());
	GtkWidget *l1 = gtk_label_new_with_mnemonic (_("Open files of at least"));
	GtkWidget *mb = gtk_spin_button_new_with_range (0, 1 << 20, 1);
	GtkWidget *l2 = gtk_label_new_with_mnemonic (_("MiB _or"));
	GtkWidget *lines = gtk_spin_button_new_with_range (0, 1e9, 10000);
	GtkWidget *l3 = gtk_label_new (_("lines in the fast read-only viewer"));
	/* 1.7.1 (D-LAZY-9): also files with very long lines (minified code) */
	GtkWidget *l4 = gtk_label_new (_("or files with lines of at least"));
	GtkWidget *len = gtk_spin_button_new_with_range (0, 1e9, 1000);
	GtkWidget *l5 = gtk_label_new (_("characters (minified code)"));
	GtkWidget *hint = gtk_label_new (_("It opens files of any size at once; select, copy, search and go to a line as usual. "
	                                   "Editing needs “Open Editable Copy”, or “Open Formatted Copy” for minified "
	                                   "JSON, JavaScript and CSS. 0 turns a limit off."));

	gtk_grid_set_column_spacing (grid, 6);
	gtk_grid_set_row_spacing (grid, 6);
	gtk_entry_set_width_chars (GTK_ENTRY (mb), 5);
	gtk_entry_set_width_chars (GTK_ENTRY (lines), 8);
	gtk_entry_set_width_chars (GTK_ENTRY (len), 8);
	gtk_widget_set_halign (l4, GTK_ALIGN_START);
	gtk_widget_set_halign (l5, GTK_ALIGN_START);
	gtk_label_set_mnemonic_widget (GTK_LABEL (l2), lines);
	gtk_label_set_xalign (GTK_LABEL (hint), 0);
	gtk_label_set_line_wrap (GTK_LABEL (hint), TRUE);
	gtk_label_set_max_width_chars (GTK_LABEL (hint), 60);
	gtk_style_context_add_class (gtk_widget_get_style_context (hint), "dim-label");
	g_settings_bind_with_mapping (obs, GEDIT_OBS_KEY_LARGE_THRESHOLD_BYTES, mb, "value", G_SETTINGS_BIND_DEFAULT,
	                              mib_get, mib_set, NULL, NULL);
	g_settings_bind_with_mapping (obs, GEDIT_OBS_KEY_LARGE_THRESHOLD_LINES, lines, "value", G_SETTINGS_BIND_DEFAULT,
	                              u64_get, u64_set, NULL, NULL);
	set_spin_name (mb, _("Large file size in MiB"));
	set_spin_name (lines, _("Large file line count"));
	g_settings_bind_with_mapping (obs, GEDIT_OBS_KEY_LARGE_THRESHOLD_LINE_LENGTH, len, "value", G_SETTINGS_BIND_DEFAULT,
	                              u64_get, u64_set, NULL, NULL);
	set_spin_name (len, _("Line length of files with very long lines"));
	gtk_grid_attach (grid, l1, 0, 0, 1, 1);
	gtk_grid_attach (grid, mb, 1, 0, 1, 1);
	gtk_grid_attach (grid, l2, 2, 0, 1, 1);
	gtk_grid_attach (grid, lines, 3, 0, 1, 1);
	gtk_grid_attach (grid, l3, 4, 0, 1, 1);
	gtk_grid_attach (grid, l4, 0, 1, 3, 1);
	gtk_grid_attach (grid, len, 3, 1, 1, 1);
	gtk_grid_attach (grid, l5, 4, 1, 1, 1);
	gtk_grid_attach (grid, hint, 0, 2, 5, 1);
	g_object_set_data_full (G_OBJECT (grid), "obs-settings", obs, g_object_unref);
	gtk_widget_show_all (GTK_WIDGET (grid));
	return tepl_utils_get_titled_component (_("Large Files"), GTK_WIDGET (grid));
}

static GtkWidget *
create_editor_page (void)
{
	GeditSettings *settings;
	GSettings *editor_settings;
	GtkGrid *editor_page_vgrid;

	settings = _gedit_settings_get_singleton ();
	editor_settings = _gedit_settings_peek_editor_settings (settings);

	editor_page_vgrid = create_simple_grid_for_page ();

	gtk_container_add (GTK_CONTAINER (editor_page_vgrid),
			   create_tab_stops_component (editor_settings));
	gtk_container_add (GTK_CONTAINER (editor_page_vgrid),
			   tepl_prefs_create_files_component (editor_settings,
							      GEDIT_SETTINGS_CREATE_BACKUP_COPY,
							      GEDIT_SETTINGS_AUTO_SAVE,
							      GEDIT_SETTINGS_AUTO_SAVE_INTERVAL));
	gtk_container_add (GTK_CONTAINER (editor_page_vgrid), create_obs_new_document_component ());
	gtk_container_add (GTK_CONTAINER (editor_page_vgrid), create_obs_large_files_component ());

	return GTK_WIDGET (editor_page_vgrid);
}

static void
wrap_mode_checkbutton_toggled_cb (GtkToggleButton        *button,
				  GeditPreferencesDialog *dialog)
{
	GeditSettings *settings;
	GSettings *editor_settings;
	GtkWrapMode mode;

	settings = _gedit_settings_get_singleton ();
	editor_settings = _gedit_settings_peek_editor_settings (settings);

	g_signal_handlers_block_by_func (editor_settings,
					 wrap_mode_setting_changed_cb,
					 dialog);

	if (!gtk_toggle_button_get_active (dialog->priv->wrap_text_checkbutton))
	{
		mode = GTK_WRAP_NONE;
	}
	else
	{
		if (gtk_toggle_button_get_active (dialog->priv->split_checkbutton))
		{
			mode = GTK_WRAP_WORD;
		}
		else
		{
			mode = GTK_WRAP_CHAR;
		}

		g_settings_set_enum (editor_settings,
				     GEDIT_SETTINGS_WRAP_LAST_SPLIT_MODE,
				     mode);
	}

	g_settings_set_enum (editor_settings,
			     GEDIT_SETTINGS_WRAP_MODE,
			     mode);

	g_signal_handlers_unblock_by_func (editor_settings,
					   wrap_mode_setting_changed_cb,
					   dialog);
}

static void
update_text_wrapping_state (GeditPreferencesDialog *dialog)
{
	GeditSettings *settings;
	GSettings *editor_settings;
	GtkWrapMode wrap_mode;
	GtkWrapMode last_split_mode;

	settings = _gedit_settings_get_singleton ();
	editor_settings = _gedit_settings_peek_editor_settings (settings);

	g_signal_handlers_block_by_func (dialog->priv->wrap_text_checkbutton,
					 wrap_mode_checkbutton_toggled_cb,
					 dialog);
	g_signal_handlers_block_by_func (dialog->priv->split_checkbutton,
					 wrap_mode_checkbutton_toggled_cb,
					 dialog);
	g_signal_handlers_block_by_func (editor_settings,
					 wrap_mode_setting_changed_cb,
					 dialog);

	wrap_mode = g_settings_get_enum (editor_settings, GEDIT_SETTINGS_WRAP_MODE);

	switch (wrap_mode)
	{
		case GTK_WRAP_WORD:
			gtk_toggle_button_set_active (dialog->priv->wrap_text_checkbutton, TRUE);
			gtk_toggle_button_set_active (dialog->priv->split_checkbutton, TRUE);

			g_settings_set_enum (editor_settings,
					     GEDIT_SETTINGS_WRAP_LAST_SPLIT_MODE,
					     GTK_WRAP_WORD);
			break;

		case GTK_WRAP_CHAR:
			gtk_toggle_button_set_active (dialog->priv->wrap_text_checkbutton, TRUE);
			gtk_toggle_button_set_active (dialog->priv->split_checkbutton, FALSE);

			g_settings_set_enum (editor_settings,
					     GEDIT_SETTINGS_WRAP_LAST_SPLIT_MODE,
					     GTK_WRAP_CHAR);
			break;

		default:
			last_split_mode = g_settings_get_enum (editor_settings,
							       GEDIT_SETTINGS_WRAP_LAST_SPLIT_MODE);

			gtk_toggle_button_set_active (dialog->priv->wrap_text_checkbutton, FALSE);
			gtk_toggle_button_set_active (dialog->priv->split_checkbutton,
						      last_split_mode == GTK_WRAP_WORD);
			break;
	}

	g_signal_handlers_unblock_by_func (dialog->priv->wrap_text_checkbutton,
					   wrap_mode_checkbutton_toggled_cb,
					   dialog);
	g_signal_handlers_unblock_by_func (dialog->priv->split_checkbutton,
					   wrap_mode_checkbutton_toggled_cb,
					   dialog);
	g_signal_handlers_unblock_by_func (editor_settings,
					   wrap_mode_setting_changed_cb,
					   dialog);
}

static void
wrap_mode_setting_changed_cb (GSettings              *settings,
			      const gchar            *key,
			      GeditPreferencesDialog *dialog)
{
	update_text_wrapping_state (dialog);
}

static GtkWidget *
create_text_wrapping_component (GeditPreferencesDialog *dialog,
				GSettings              *editor_settings)
{
	GtkGrid *component;

	g_assert (dialog->priv->wrap_text_checkbutton == NULL);
	g_assert (dialog->priv->split_checkbutton == NULL);

	dialog->priv->wrap_text_checkbutton =
		GTK_TOGGLE_BUTTON (gtk_check_button_new_with_mnemonic (_("Enable text _wrapping")));
	dialog->priv->split_checkbutton =
		GTK_TOGGLE_BUTTON (gtk_check_button_new_with_mnemonic (_("Do not _split words over two lines")));

	component = create_simple_grid_for_component ();
	gtk_container_add (GTK_CONTAINER (component), GTK_WIDGET (dialog->priv->wrap_text_checkbutton));
	gtk_container_add (GTK_CONTAINER (component), GTK_WIDGET (dialog->priv->split_checkbutton));

	/* FIXME: This is a bit convoluted code. Perhaps rework it by changing
	 * the gschema, to have keys that can be directly bound with
	 * g_settings_bind().
	 */

	g_signal_connect_object (dialog->priv->wrap_text_checkbutton,
				 "toggled",
				 G_CALLBACK (wrap_mode_checkbutton_toggled_cb),
				 dialog,
				 G_CONNECT_DEFAULT);

	g_signal_connect_object (dialog->priv->split_checkbutton,
				 "toggled",
				 G_CALLBACK (wrap_mode_checkbutton_toggled_cb),
				 dialog,
				 G_CONNECT_DEFAULT);

	g_signal_connect_object (editor_settings,
				 "changed::" GEDIT_SETTINGS_WRAP_MODE,
				 G_CALLBACK (wrap_mode_setting_changed_cb),
				 dialog,
				 G_CONNECT_DEFAULT);

	g_signal_connect_object (editor_settings,
				 "changed::" GEDIT_SETTINGS_WRAP_LAST_SPLIT_MODE,
				 G_CALLBACK (wrap_mode_setting_changed_cb),
				 dialog,
				 G_CONNECT_DEFAULT);

	g_object_bind_property (dialog->priv->wrap_text_checkbutton, "active",
				dialog->priv->split_checkbutton, "sensitive",
				G_BINDING_DEFAULT | G_BINDING_SYNC_CREATE);

	g_object_bind_property (dialog->priv->wrap_text_checkbutton, "active",
				dialog->priv->split_checkbutton, "inconsistent",
				G_BINDING_DEFAULT | G_BINDING_SYNC_CREATE | G_BINDING_INVERT_BOOLEAN);

	update_text_wrapping_state (dialog);

	return tepl_utils_get_titled_component (_("Text Wrapping"), GTK_WIDGET (component));
}

static void
obs_name_spin_buttons_cb (GtkWidget *widget,
                          gpointer   name)
{
	if (GTK_IS_SPIN_BUTTON (widget))
	{
		AtkObject *acc = gtk_widget_get_accessible (widget);

		if (acc != NULL && (atk_object_get_name (acc) == NULL || atk_object_get_name (acc)[0] == '\0'))
		{
			atk_object_set_name (acc, name);
		}
	}
	else if (GTK_IS_CONTAINER (widget))
	{
		gtk_container_forall (GTK_CONTAINER (widget), obs_name_spin_buttons_cb, name);
	}
}

static void
obs_name_spin_buttons (GtkWidget   *widget,
                       const gchar *name)
{
	obs_name_spin_buttons_cb (widget, (gpointer) name);
}

static GtkWidget *
create_view_page (GeditPreferencesDialog *dialog)
{
	GeditSettings *settings;
	GSettings *ui_settings;
	GSettings *editor_settings;
	GtkGrid *view_page_vgrid;
	GtkGrid *misc_items_vgrid;
	GtkWidget *right_margin;

	settings = _gedit_settings_get_singleton ();
	ui_settings = _gedit_settings_peek_ui_settings (settings);
	editor_settings = _gedit_settings_peek_editor_settings (settings);

	view_page_vgrid = create_simple_grid_for_page ();

	/* Misc items */
	misc_items_vgrid = create_simple_grid_for_component ();
	gtk_container_add (GTK_CONTAINER (misc_items_vgrid),
			   tepl_prefs_create_display_line_numbers_checkbutton (editor_settings,
									       GEDIT_SETTINGS_DISPLAY_LINE_NUMBERS));
	right_margin = tepl_prefs_create_right_margin_component (editor_settings,
								 GEDIT_SETTINGS_DISPLAY_RIGHT_MARGIN,
								 GEDIT_SETTINGS_RIGHT_MARGIN_POSITION);
	/* ledit: Tepl's spin button has no accessible name (found
	 * by the AT-SPI audit, tests/ux) */
	obs_name_spin_buttons (right_margin, _("Right margin position"));
	gtk_container_add (GTK_CONTAINER (misc_items_vgrid), right_margin);
	gtk_container_add (GTK_CONTAINER (misc_items_vgrid),
			   tepl_prefs_create_display_statusbar_checkbutton (ui_settings,
									    GEDIT_SETTINGS_STATUSBAR_VISIBLE));
	gtk_container_add (GTK_CONTAINER (misc_items_vgrid),
			   create_obs_privacy_component ());

	/* Pack the components */
	gtk_container_add (GTK_CONTAINER (view_page_vgrid),
			   GTK_WIDGET (misc_items_vgrid));
	gtk_container_add (GTK_CONTAINER (view_page_vgrid),
			   create_text_wrapping_component (dialog, editor_settings));
	gtk_container_add (GTK_CONTAINER (view_page_vgrid),
			   tepl_prefs_create_highlighting_component (editor_settings,
								     GEDIT_SETTINGS_HIGHLIGHT_CURRENT_LINE,
								     GEDIT_SETTINGS_BRACKET_MATCHING));

	return GTK_WIDGET (view_page_vgrid);
}

static GtkWidget *
create_font_and_colors_page (void)
{
	GtkGrid *page_vgrid;

	page_vgrid = create_simple_grid_for_page ();

	gtk_container_add (GTK_CONTAINER (page_vgrid),
			   tepl_utils_get_titled_component (_("Fonts"), create_obs_fonts_component ()));
	gtk_container_add (GTK_CONTAINER (page_vgrid), create_obs_markdown_component ());
	/* ledit: Obsidianite is one of the color schemes; choosing
	 * it applies the whole theme (D-THM-6). 1.7.0: the six themes as
	 * pictures (D-THM-11) */
	gtk_container_add (GTK_CONTAINER (page_vgrid),
			   tepl_utils_get_titled_component (_("Theme"), gedit_obs_theme_picker_new ()));
	gtk_container_add (GTK_CONTAINER (page_vgrid),
			   GTK_WIDGET (tepl_style_scheme_chooser_full_new ()));

	return GTK_WIDGET (page_vgrid);
}

static GtkWidget *
create_plugins_page (void)
{
	GtkWidget *plugin_manager;

	plugin_manager = peas_gtk_plugin_manager_new (NULL);
	gtk_widget_set_hexpand (plugin_manager, TRUE);
	gtk_widget_set_vexpand (plugin_manager, TRUE);
	g_object_set (plugin_manager,
		      "margin", PAGE_MARGINS,
		      NULL);

	return plugin_manager;
}

static GtkNotebook *
create_notebook (GeditPreferencesDialog *dialog)
{
	GtkNotebook *notebook;

	notebook = GTK_NOTEBOOK (gtk_notebook_new ());
	gtk_notebook_set_scrollable (notebook, TRUE);
	gtk_notebook_set_show_border (notebook, FALSE);

	gtk_notebook_append_page (notebook,
				  create_view_page (dialog),
				  gtk_label_new (_("View")));

	gtk_notebook_append_page (notebook,
				  create_editor_page (),
				  gtk_label_new (_("Editor")));

	gtk_notebook_append_page (notebook,
				  create_font_and_colors_page (),
				  gtk_label_new (_("Font & Colors")));

	gtk_notebook_append_page (notebook,
				  create_plugins_page (),
				  gtk_label_new (_("Plugins")));

	gtk_widget_show_all (GTK_WIDGET (notebook));
	gtk_notebook_set_current_page (notebook, 0);
	return notebook;
}

static void
reset_confirm_dialog_response_cb (GtkDialog              *confirm_dialog,
				  gint                    response_id,
				  GeditPreferencesDialog *dialog)
{
	if (response_id == GTK_RESPONSE_YES)
	{
		reset_all_preferences ();
	}

	gtk_widget_destroy (GTK_WIDGET (confirm_dialog));
}

static void
reset_button_clicked_cb (GtkButton              *reset_button,
			 GeditPreferencesDialog *dialog)
{
	GtkWidget *confirm_dialog;

	confirm_dialog = gtk_message_dialog_new (GTK_WINDOW (dialog),
						 GTK_DIALOG_MODAL |
						 GTK_DIALOG_DESTROY_WITH_PARENT,
						 GTK_MESSAGE_QUESTION,
						 GTK_BUTTONS_NONE,
						 _("Do you really want to reset all preferences?"));

	gtk_message_dialog_format_secondary_text (GTK_MESSAGE_DIALOG (confirm_dialog),
						  _("Note that plugins will not be affected."));

	gtk_dialog_add_button (GTK_DIALOG (confirm_dialog),
			       _("_Cancel"),
			       GTK_RESPONSE_CANCEL);

	gtk_dialog_add_button (GTK_DIALOG (confirm_dialog),
			       _("_Reset All"),
			       GTK_RESPONSE_YES);

	g_signal_connect_object (confirm_dialog,
				 "response",
				 G_CALLBACK (reset_confirm_dialog_response_cb),
				 dialog,
				 G_CONNECT_DEFAULT);

	gtk_widget_show_all (confirm_dialog);
}

static void
add_reset_all_button (GeditPreferencesDialog *dialog)
{
	GtkWidget *header_bar;
	GtkWidget *reset_button;

	header_bar = gtk_dialog_get_header_bar (GTK_DIALOG (dialog));
	g_return_if_fail (header_bar != NULL);

	reset_button = gtk_button_new_with_mnemonic (_("_Reset All…"));
	gtk_widget_set_tooltip_text (reset_button, _("Reset all preferences"));
	gtk_widget_show (reset_button);

	gtk_header_bar_pack_start (GTK_HEADER_BAR (header_bar), reset_button);

	g_signal_connect_object (reset_button,
				 "clicked",
				 G_CALLBACK (reset_button_clicked_cb),
				 dialog,
				 G_CONNECT_DEFAULT);
}

static void
gedit_preferences_dialog_init (GeditPreferencesDialog *dialog)
{
	GtkBox *content_area;

	dialog->priv = gedit_preferences_dialog_get_instance_private (dialog);

	content_area = GTK_BOX (gtk_dialog_get_content_area (GTK_DIALOG (dialog)));
	gtk_box_pack_start (content_area,
			    GTK_WIDGET (create_notebook (dialog)),
			    TRUE, TRUE, 0);

	add_reset_all_button (dialog);
}

/* Returns: (transfer floating) */
TeplPrefsDialog *
gedit_preferences_dialog_new (void)
{
	return g_object_new (GEDIT_TYPE_PREFERENCES_DIALOG,
			     "use-header-bar", TRUE,
			     NULL);
}
