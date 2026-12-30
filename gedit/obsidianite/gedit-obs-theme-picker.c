/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * 1.7.0: the theme choice with pictures in the preferences (D-THM-11).
 * Six themes, each drawn from its real colours: the style scheme it uses
 * for the text (background, text, keywords, strings, comments, current
 * line) and the Markdown palette (heading, link, code); "Follow System"
 * shows the light and the dark one side by side. The pictures follow
 * changes at once (another light or dark scheme, high contrast); the
 * choice is the application's "theme" action, like the menu's.
 */

#include "config.h"
#include "gedit-obs-theme-picker.h"

#include <glib/gi18n.h>
#include <gtksourceview/gtksource.h>
#include "gedit-obs-settings.h"
#include "gedit-obs-md-palette.h"

#define CARD_W 148
#define CARD_H 92

typedef struct
{
	const gchar *name;      /* state of app.theme */
	const gchar *label;
} ThemeEntry;

static const ThemeEntry entries[] = {
	{ "obsidianite", N_("Obsidianite") },
	{ "obsidianite-midnight", N_("Midnight") },
	{ "obsidianite-oled", N_("OLED Black") },
	{ "system", N_("Follow System") },
	{ "light", N_("Light") },
	{ "dark", N_("Dark") },
};

typedef struct
{
	GSettings *obs;
	GSettings *editor;
	GtkFlowBox *box;
	GtkWidget *areas[G_N_ELEMENTS (entries)];
	gulong state_id;
	gboolean syncing;
} Picker;

typedef struct
{
	GdkRGBA bg, fg, keyword, string, comment, line, chrome, heading, link, code_bg;
} Colors;

static void
parse (GdkRGBA     *out,
       const gchar *spec,
       const gchar *fallback)
{
	if (spec == NULL || !gdk_rgba_parse (out, spec))
	{
		gdk_rgba_parse (out, fallback);
	}
}

/* a colour of a style of @scheme ("text", "def:keyword", …) */
static gboolean
style_color (GtkSourceStyleScheme *scheme,
             const gchar          *style_id,
             gboolean              background,
             GdkRGBA              *out)
{
	GtkSourceStyle *style = scheme != NULL ? gtk_source_style_scheme_get_style (scheme, style_id) : NULL;
	gchar *spec = NULL;
	gboolean set = FALSE;
	gboolean ok = FALSE;

	if (style == NULL)
	{
		return FALSE;
	}
	g_object_get (style, background ? "background" : "foreground", &spec,
	              background ? "background-set" : "foreground-set", &set, NULL);
	ok = set && spec != NULL && gdk_rgba_parse (out, spec);
	g_free (spec);
	return ok;
}

static void
mix (GdkRGBA       *out,
     const GdkRGBA *a,
     const GdkRGBA *b,
     gdouble        t)
{
	out->red = a->red + (b->red - a->red) * t;
	out->green = a->green + (b->green - a->green) * t;
	out->blue = a->blue + (b->blue - a->blue) * t;
	out->alpha = 1.0;
}

static gchar *
native_scheme_id (Picker  *p,
                  gboolean dark)
{
	/* with Obsidianite on, the editor keys name Obsidianite; the scheme
	 * chosen before is kept in the obsidianite schema */
	gchar *id = g_settings_get_string (p->editor, dark ? "style-scheme-for-dark-theme-variant"
	                                                   : "style-scheme-for-light-theme-variant");

	if (id == NULL || g_str_has_prefix (id, "obsidianite"))
	{
		g_free (id);
		id = g_settings_get_string (p->obs, dark ? GEDIT_OBS_KEY_NATIVE_SCHEME_DARK : GEDIT_OBS_KEY_NATIVE_SCHEME_LIGHT);
	}
	return id;
}

