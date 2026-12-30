/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The fonts of the editor, the Markdown preview and the interface (D-FONT-2).
 *
 * Each option has a source key: "custom" (its own font key), "system" (the
 * desktop's font) or the name of another option it follows. Following is
 * resolved here; a chain that comes back to where it started is a cycle and
 * the option uses its default font then. The editor font is handed to Tepl
 * through a memory-backed GSettings that holds the resolved font, so Tepl's
 * own code (CSS of the views, "font-changed") keeps working unchanged.
 */

#include "config.h"

#define G_SETTINGS_ENABLE_BACKEND
#include <gio/gsettingsbackend.h>
#include "gedit-obs-fonts.h"
#include "gedit-obs-settings.h"

#include <string.h>
#include <gtk/gtk.h>
#include <pango/pangocairo.h>
#include <pango/pangofc-fontmap.h>
#include <fontconfig/fontconfig.h>

#define EDITOR_SCHEMA            "org.example.GeditObsidianite.preferences.editor"
#define KEY_USE_DEFAULT_FONT     "use-default-font"
#define KEY_EDITOR_FONT          "editor-font"
#define DESKTOP_SCHEMA           "org.gnome.desktop.interface"

struct _GeditObsFonts
{
	GObject parent;

	GSettings *obs;
	GSettings *editor;
	GSettings *desktop;      /* NULL without the GNOME schema */
	GSettings *tepl_editor;  /* memory backend, the resolved editor font */

	gchar *resolved[GEDIT_OBS_N_FONTS];
	gchar *code_family;
	gchar *system_ui;        /* gtk-font-name before ledit set its own */
	gchar *ui_applied;       /* what ledit set as gtk-font-name */
	gboolean ui_overridden;
};

enum { SIGNAL_CHANGED, N_SIGNALS };
static guint signals[N_SIGNALS];

G_DEFINE_TYPE (GeditObsFonts, gedit_obs_fonts, G_TYPE_OBJECT)

static const gchar *const option_names[GEDIT_OBS_N_FONTS] = {
	GEDIT_OBS_FONT_SOURCE_EDITOR,
	GEDIT_OBS_FONT_SOURCE_MARKDOWN,
	GEDIT_OBS_FONT_SOURCE_INTERFACE,
};

static const gchar *const source_keys[GEDIT_OBS_N_FONTS] = {
	GEDIT_OBS_KEY_EDITOR_FONT_SOURCE,
	GEDIT_OBS_KEY_MARKDOWN_FONT_SOURCE,
	GEDIT_OBS_KEY_INTERFACE_FONT_SOURCE,
};

/* The defaults of the font keys, also used for a cycle. */
static const gchar *const default_fonts[GEDIT_OBS_N_FONTS] = {
	"JetBrains Mono 11",
	"Lexend 13.5",
	"Rubik 10.5",
};

/* The text fonts, loaded at start-up (about 2 ms, D-FONT-2); KaTeX's 20
 * files only with the first formula. */
static const gchar *const text_font_files[] = {
	"JetBrainsMono-VariableFont_wght.ttf",
	"JetBrainsMono-Italic-VariableFont_wght.ttf",
	"Lexend-VariableFont_wght.ttf",
	"FiraCode-VariableFont_wght.ttf",
	"Roboto-VariableFont_wdth-wght.ttf",
	"Roboto-Italic-VariableFont_wdth-wght.ttf",
	"RobotoSlab-VariableFont_wght.ttf",
	"Rubik-VariableFont_wght.ttf",
	"Rubik-Italic-VariableFont_wght.ttf",
};

static const gchar *
fonts_dir (void)
{
	const gchar *dir = g_getenv ("GEDIT_OBSIDIANITE_FONTS_DIR");

	return dir != NULL && g_path_is_absolute (dir) ? dir : GEDIT_OBS_FONTS_DIR;
}

static void
font_map_changed (void)
{
	PangoFontMap *map = pango_cairo_font_map_get_default ();

	if (PANGO_IS_FC_FONT_MAP (map))
	{
		pango_fc_font_map_config_changed (PANGO_FC_FONT_MAP (map));
	}
}

void
gedit_obs_fonts_load_text_fonts (void)
{
	static gsize done = 0;

	if (g_once_init_enter (&done))
	{
		const gchar *dir = fonts_dir ();
		gboolean any = FALSE;
		gsize i;

		for (i = 0; i < G_N_ELEMENTS (text_font_files); i++)
		{
			gchar *path = g_build_filename (dir, text_font_files[i], NULL);

			if (g_file_test (path, G_FILE_TEST_IS_REGULAR) &&
			    FcConfigAppFontAddFile (NULL, (const FcChar8 *) path))
			{
				any = TRUE;
			}
			g_free (path);
		}
		if (any)
		{
			font_map_changed ();
		}
		g_once_init_leave (&done, 1);
	}
}

void
gedit_obs_fonts_load_math (void)
{
	static gsize done = 0;

	gedit_obs_fonts_load_text_fonts ();
	if (g_once_init_enter (&done))
	{
		GDir *d = g_dir_open (fonts_dir (), 0, NULL);
		gboolean any = FALSE;

		if (d != NULL)
		{
			const gchar *name;

			while ((name = g_dir_read_name (d)) != NULL)
			{
				if (g_str_has_prefix (name, "KaTeX_") && g_str_has_suffix (name, ".ttf"))
				{
					gchar *path = g_build_filename (fonts_dir (), name, NULL);

					any |= FcConfigAppFontAddFile (NULL, (const FcChar8 *) path) != FcFalse;
					g_free (path);
				}
			}
			g_dir_close (d);
		}
		if (any)
		{
			font_map_changed ();
		}
		g_once_init_leave (&done, 1);
	}
}

static gint
option_from_name (const gchar *name)
{
	gint i;

	for (i = 0; i < GEDIT_OBS_N_FONTS; i++)
	{
		if (g_strcmp0 (name, option_names[i]) == 0)
		{
			return i;
		}
	}
	return -1;
}

/* The source of @o: "custom", "system", or an option index (>= 0) to
 * follow, returned in @follow. Keys of earlier versions are honoured while
 * the new key was never set: use-default-font for the editor and
 * markdown-font-custom (off: the editor font) for the Markdown preview. */
static const gchar *
get_source (GeditObsFonts *self,
            GeditObsFontOption o,
            gint *follow)
{
	GVariant *user = g_settings_get_user_value (self->obs, source_keys[o]);
	gchar *s;
	static const gchar *const fixed[] = { GEDIT_OBS_FONT_SOURCE_CUSTOM, GEDIT_OBS_FONT_SOURCE_SYSTEM };
	const gchar *ret = fixed[0];

	*follow = -1;
	if (user == NULL)
	{
		GVariant *legacy = NULL;

		if (o == GEDIT_OBS_FONT_EDITOR)
		{
			legacy = g_settings_get_user_value (self->editor, KEY_USE_DEFAULT_FONT);
			if (legacy != NULL && g_variant_get_boolean (legacy))
			{
				ret = fixed[1];
			}
		}
		else if (o == GEDIT_OBS_FONT_MARKDOWN)
		{
			legacy = g_settings_get_user_value (self->obs, GEDIT_OBS_KEY_MARKDOWN_FONT_CUSTOM);
			if (legacy != NULL && !g_variant_get_boolean (legacy))
			{
				*follow = GEDIT_OBS_FONT_EDITOR;
			}
		}
		if (legacy != NULL)
		{
			g_variant_unref (legacy);
		}
		return ret;
	}
	g_variant_unref (user);

	s = g_settings_get_string (self->obs, source_keys[o]);
	if (g_strcmp0 (s, GEDIT_OBS_FONT_SOURCE_SYSTEM) == 0)
	{
		ret = fixed[1];
	}
	else
	{
		gint f = option_from_name (s);

		if (f >= 0 && f != (gint) o)
		{
			*follow = f;
		}
	}
	g_free (s);
	return ret;
}

static gchar *
custom_font (GeditObsFonts *self,
             GeditObsFontOption o)
{
	gchar *s = NULL;

	/* not an option: no default to give (clang-analyzer, 1.7.1) */
	if ((guint) o >= GEDIT_OBS_N_FONTS)
	{
		return g_strdup ("");
	}
	switch (o)
	{
		case GEDIT_OBS_FONT_EDITOR:
			s = g_settings_get_string (self->editor, KEY_EDITOR_FONT);
			break;
		case GEDIT_OBS_FONT_MARKDOWN:
			s = g_settings_get_string (self->obs, GEDIT_OBS_KEY_MARKDOWN_FONT);
			break;
		case GEDIT_OBS_FONT_INTERFACE:
			s = g_settings_get_string (self->obs, GEDIT_OBS_KEY_INTERFACE_FONT);
			break;
		case GEDIT_OBS_N_FONTS:
		default:
			break;
	}
	if (s == NULL || *g_strstrip (s) == '\0')
	{
		g_free (s);
		s = g_strdup (default_fonts[o]);
	}
	return s;
}

static gchar *
system_font (GeditObsFonts *self,
             GeditObsFontOption o)
{
	gchar *s = NULL;

	if (o == GEDIT_OBS_FONT_INTERFACE)
	{
		if (self->system_ui != NULL)
		{
			return g_strdup (self->system_ui);
		}
		g_object_get (gtk_settings_get_default (), "gtk-font-name", &s, NULL);
		return s != NULL ? s : g_strdup ("Sans 11");
	}
	if (self->desktop != NULL)
	{
		s = g_settings_get_string (self->desktop,
		                           o == GEDIT_OBS_FONT_EDITOR ? "monospace-font-name" : "document-font-name");
	}
	if (s == NULL || *s == '\0')
	{
		g_free (s);
		s = g_strdup (o == GEDIT_OBS_FONT_EDITOR ? "Monospace 11" : "Sans 11");
	}
	return s;
}

/* Follows the chain from @o; @system is set when it ends at the system. */
static gchar *
resolve (GeditObsFonts *self,
         GeditObsFontOption o,
         gboolean *system)
{
	gboolean seen[GEDIT_OBS_N_FONTS] = { FALSE };
	GeditObsFontOption cur = o;

	*system = FALSE;
	for (;;)
	{
		gint follow;
		const gchar *src;

		seen[cur] = TRUE;
		src = get_source (self, cur, &follow);
		if (follow < 0)
		{
			if (g_strcmp0 (src, GEDIT_OBS_FONT_SOURCE_SYSTEM) == 0)
			{
				*system = TRUE;
				return system_font (self, cur);
			}
			return custom_font (self, cur);
		}
		if (seen[follow])
		{
			/* a cycle in the settings: the default (D-FONT-2) */
			return g_strdup (default_fonts[o]);
		}
		cur = (GeditObsFontOption) follow;
	}
}

static gboolean
follows (GeditObsFonts *self,
         GeditObsFontOption option,
         GeditObsFontOption target)
{
	gboolean seen[GEDIT_OBS_N_FONTS] = { FALSE };
	GeditObsFontOption cur = option;

	for (;;)
	{
		gint follow;

		seen[cur] = TRUE;
		(void) get_source (self, cur, &follow);
		if (follow < 0 || seen[follow])
		{
			return FALSE;
		}
		if (follow == (gint) target)
		{
			return TRUE;
		}
		cur = (GeditObsFontOption) follow;
	}
}

gboolean
gedit_obs_fonts_follows (GeditObsFontOption option,
                         GeditObsFontOption target)
{
	return follows (gedit_obs_fonts_get_default (), option, target);
}

gboolean
gedit_obs_fonts_can_follow (GeditObsFontOption option,
                            GeditObsFontOption target)
{
	return option != target && !gedit_obs_fonts_follows (target, option);
}

gboolean
gedit_obs_fonts_is_system (GeditObsFontOption option)
{
	GeditObsFonts *self = gedit_obs_fonts_get_default ();
	gboolean system;
	gchar *s = resolve (self, option, &system);

	g_free (s);
	return system;
}

gchar *
gedit_obs_fonts_get_font (GeditObsFontOption option)
{
	GeditObsFonts *self = gedit_obs_fonts_get_default ();

	g_return_val_if_fail (option < GEDIT_OBS_N_FONTS, NULL);
	return g_strdup (self->resolved[option]);
}

const gchar *
gedit_obs_fonts_get_source (GeditObsFontOption option)
{
	gint follow;
	const gchar *src;

	g_return_val_if_fail (option < GEDIT_OBS_N_FONTS, NULL);
	src = get_source (gedit_obs_fonts_get_default (), option, &follow);
	return follow >= 0 ? option_names[follow] : src;
}

gchar *
gedit_obs_fonts_font_for_source (GeditObsFontOption option,
                                 const gchar       *source)
{
	GeditObsFonts *self = gedit_obs_fonts_get_default ();
	gint f = option_from_name (source);

	g_return_val_if_fail (option < GEDIT_OBS_N_FONTS, NULL);
	if (f >= 0 && f != (gint) option)
	{
		return g_strdup (self->resolved[f]);
	}
	if (g_strcmp0 (source, GEDIT_OBS_FONT_SOURCE_SYSTEM) == 0)
	{
		return system_font (self, option);
	}
	return custom_font (self, option);
}

gint
gedit_obs_fonts_option_from_name (const gchar *name)
{
	return option_from_name (name);
}

const gchar *
gedit_obs_fonts_source_key (GeditObsFontOption option)
{
	g_return_val_if_fail (option < GEDIT_OBS_N_FONTS, NULL);
	return source_keys[option];
}

static gboolean
family_is_monospace (const gchar *family)
{
	PangoFontMap *map = pango_cairo_font_map_get_default ();
	PangoFontFamily **families = NULL;
	gint n = 0;
	gint i;
	gboolean mono = FALSE;

	if (family == NULL)
	{
		return FALSE;
	}
	if (g_ascii_strcasecmp (family, "monospace") == 0 || g_ascii_strcasecmp (family, "mono") == 0)
	{
		return TRUE;
	}
	pango_font_map_list_families (map, &families, &n);
	for (i = 0; i < n; i++)
	{
		if (g_ascii_strcasecmp (pango_font_family_get_name (families[i]), family) == 0)
		{
			mono = pango_font_family_is_monospace (families[i]);
			break;
		}
	}
	g_free (families);
	return mono;
}

const gchar *
gedit_obs_fonts_get_code_family (void)
{
	GeditObsFonts *self = gedit_obs_fonts_get_default ();

	if (self->code_family == NULL)
	{
		PangoFontDescription *d = pango_font_description_from_string (self->resolved[GEDIT_OBS_FONT_EDITOR]);
		const gchar *family = pango_font_description_get_family (d);
		/* the first family of a list decides */
		gchar **list = g_strsplit (family != NULL ? family : "", ",", 2);
		gchar *first = g_strstrip (g_strdup (list[0] != NULL ? list[0] : ""));

		self->code_family = family_is_monospace (first) ? g_strdup (family) : g_strdup ("Monospace");
		g_free (first);
		g_strfreev (list);
		pango_font_description_free (d);
	}
	return self->code_family;
}

GSettings *
gedit_obs_fonts_get_editor_font_settings (void)
{
	return gedit_obs_fonts_get_default ()->tepl_editor;
}

/* The desktop changed its font (XSettings) while ledit's own is applied:
 * remember the desktop's for "system", and keep ledit's. */
static void
gtk_font_name_cb (GtkSettings   *gs,
                  GParamSpec    *pspec,
                  GeditObsFonts *self)
{
	gchar *cur = NULL;

	if (!self->ui_overridden)
	{
		return;
	}
	g_object_get (gs, "gtk-font-name", &cur, NULL);
	if (g_strcmp0 (cur, self->ui_applied) != 0)
	{
		g_free (self->system_ui);
		self->system_ui = cur;
		cur = NULL;
		g_object_set (gs, "gtk-font-name", self->ui_applied, NULL);
	}
	g_free (cur);
}

static void
apply_interface_font (GeditObsFonts *self,
                      gboolean system)
{
	GtkSettings *gs = gtk_settings_get_default ();

	if (gs == NULL)
	{
		return;
	}
	if (system)
	{
		if (self->ui_overridden)
		{
			/* first: the reset notifies gtk_font_name_cb */
			self->ui_overridden = FALSE;
			g_clear_pointer (&self->ui_applied, g_free);
			gtk_settings_reset_property (gs, "gtk-font-name");
		}
		return;
	}
	if (!self->ui_overridden)
	{
		static gboolean connected = FALSE;

		g_free (self->system_ui);
		g_object_get (gs, "gtk-font-name", &self->system_ui, NULL);
		self->ui_overridden = TRUE;
		if (!connected)
		{
			connected = TRUE;
			g_signal_connect (gs, "notify::gtk-font-name", G_CALLBACK (gtk_font_name_cb), self);
		}
	}
	g_free (self->ui_applied);
	self->ui_applied = g_strdup (self->resolved[GEDIT_OBS_FONT_INTERFACE]);
	g_object_set (gs, "gtk-font-name", self->ui_applied, NULL);
}

static void
update (GeditObsFonts *self,
        gboolean emit)
{
	gboolean changed = FALSE;
	gboolean system[GEDIT_OBS_N_FONTS];
	gint i;

	for (i = 0; i < GEDIT_OBS_N_FONTS; i++)
	{
		gchar *s = resolve (self, (GeditObsFontOption) i, &system[i]);

		if (g_strcmp0 (s, self->resolved[i]) != 0)
		{
			g_free (self->resolved[i]);
			self->resolved[i] = s;
			changed = TRUE;
		}
		else
		{
			g_free (s);
		}
	}

	/* Tepl: "use the default font" only for the system's monospace font
	 * reached directly; otherwise the resolved font itself. Written only
	 * when different: each write makes Tepl restyle every view. */
	{
		gboolean use_default = system[GEDIT_OBS_FONT_EDITOR] &&
		                       !follows (self, GEDIT_OBS_FONT_EDITOR, GEDIT_OBS_FONT_MARKDOWN) &&
		                       !follows (self, GEDIT_OBS_FONT_EDITOR, GEDIT_OBS_FONT_INTERFACE);
		gchar *cur = g_settings_get_string (self->tepl_editor, KEY_EDITOR_FONT);

		if (g_strcmp0 (cur, self->resolved[GEDIT_OBS_FONT_EDITOR]) != 0)
		{
			g_settings_set_string (self->tepl_editor, KEY_EDITOR_FONT, self->resolved[GEDIT_OBS_FONT_EDITOR]);
		}
		if (g_settings_get_boolean (self->tepl_editor, KEY_USE_DEFAULT_FONT) != use_default)
		{
			g_settings_set_boolean (self->tepl_editor, KEY_USE_DEFAULT_FONT, use_default);
		}
		g_free (cur);
	}

	{
		gboolean ui_system = system[GEDIT_OBS_FONT_INTERFACE] &&
		                     !follows (self, GEDIT_OBS_FONT_INTERFACE, GEDIT_OBS_FONT_EDITOR) &&
		                     !follows (self, GEDIT_OBS_FONT_INTERFACE, GEDIT_OBS_FONT_MARKDOWN);

		if (ui_system ? self->ui_overridden
		              : (!self->ui_overridden || g_strcmp0 (self->ui_applied, self->resolved[GEDIT_OBS_FONT_INTERFACE]) != 0))
		{
			apply_interface_font (self, ui_system);
		}
	}

	if (changed)
	{
		g_clear_pointer (&self->code_family, g_free);
		if (emit)
		{
			g_signal_emit (self, signals[SIGNAL_CHANGED], 0);
		}
	}
}

static void
settings_changed_cb (GSettings *settings,
                     const gchar *key,
                     GeditObsFonts *self)
{
	update (self, TRUE);
}

static void
gedit_obs_fonts_finalize (GObject *object)
{
	GeditObsFonts *self = GEDIT_OBS_FONTS (object);
	gint i;

	g_clear_object (&self->obs);
	g_clear_object (&self->editor);
	g_clear_object (&self->desktop);
	g_clear_object (&self->tepl_editor);
	for (i = 0; i < GEDIT_OBS_N_FONTS; i++)
	{
		g_free (self->resolved[i]);
	}
	g_free (self->code_family);
	g_free (self->system_ui);
	g_free (self->ui_applied);
	G_OBJECT_CLASS (gedit_obs_fonts_parent_class)->finalize (object);
}

static void
gedit_obs_fonts_class_init (GeditObsFontsClass *klass)
{
	G_OBJECT_CLASS (klass)->finalize = gedit_obs_fonts_finalize;
	signals[SIGNAL_CHANGED] = g_signal_new ("changed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST,
	                                        0, NULL, NULL, NULL, G_TYPE_NONE, 0);
}

static void
gedit_obs_fonts_init (GeditObsFonts *self)
{
	GSettingsSchemaSource *src = g_settings_schema_source_get_default ();
	GSettingsSchema *desk = src != NULL ? g_settings_schema_source_lookup (src, DESKTOP_SCHEMA, TRUE) : NULL;
	GSettingsBackend *mem = g_memory_settings_backend_new ();

	self->obs = g_settings_new (GEDIT_OBS_SCHEMA);
	self->editor = g_settings_new (EDITOR_SCHEMA);
	if (desk != NULL && g_settings_schema_has_key (desk, "monospace-font-name") &&
	    g_settings_schema_has_key (desk, "document-font-name"))
	{
		self->desktop = g_settings_new_full (desk, NULL, NULL);
	}
	g_clear_pointer (&desk, g_settings_schema_unref);
	self->tepl_editor = g_settings_new_with_backend (EDITOR_SCHEMA, mem);
	g_object_unref (mem);

	g_signal_connect (self->obs, "changed", G_CALLBACK (settings_changed_cb), self);
	g_signal_connect (self->editor, "changed", G_CALLBACK (settings_changed_cb), self);
	if (self->desktop != NULL)
	{
		g_signal_connect (self->desktop, "changed", G_CALLBACK (settings_changed_cb), self);
	}
}

GeditObsFonts *
gedit_obs_fonts_get_default (void)
{
	static GeditObsFonts *instance = NULL;

	if (instance == NULL)
	{
		gedit_obs_fonts_load_text_fonts ();
		instance = g_object_new (GEDIT_TYPE_OBS_FONTS, NULL);
		/* only now: it sets fonts, whose listeners may ask for this
		 * object again. Done while it was being made, such a call made
		 * another one, without end (1.7.0-1.7.2, D-FONT-3). */
		update (instance, FALSE);
	}
	return instance;
}
