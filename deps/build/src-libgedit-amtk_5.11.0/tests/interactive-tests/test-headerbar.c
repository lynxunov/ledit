/* SPDX-FileCopyrightText: 2018-2026 - Sébastien Wilmet <swilmet@gnome.org>
 * SPDX-License-Identifier: LGPL-3.0-or-later
 */

#include <amtk/amtk.h>

/* This should be stored instead in the Private struct of the app GtkApplication
 * subclass. But here to not make the code too complicated there is no
 * GtkApplication subclass.
 */
static AmtkActionInfoStore *action_info_store = NULL;

static void
add_action_info_entries (void)
{
	const gchar *accels[] = {NULL, NULL, NULL};
	AmtkActionInfo *action_info;

	const AmtkActionInfoEntry entries[] =
	{
		/* action, icon, label, accel, tooltip */
		{ "win.revert", "view-refresh-symbolic", "_Reload", NULL,
		  "Reload the document" },
		{ "win.print", "printer-symbolic", "_Print…", "<Control>p",
		  "Open the print dialog window" },
		{ "win.fullscreen", "view-fullscreen-symbolic", "_Fullscreen", "F11",
		  "Fullscreen mode" },
		{ "win.show-side-panel", NULL, "_Side Panel", "F9",
		  "Toggle side panel visibility" },
		{ "win.shortcuts-window", NULL, "_Keyboard Shortcuts" },
		{ NULL }
	};

	g_assert (action_info_store == NULL);
	action_info_store = amtk_action_info_store_new ();

	amtk_action_info_store_add_entries (action_info_store,
					    entries, -1,
					    NULL);

	accels[0] = "<Control>F1";
	accels[1] = "<Control>question";
	action_info = amtk_action_info_store_lookup (action_info_store, "win.shortcuts-window");
	amtk_action_info_set_accels (action_info, accels);
}

static void
startup_cb (GApplication *g_app,
	    gpointer      user_data)
{
	add_action_info_entries ();
}

static void
revert_activate_cb (GSimpleAction *action,
		    GVariant      *parameter,
		    gpointer       user_data)
{
	g_print ("Reload\n");
}

static void
print_activate_cb (GSimpleAction *action,
		   GVariant      *parameter,
		   gpointer       user_data)
{
	g_print ("Print\n");
}

static void
fullscreen_activate_cb (GSimpleAction *action,
			GVariant      *parameter,
			gpointer       user_data)
{
	g_print ("Fullscreen\n");
}

static void
shortcuts_window_activate_cb (GSimpleAction *action,
			      GVariant      *parameter,
			      gpointer       user_data)
{
	GtkApplicationWindow *app_window = GTK_APPLICATION_WINDOW (user_data);
	GtkShortcutsWindow *shortcuts_window;
	GtkContainer *section;
	GtkContainer *group;
	AmtkFactory *factory;

	/* Create group */
	group = amtk_shortcuts_group_new ("General");

	factory = amtk_factory_new (NULL);
	amtk_factory_set_default_flags (factory, AMTK_FACTORY_IGNORE_GACTION);
	gtk_container_add (group, amtk_factory_create_shortcut (factory, "win.print"));
	gtk_container_add (group, amtk_factory_create_shortcut (factory, "win.show-side-panel"));
	gtk_container_add (group, amtk_factory_create_shortcut (factory, "win.fullscreen"));
	g_object_unref (factory);

	/* Create section and window */
	section = amtk_shortcuts_section_new (NULL);
	gtk_container_add (section, GTK_WIDGET (group));

	shortcuts_window = amtk_shortcuts_window_new (GTK_WINDOW (app_window));
	gtk_container_add (GTK_CONTAINER (shortcuts_window), GTK_WIDGET (section));

	gtk_widget_show_all (GTK_WIDGET (shortcuts_window));
}

static void
add_win_actions (GtkApplicationWindow *window,
		 GtkWidget            *side_panel)
{
	GPropertyAction *side_panel_action;

	const GActionEntry entries[] =
	{
		{ "revert", revert_activate_cb },
		{ "print", print_activate_cb },
		{ "fullscreen", fullscreen_activate_cb },
		{ "shortcuts-window", shortcuts_window_activate_cb },
		{ NULL }
	};

	amtk_action_map_add_action_entries_check_dups (G_ACTION_MAP (window),
						       entries, -1,
						       window);

	side_panel_action = g_property_action_new ("show-side-panel", side_panel, "visible");
	g_action_map_add_action (G_ACTION_MAP (window), G_ACTION (side_panel_action));
	g_object_unref (side_panel_action);
}

#if 0
/* To use with gtk_menu_button_set_menu_model() but it's a less flexible
 * solution.
 */
static GMenuModel *
create_window_menu (void)
{
	GMenu *menu;
	AmtkFactory *factory;

	menu = g_menu_new ();

	factory = amtk_factory_new_with_default_application ();
	amtk_gmenu_append_item (menu, amtk_factory_create_gmenu_item (factory, "win.show-side-panel"));
	amtk_gmenu_append_item (menu, amtk_factory_create_gmenu_item (factory, "win.print"));
	amtk_gmenu_append_item (menu, amtk_factory_create_gmenu_item (factory, "win.shortcuts-window"));
	g_object_unref (factory);

	g_menu_freeze (menu);

	return G_MENU_MODEL (menu);
}
#endif