static void
colors_for (Picker      *p,
            const gchar *name,
            gboolean     dark_half,
            Colors      *c)
{
	GtkSourceStyleSchemeManager *sm = gtk_source_style_scheme_manager_get_default ();
	gboolean hc = g_settings_get_boolean (p->obs, GEDIT_OBS_KEY_HIGH_CONTRAST);
	const GeditObsMdPalette *pal;
	GtkSourceStyleScheme *scheme;
	gboolean dark;
	gchar *id;

	if (g_str_has_prefix (name, "obsidianite"))
	{
		id = g_strdup (name);
		dark = TRUE;
		if (g_str_equal (name, "obsidianite-midnight"))
		{
			pal = hc ? &gedit_obs_md_palette_obsidianite_midnight_hc : &gedit_obs_md_palette_obsidianite_midnight;
		}
		else if (g_str_equal (name, "obsidianite-oled"))
		{
			pal = hc ? &gedit_obs_md_palette_obsidianite_oled_hc : &gedit_obs_md_palette_obsidianite_oled;
		}
		else
		{
			pal = hc ? &gedit_obs_md_palette_obsidianite_hc : &gedit_obs_md_palette_obsidianite;
		}
	}
	else
	{
		dark = g_str_equal (name, "dark") || (g_str_equal (name, "system") && dark_half);
		id = native_scheme_id (p, dark);
		pal = dark ? &gedit_obs_md_palette_system_dark : &gedit_obs_md_palette_system_light;
	}
	scheme = gtk_source_style_scheme_manager_get_scheme (sm, id);
	g_free (id);

	parse (&c->bg, NULL, dark ? "#1e1e1e" : "#ffffff");
	parse (&c->fg, NULL, dark ? "#dcdcdc" : "#2e3436");
	(void) style_color (scheme, "text", TRUE, &c->bg);
	(void) style_color (scheme, "text", FALSE, &c->fg);
	if (!style_color (scheme, "def:keyword", FALSE, &c->keyword) &&
	    !style_color (scheme, "def:statement", FALSE, &c->keyword))
	{
		parse (&c->keyword, NULL, dark ? "#c678dd" : "#a020f0");
	}
	if (!style_color (scheme, "def:string", FALSE, &c->string))
	{
		parse (&c->string, NULL, dark ? "#98c379" : "#4e9a06");
	}
	if (!style_color (scheme, "def:comment", FALSE, &c->comment))
	{
		mix (&c->comment, &c->bg, &c->fg, 0.5);
	}
	if (!style_color (scheme, "current-line", TRUE, &c->line))
	{
		mix (&c->line, &c->bg, &c->fg, 0.06);
	}
	if (!style_color (scheme, "line-numbers", TRUE, &c->chrome))
	{
		mix (&c->chrome, &c->bg, &c->fg, dark ? 0.08 : 0.06);
	}
	parse (&c->heading, pal->md_h1, "#8a5cf5");
	parse (&c->link, pal->md_link, "#8a5cf5");
	parse (&c->code_bg, pal->md_code_bg, "#80808033");
}

static void
rounded (cairo_t *cr,
         gdouble x, gdouble y, gdouble w, gdouble h, gdouble r)
{
	cairo_new_sub_path (cr);
	cairo_arc (cr, x + w - r, y + r, r, -G_PI / 2, 0);
	cairo_arc (cr, x + w - r, y + h - r, r, 0, G_PI / 2);
	cairo_arc (cr, x + r, y + h - r, r, G_PI / 2, G_PI);
	cairo_arc (cr, x + r, y + r, r, G_PI, 3 * G_PI / 2);
	cairo_close_path (cr);
}

static void
bar (cairo_t       *cr,
     const GdkRGBA *c,
     gdouble x, gdouble y, gdouble w)
{
	gdk_cairo_set_source_rgba (cr, c);
	rounded (cr, x, y, MAX (w, 4), 5, 2.5);
	cairo_fill (cr);
}

