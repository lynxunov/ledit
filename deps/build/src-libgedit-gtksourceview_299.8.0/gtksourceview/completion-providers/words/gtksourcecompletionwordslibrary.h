/* SPDX-FileCopyrightText: 2009 - Jesse van den Kieboom
 * SPDX-FileCopyrightText: 2026 - Sébastien Wilmet
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */

#pragma once

#include "gtksourcecompletionwordsproposal.h"

G_BEGIN_DECLS

#define GTK_SOURCE_TYPE_COMPLETION_WORDS_LIBRARY		(gtk_source_completion_words_library_get_type ())
#define GTK_SOURCE_COMPLETION_WORDS_LIBRARY(obj)		(G_TYPE_CHECK_INSTANCE_CAST ((obj), GTK_SOURCE_TYPE_COMPLETION_WORDS_LIBRARY, GtkSourceCompletionWordsLibrary))
#define GTK_SOURCE_COMPLETION_WORDS_LIBRARY_CLASS(klass)	(G_TYPE_CHECK_CLASS_CAST ((klass), GTK_SOURCE_TYPE_COMPLETION_WORDS_LIBRARY, GtkSourceCompletionWordsLibraryClass))
#define GTK_SOURCE_IS_COMPLETION_WORDS_LIBRARY(obj)		(G_TYPE_CHECK_INSTANCE_TYPE ((obj), GTK_SOURCE_TYPE_COMPLETION_WORDS_LIBRARY))
#define GTK_SOURCE_IS_COMPLETION_WORDS_LIBRARY_CLASS(klass)	(G_TYPE_CHECK_CLASS_TYPE ((klass), GTK_SOURCE_TYPE_COMPLETION_WORDS_LIBRARY))
#define GTK_SOURCE_COMPLETION_WORDS_LIBRARY_GET_CLASS(obj)	(G_TYPE_INSTANCE_GET_CLASS ((obj), GTK_SOURCE_TYPE_COMPLETION_WORDS_LIBRARY, GtkSourceCompletionWordsLibraryClass))

typedef struct _GtkSourceCompletionWordsLibrary		GtkSourceCompletionWordsLibrary;
typedef struct _GtkSourceCompletionWordsLibraryClass	GtkSourceCompletionWordsLibraryClass;
typedef struct _GtkSourceCompletionWordsLibraryPrivate	GtkSourceCompletionWordsLibraryPrivate;

struct _GtkSourceCompletionWordsLibrary
{
	GObject parent;
	GtkSourceCompletionWordsLibraryPrivate *priv;
};

struct _GtkSourceCompletionWordsLibraryClass
{
	GObjectClass parent_class;
};

GTK_SOURCE_INTERNAL
GType		gtk_source_completion_words_library_get_type		(void);

GTK_SOURCE_INTERNAL
GtkSourceCompletionWordsLibrary *
		gtk_source_completion_words_library_new			(void);

/* Finding */
GTK_SOURCE_INTERNAL
GSequenceIter *	gtk_source_completion_words_library_find		(GtkSourceCompletionWordsLibrary  *library,
									 GtkSourceCompletionWordsProposal *proposal);

GTK_SOURCE_INTERNAL
GSequenceIter *	gtk_source_completion_words_library_find_first		(GtkSourceCompletionWordsLibrary *library,
									 const gchar                     *word,
									 gint                             len);

GTK_SOURCE_INTERNAL
GSequenceIter *	gtk_source_completion_words_library_find_next		(GSequenceIter *iter,
									 const gchar   *word,
									 gint           len);

/* Getting */
GTK_SOURCE_INTERNAL
GtkSourceCompletionWordsProposal *
		gtk_source_completion_words_library_get_proposal	(GSequenceIter *iter);

/* Adding/removing */
GTK_SOURCE_INTERNAL
GtkSourceCompletionWordsProposal *
		gtk_source_completion_words_library_add_word		(GtkSourceCompletionWordsLibrary *library,
									 const gchar                     *word);

GTK_SOURCE_INTERNAL
void		gtk_source_completion_words_library_remove_word		(GtkSourceCompletionWordsLibrary  *library,
									 GtkSourceCompletionWordsProposal *proposal);

GTK_SOURCE_INTERNAL
void		gtk_source_completion_words_library_lock		(GtkSourceCompletionWordsLibrary *library);

GTK_SOURCE_INTERNAL
void		gtk_source_completion_words_library_unlock		(GtkSourceCompletionWordsLibrary *library);

G_END_DECLS