static GtkWidget *
create_iconic_model_button (AmtkFactory *factory,
			    const gchar *action_name)
{
	GtkWidget *model_button;

	model_button = amtk_factory_create_model_button (factory, action_name);
	gtk_widget_set_hexpand (model_button, TRUE);
	g_object_set (model_button,
		      "iconic", TRUE,
		      "centered", TRUE,
		      NULL);

	return model_button;
}

static GtkWidget *
create_horizontal_submenu_with_iconic_buttons (void)
{
	AmtkFactory *factory;
	GtkContainer *hbox;
	GtkStyleContext *style_context;

	factory = amtk_factory_new_with_default_application ();

	/* It currently needs to be a GtkBox, not a GtkGrid, because GtkGrid and
	 * GTK_STYLE_CLASS_LINKED doesn't work as expected in a RTL locale.
	 * Probably a GtkGrid bug.
	 */
	hbox = GTK_CONTAINER (gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0));
	style_context = gtk_widget_get_style_context (GTK_WIDGET (hbox));
	gtk_style_context_add_class (style_context, GTK_STYLE_CLASS_LINKED);
	gtk_widget_set_margin_bottom (GTK_WIDGET (hbox), 10);

	gtk_container_add (hbox, create_iconic_model_button (factory, "win.revert"));
	gtk_container_add (hbox, create_iconic_model_button (factory, "win.print"));
	gtk_container_add (hbox, create_iconic_model_button (factory, "win.fullscreen"));

	g_object_unref (factory);
	return GTK_WIDGET (hbox);
}

static GtkWidget *
create_popover_menu (void)
{
	AmtkFactory *factory;
	GtkWidget *menu;
	GtkContainer *vgrid;

	factory = amtk_factory_new_with_default_application ();
	amtk_factory_set_default_flags (factory, AMTK_FACTORY_IGNORE_TOOLTIP);

	menu = gtk_popover_menu_new ();

	vgrid = GTK_CONTAINER (gtk_grid_new ());
	gtk_orientable_set_orientation (GTK_ORIENTABLE (vgrid), GTK_ORIENTATION_VERTICAL);
	g_object_set (vgrid,
		      "margin", 10,
		      NULL);

	gtk_container_add (vgrid, create_horizontal_submenu_with_iconic_buttons ());
	gtk_container_add (vgrid, amtk_factory_create_model_button (factory, "win.show-side-panel"));
	gtk_container_add (vgrid, gtk_separator_new (GTK_ORIENTATION_HORIZONTAL));
	gtk_container_add (vgrid, amtk_factory_create_model_button (factory, "win.shortcuts-window"));

	gtk_widget_show_all (GTK_WIDGET (vgrid));
	gtk_container_add (GTK_CONTAINER (menu), GTK_WIDGET (vgrid));

	g_object_unref (factory);
	return menu;
}

static GtkWidget *
create_header_bar (void)
{
	GtkHeaderBar *header_bar;
	GtkMenuButton *menu_button;

	header_bar = GTK_HEADER_BAR (gtk_header_bar_new ());
	gtk_header_bar_set_title (header_bar, "libgedit-amtk headerbar test");
	gtk_header_bar_set_show_close_button (header_bar, TRUE);

	/* Menu */
	menu_button = GTK_MENU_BUTTON (gtk_menu_button_new ());
	gtk_menu_button_set_direction (menu_button, GTK_ARROW_NONE);

#if 0
	{
		GMenuModel *window_menu = create_window_menu ();
		gtk_menu_button_set_menu_model (menu_button, window_menu);
		g_object_unref (window_menu);
	}
#endif
	gtk_menu_button_set_popover (menu_button, create_popover_menu ());

	gtk_header_bar_pack_end (header_bar, GTK_WIDGET (menu_button));

	return GTK_WIDGET (header_bar);
}

static void
activate_cb (GApplication *g_app,
	     gpointer      user_data)
{
	GtkWidget *window;
	GtkWidget *hgrid;
	GtkWidget *side_panel;

	window = gtk_application_window_new (GTK_APPLICATION (g_app));
	gtk_window_set_default_size (GTK_WINDOW (window), 800, 600);
	gtk_window_set_titlebar (GTK_WINDOW (window), create_header_bar ());

	hgrid = gtk_grid_new ();
	side_panel = gtk_label_new ("Side panel");
	gtk_container_add (GTK_CONTAINER (hgrid), side_panel);
	gtk_container_add (GTK_CONTAINER (hgrid), gtk_label_new ("Text view"));

	add_win_actions (GTK_APPLICATION_WINDOW (window), side_panel);

	gtk_container_add (GTK_CONTAINER (window), hgrid);
	gtk_widget_show_all (window);

	amtk_action_info_store_check_all_used (action_info_store);
}

int
main (int    argc,
      char **argv)
{
	GtkApplication *app;
	int status;

	amtk_init ();

	app = gtk_application_new ("org.gnome.amtk.test-headerbar", G_APPLICATION_DEFAULT_FLAGS);

	g_signal_connect (app,
			  "startup",
			  G_CALLBACK (startup_cb),
			  NULL);

	g_signal_connect (app,
			  "activate",
			  G_CALLBACK (activate_cb),
			  NULL);

	status = g_application_run (G_APPLICATION (app), argc, argv);

	amtk_finalize ();
	g_object_unref (app);
	g_clear_object (&action_info_store);
	return status;
}