/* the picture of one theme (or half of it) in @w x @h */
static void
draw_theme (cairo_t      *cr,
            const Colors *c,
            gdouble       w,
            gdouble       h)
{
	gdouble x0 = 10;
	gdouble y = 26;
	GdkRGBA dot;

	gdk_cairo_set_source_rgba (cr, &c->chrome);
	cairo_paint (cr);
	/* title bar dots */
	mix (&dot, &c->chrome, &c->fg, 0.35);
	gdk_cairo_set_source_rgba (cr, &dot);
	cairo_arc (cr, w - 12, 8, 2.5, 0, 2 * G_PI);
	cairo_fill (cr);
	cairo_arc (cr, w - 20, 8, 2.5, 0, 2 * G_PI);
	cairo_fill (cr);
	/* the text */
	gdk_cairo_set_source_rgba (cr, &c->bg);
	cairo_rectangle (cr, 4, 16, w - 8, h - 20);
	cairo_fill (cr);
	bar (cr, &c->heading, x0, y - 6, w * 0.42);
	gdk_cairo_set_source_rgba (cr, &c->line);
	cairo_rectangle (cr, 4, y + 6, w - 8, 11);
	cairo_fill (cr);
	bar (cr, &c->keyword, x0, y + 9, w * 0.14);
	bar (cr, &c->fg, x0 + w * 0.17, y + 9, w * 0.22);
	bar (cr, &c->string, x0 + w * 0.42, y + 9, w * 0.26);
	bar (cr, &c->fg, x0, y + 22, w * 0.56);
	bar (cr, &c->link, x0 + w * 0.58, y + 22, w * 0.18);
	bar (cr, &c->comment, x0, y + 35, w * 0.48);
	gdk_cairo_set_source_rgba (cr, &c->code_bg);
	rounded (cr, x0 - 3, y + 45, w * 0.7, 12, 3);
	cairo_fill (cr);
	bar (cr, &c->keyword, x0 + 2, y + 48.5, w * 0.12);
	bar (cr, &c->fg, x0 + w * 0.16, y + 48.5, w * 0.3);
}

static gboolean
area_draw_cb (GtkWidget *area,
              cairo_t   *cr,
              Picker    *p)
{
	const ThemeEntry *e = g_object_get_data (G_OBJECT (area), "obs-theme-entry");
	gdouble w = gtk_widget_get_allocated_width (area);
	gdouble h = gtk_widget_get_allocated_height (area);
	Colors c;

	rounded (cr, 0.5, 0.5, w - 1, h - 1, 8);
	cairo_clip (cr);
	colors_for (p, e->name, FALSE, &c);
	draw_theme (cr, &c, w, h);
	if (g_str_equal (e->name, "system"))
	{
		/* the dark one on the right, split diagonally */
		cairo_save (cr);
		cairo_move_to (cr, w * 0.62, 0);
		cairo_line_to (cr, w, 0);
		cairo_line_to (cr, w, h);
		cairo_line_to (cr, w * 0.38, h);
		cairo_close_path (cr);
		cairo_clip (cr);
		colors_for (p, e->name, TRUE, &c);
		draw_theme (cr, &c, w, h);
		cairo_restore (cr);
	}
	return FALSE;
}

static void
redraw_all (Picker *p)
{
	gsize i;

	for (i = 0; i < G_N_ELEMENTS (entries); i++)
	{
		gtk_widget_queue_draw (p->areas[i]);
	}
}

static void
select_current (Picker *p)
{
	GActionGroup *app = G_ACTION_GROUP (g_application_get_default ());
	GVariant *state = app != NULL ? g_action_group_get_action_state (app, "theme") : NULL;
	const gchar *cur = state != NULL ? g_variant_get_string (state, NULL) : NULL;
	gsize i;

	p->syncing = TRUE;
	for (i = 0; i < G_N_ELEMENTS (entries); i++)
	{
		GtkFlowBoxChild *child = GTK_FLOW_BOX_CHILD (gtk_widget_get_parent (gtk_widget_get_parent (p->areas[i])));

		if (g_strcmp0 (cur, entries[i].name) == 0)
		{
			gtk_flow_box_select_child (p->box, child);
		}
	}
	p->syncing = FALSE;
	g_clear_pointer (&state, g_variant_unref);
}

static void
child_activated_cb (GtkFlowBox      *box,
                    GtkFlowBoxChild *child,
                    Picker          *p)
{
	GtkWidget *vbox = gtk_bin_get_child (GTK_BIN (child));
	GList *kids = gtk_container_get_children (GTK_CONTAINER (vbox));
	const ThemeEntry *e = kids != NULL ? g_object_get_data (G_OBJECT (kids->data), "obs-theme-entry") : NULL;
	GActionGroup *app = G_ACTION_GROUP (g_application_get_default ());

	g_list_free (kids);
	if (p->syncing || e == NULL || app == NULL || !g_action_group_has_action (app, "theme"))
	{
		return;
	}
	g_action_group_change_action_state (app, "theme", g_variant_new_string (e->name));
}

