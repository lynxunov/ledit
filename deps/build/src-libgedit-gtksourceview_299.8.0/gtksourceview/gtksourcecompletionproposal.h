/* SPDX-FileCopyrightText: 2007 - 2009 Jesús Barbero Rodríguez <chuchiperriman@gmail.com>
 * SPDX-FileCopyrightText: 2009 - Jesse van den Kieboom <jessevdk@gnome.org>
 * SPDX-FileCopyrightText: 2025 - Sébastien Wilmet
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */

#pragma once

#if !defined (GTK_SOURCE_H_INSIDE) && !defined (GTK_SOURCE_COMPILATION)
#error "Only <gtksourceview/gtksource.h> can be included directly."
#endif

#include <gdk-pixbuf/gdk-pixbuf.h>

G_BEGIN_DECLS

#define GTK_SOURCE_TYPE_COMPLETION_PROPOSAL               (gtk_source_completion_proposal_get_type ())
#define GTK_SOURCE_COMPLETION_PROPOSAL(obj)               (G_TYPE_CHECK_INSTANCE_CAST ((obj), GTK_SOURCE_TYPE_COMPLETION_PROPOSAL, GtkSourceCompletionProposal))
#define GTK_SOURCE_IS_COMPLETION_PROPOSAL(obj)            (G_TYPE_CHECK_INSTANCE_TYPE ((obj), GTK_SOURCE_TYPE_COMPLETION_PROPOSAL))
#define GTK_SOURCE_COMPLETION_PROPOSAL_GET_INTERFACE(obj) (G_TYPE_INSTANCE_GET_INTERFACE ((obj), GTK_SOURCE_TYPE_COMPLETION_PROPOSAL, GtkSourceCompletionProposalIface))

typedef struct _GtkSourceCompletionProposal       GtkSourceCompletionProposal;
typedef struct _GtkSourceCompletionProposalIface  GtkSourceCompletionProposalIface;

/**
 * GtkSourceCompletionProposalIface:
 * @parent: The parent interface.
 * @get_label: The virtual function pointer for gtk_source_completion_proposal_get_label().
 *   By default, %NULL is returned.
 * @get_markup: The virtual function pointer for gtk_source_completion_proposal_get_markup().
 *   By default, %NULL is returned.
 * @get_text: The virtual function pointer for gtk_source_completion_proposal_get_text().
 *   By default, %NULL is returned.
 * @get_icon: The virtual function pointer for gtk_source_completion_proposal_get_icon().
 *   By default, %NULL is returned.
 * @get_icon_name: The virtual function pointer for gtk_source_completion_proposal_get_icon_name().
 *   By default, %NULL is returned.
 * @get_gicon: The virtual function pointer for gtk_source_completion_proposal_get_gicon().
 *   By default, %NULL is returned.
 * @get_info: The virtual function pointer for gtk_source_completion_proposal_get_info().
 *   By default, %NULL is returned.
 * @hash: The virtual function pointer for gtk_source_completion_proposal_hash().
 *   By default, it uses a direct hash (g_direct_hash()).
 * @equal: The virtual function pointer for gtk_source_completion_proposal_equal().
 *   By default, it uses direct equality (g_direct_equal()).
 * @changed: The function pointer for the #GtkSourceCompletionProposal::changed signal.
 *
 * The virtual function table for #GtkSourceCompletionProposal.
 */
struct _GtkSourceCompletionProposalIface
{
	GTypeInterface parent;

	/* Interface functions */

	gchar *		(*get_label)		(GtkSourceCompletionProposal *proposal);

	gchar *		(*get_markup)		(GtkSourceCompletionProposal *proposal);

	gchar *		(*get_text)		(GtkSourceCompletionProposal *proposal);

	GdkPixbuf *	(*get_icon)		(GtkSourceCompletionProposal *proposal);

	const gchar *	(*get_icon_name)	(GtkSourceCompletionProposal *proposal);

	GIcon *		(*get_gicon)		(GtkSourceCompletionProposal *proposal);

	gchar *		(*get_info)		(GtkSourceCompletionProposal *proposal);

	guint		(*hash)			(GtkSourceCompletionProposal *proposal);

	gboolean	(*equal)		(GtkSourceCompletionProposal *proposal,
						 GtkSourceCompletionProposal *other);

	/* Signals */

	void		 (*changed)		(GtkSourceCompletionProposal *proposal);
};

G_MODULE_EXPORT
GType		gtk_source_completion_proposal_get_type 	(void);

G_MODULE_EXPORT
gchar *		gtk_source_completion_proposal_get_label	(GtkSourceCompletionProposal *proposal);

G_MODULE_EXPORT
gchar *		gtk_source_completion_proposal_get_markup	(GtkSourceCompletionProposal *proposal);

G_MODULE_EXPORT
gchar *		gtk_source_completion_proposal_get_text		(GtkSourceCompletionProposal *proposal);

G_MODULE_EXPORT
GdkPixbuf *	gtk_source_completion_proposal_get_icon		(GtkSourceCompletionProposal *proposal);

G_MODULE_EXPORT
const gchar *	gtk_source_completion_proposal_get_icon_name	(GtkSourceCompletionProposal *proposal);

G_MODULE_EXPORT
GIcon *		gtk_source_completion_proposal_get_gicon	(GtkSourceCompletionProposal *proposal);

G_MODULE_EXPORT
gchar *		gtk_source_completion_proposal_get_info		(GtkSourceCompletionProposal *proposal);

G_MODULE_EXPORT
void		gtk_source_completion_proposal_changed		(GtkSourceCompletionProposal *proposal);

G_MODULE_EXPORT
guint		gtk_source_completion_proposal_hash		(GtkSourceCompletionProposal *proposal);

G_MODULE_EXPORT
gboolean	gtk_source_completion_proposal_equal		(GtkSourceCompletionProposal *proposal,
								 GtkSourceCompletionProposal *other);

G_END_DECLS