static void
selected_changed_cb (GtkFlowBox *box,
                     Picker     *p)
{
	GList *sel = gtk_flow_box_get_selected_children (box);

	/* keyboard selection chooses as a click does */
	if (sel != NULL && !p->syncing)
	{
		child_activated_cb (box, sel->data, p);
	}
	g_list_free (sel);
}

static void
state_changed_cb (GActionGroup *group,
                  const gchar  *action,
                  GVariant     *value,
                  Picker       *p)
{
	if (g_strcmp0 (action, "theme") == 0)
	{
		select_current (p);
		redraw_all (p);
	}
}

static void
settings_changed_cb (GSettings   *settings,
                     const gchar *key,
                     Picker      *p)
{
	redraw_all (p);
}

static void
picker_destroy_cb (GtkWidget *widget,
                   Picker    *p)
{
	GApplication *app = g_application_get_default ();

	if (app != NULL && p->state_id != 0)
	{
		g_signal_handler_disconnect (app, p->state_id);
	}
	g_signal_handlers_disconnect_by_data (p->obs, p);
	g_signal_handlers_disconnect_by_data (p->editor, p);
	g_signal_handlers_disconnect_by_data (gtk_source_style_scheme_manager_get_default (), p);
	g_object_unref (p->obs);
	g_object_unref (p->editor);
	g_free (p);
}

GtkWidget *
gedit_obs_theme_picker_new (void)
{
	Picker *p = g_new0 (Picker, 1);
	GApplication *app = g_application_get_default ();
	gsize i;

	p->obs = g_settings_new (GEDIT_OBS_SCHEMA);
	p->editor = g_settings_new ("org.example.GeditObsidianite.preferences.editor");
	p->box = GTK_FLOW_BOX (gtk_flow_box_new ());
	gtk_flow_box_set_selection_mode (p->box, GTK_SELECTION_SINGLE);
	gtk_flow_box_set_homogeneous (p->box, TRUE);
	gtk_flow_box_set_min_children_per_line (p->box, 3);
	gtk_flow_box_set_max_children_per_line (p->box, 3);
	gtk_flow_box_set_column_spacing (p->box, 6);
	gtk_flow_box_set_row_spacing (p->box, 6);
	gtk_flow_box_set_activate_on_single_click (p->box, TRUE);
	gtk_style_context_add_class (gtk_widget_get_style_context (GTK_WIDGET (p->box)), "obs-theme-picker");

	for (i = 0; i < G_N_ELEMENTS (entries); i++)
	{
		GtkWidget *vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 4);
		GtkWidget *area = gtk_drawing_area_new ();
		GtkWidget *label = gtk_label_new (_(entries[i].label));

		gtk_widget_set_size_request (area, CARD_W, CARD_H);
		g_object_set_data (G_OBJECT (area), "obs-theme-entry", (gpointer) &entries[i]);
		g_signal_connect (area, "draw", G_CALLBACK (area_draw_cb), p);
		gtk_container_add (GTK_CONTAINER (vbox), area);
		gtk_container_add (GTK_CONTAINER (vbox), label);
		gtk_widget_set_tooltip_text (vbox, _(entries[i].label));
		atk_object_set_name (gtk_widget_get_accessible (vbox), _(entries[i].label));
		gtk_flow_box_insert (p->box, vbox, -1);
		p->areas[i] = area;
	}
	g_signal_connect (p->box, "child-activated", G_CALLBACK (child_activated_cb), p);
	g_signal_connect (p->box, "selected-children-changed", G_CALLBACK (selected_changed_cb), p);
	g_signal_connect (p->obs, "changed", G_CALLBACK (settings_changed_cb), p);
	g_signal_connect (p->editor, "changed", G_CALLBACK (settings_changed_cb), p);
	g_signal_connect_swapped (gtk_source_style_scheme_manager_get_default (), "changed",
	                          G_CALLBACK (redraw_all), p);
	if (app != NULL)
	{
		p->state_id = g_signal_connect (app, "action-state-changed", G_CALLBACK (state_changed_cb), p);
	}
	g_signal_connect (p->box, "destroy", G_CALLBACK (picker_destroy_cb), p);
	gtk_widget_show_all (GTK_WIDGET (p->box));
	select_current (p);
	return GTK_WIDGET (p->box);
}
