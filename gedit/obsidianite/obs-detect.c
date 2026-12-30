/* SPDX-FileCopyrightText: 2026 ledit contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Automatic type detection (D-DET-1). Each type has signs (regular
 * expressions over lines, with a weight); some signs are "key" signs that
 * the type needs at least one of. A type is a candidate with enough
 * different signs and score; the best candidate wins only with at least
 * twice the score of the next one. Definitive signs come first.
 */

#include "obs-detect.h"
#include <string.h>

typedef enum
{
	L_MARKDOWN, L_YAML, L_TOML, L_INI, L_SQL, L_DIFF, L_LATEX,
	L_C, L_CPP, L_CS, L_JAVA, L_KOTLIN, L_GO, L_RUST, L_JS, L_TS,
	L_PYTHON, L_RUBY, L_LUA, L_PHP, L_CSS, L_HTML, L_XML,
	N_LANGS
} Lang;

static const gchar *const lang_ids[N_LANGS] = {
	"markdown", "yaml", "toml", "ini", "sql", "diff", "latex",
	"c", "cpp", "c-sharp", "java", "kotlin", "go", "rust", "js", "typescript",
	"python3", "ruby", "lua", "php", "css", "html", "xml",
};

/* the fewest different signs and the lowest score of a candidate */
static const gint min_signs[N_LANGS] = {
	1, 2, 2, 2, 2, 2, 2,
	2, 2, 2, 2, 2, 2, 2, 2, 2,
	2, 2, 2, 2, 2, 2, 2,
};
/* YAML needs two key signs: prose has "Word: text" lines too */
static const gint min_keys[N_LANGS] = {
	1, 2, 1, 1, 1, 1, 1,
	1, 1, 1, 1, 1, 1, 1, 1, 1,
	1, 1, 1, 1, 1, 1, 1,
};
/* Markdown: one key sign of its own syntax and a score of 3 (a heading
 * before a paragraph, a link, a table); the others 5 */
static const gint min_score[N_LANGS] = {
	3, 5, 5, 5, 5, 5, 5,
	5, 5, 5, 5, 5, 5, 5, 5, 5,
	5, 5, 5, 5, 5, 5, 5,
};

#define CASELESS 1
#define KEY      2

typedef struct
{
	Lang lang;
	gint weight;     /* negative: a sign against */
	gint min_count;  /* matches needed before it counts */
	gint flags;
	const gchar *re;
} Sign;

/* Matches per sign that count (more add nothing: a long list of bullets is
 * no stronger a sign of Markdown than three). */
#define MAX_COUNT 3

static const Sign signs[] = {
	/* Markdown (1.7.0: notes are short; one clear sign of Markdown's own
	 * syntax is enough, see min_score) */
	/* a heading alone in its block: at the start, after a blank line, an
	 * HTML comment or front matter,
	 * a blank line after it (a block of "# " comment lines is not) */
	{ L_MARKDOWN, 3, 1, KEY, "(?:\\A|\\n[ \\t]*\\n|-->[ \\t]*\\n|\\n---[ \\t]*\\n)#{1,6}[ \\t]+\\S[^\\n]*\\n[ \\t]*\\n" },
	{ L_MARKDOWN, 1, 1, 0, "^#{1,6}[ \\t]+\\S" },
	{ L_MARKDOWN, 3, 1, KEY, "^[^\\s#>*=|-][^\\n]*\\n=+[ \\t]*$" },
	{ L_MARKDOWN, 2, 1, KEY, "^[A-Za-z\\x{80}-\\x{10FFFF}][^\\n]*\\n-{2,}[ \\t]*$" },
	{ L_MARKDOWN, 1, 1, 0, "^[ \\t]*[-*+][ \\t]+\\S" },
	{ L_MARKDOWN, 2, 1, KEY, "^[ \\t]{2,}[-*+][ \\t]+\\S" },
	{ L_MARKDOWN, 1, 2, 0, "^[ \\t]*\\d{1,3}[.)][ \\t]+\\S" },
	{ L_MARKDOWN, 3, 1, KEY, "^[ \\t]*(```|~~~)" },
	{ L_MARKDOWN, 3, 1, KEY, "(?<!!)\\[[^\\]\\n]+\\]\\([^)\\s]+\\)" },
	{ L_MARKDOWN, 3, 1, KEY, "!\\[[^\\]\\n]*\\]\\([^)\\s]+\\)" },
	/* [[wiki links]] in a line of text (a line of its own is TOML) */
	{ L_MARKDOWN, 3, 1, KEY, "\\S[^\\n]*\\[\\[[^\\]\\n]+\\]\\]|\\[\\[[^\\]\\n]+\\]\\][ \\t]*[^\\s]" },
	{ L_MARKDOWN, 3, 1, KEY, "^>[ \\t]*\\[![A-Za-z-]+\\]" },
	{ L_MARKDOWN, 2, 1, KEY, "^>[ \\t]?\\S" },
	{ L_MARKDOWN, 2, 1, 0, "(\\*\\*|__)[^*_\\s][^*_\\n]*(\\*\\*|__)" },
	{ L_MARKDOWN, 1, 1, 0, "(^|[\\s(])[*_][^*_\\s][^*_\\n]*[*_]($|[\\s.,;:!?)])" },
	{ L_MARKDOWN, 2, 2, KEY, "`[^`\\n]+`" },
	{ L_MARKDOWN, 1, 1, 0, "^[ \\t]*(\\*[ \\t]*){3,}$|^[ \\t]*(_[ \\t]*){3,}$|^---+[ \\t]*$" },
	{ L_MARKDOWN, 3, 1, KEY, "^[ \\t]*\\|?[ \\t]*:?-{3,}:?[ \\t]*\\|" },
	{ L_MARKDOWN, 1, 2, 0, "^[ \\t]*\\|[^\\n]*\\|[ \\t]*$" },
	{ L_MARKDOWN, 3, 1, KEY, "^[ \\t]*[-*+][ \\t]+\\[[ xX]\\]([ \\t]|$)" },
	{ L_MARKDOWN, 3, 1, KEY, "\\A---[ \\t]*\\n([^\\n]*\\n){1,60}?---[ \\t]*\\n" },
	{ L_MARKDOWN, -3, 3, 0, "[;{]$" },
	{ L_MARKDOWN, -1, 2, 0, "^[ \\t]+[A-Za-z_][\\w-]*:([ \\t]|$)" },
	{ L_MARKDOWN, -3, 1, 0, "^[ \\t]*(def|class|import|from|function|func|fn|fun|package|public|private|return|var|let|const|local)\\b[^\\n]*[:{(;=]" },

	/* YAML */
	{ L_YAML, 1, 1, 0, "^---[ \\t]*$" },
	{ L_YAML, 1, 3, 0, "^[A-Za-z_][\\w-]*:[ \\t]+[^ \\t\\n{][^\\n]*$" },
	{ L_YAML, 2, 1, KEY, "^[A-Za-z_][\\w-]*:[ \\t]*$" },
	{ L_YAML, 2, 2, KEY, "^[ \\t]+[A-Za-z_][\\w-]*:([ \\t]|$)" },
	{ L_YAML, 2, 1, 0, "^[ \\t]*-[ \\t]+[A-Za-z_][\\w-]*:[ \\t]" },
	{ L_YAML, -3, 2, 0, "[;{(]$" },
	{ L_YAML, -3, 1, 0, "^[ \\t]*[{}]" },

	/* TOML */
	{ L_TOML, 1, 1, 0, "^\\[[A-Za-z0-9_.\"-]+\\][ \\t]*$" },
	{ L_TOML, 3, 1, KEY, "^\\[\\[[A-Za-z0-9_.-]+\\]\\][ \\t]*$" },
	{ L_TOML, 2, 2, KEY, "^[A-Za-z0-9_.-]+[ \\t]*=[ \\t]*(\"|'|\\[|\\{|true\\b|false\\b|-?\\d)" },
	{ L_TOML, -3, 1, 0, "^[A-Za-z0-9_.-]+[ \\t]*=[ \\t]*(?!true\\b|false\\b)[A-Za-z][^\\n]*$" },

	/* INI */
	{ L_INI, 2, 1, KEY, "^\\[[^\\]\\n=]+\\][ \\t]*$" },
	{ L_INI, 2, 2, 0, "^[A-Za-z0-9_.-]+[ \\t]*=[ \\t]*(?!true\\b|false\\b)[A-Za-z][^\\n]*$" },
	{ L_INI, 1, 1, 0, "^;[^\\n]*" },
	{ L_INI, -3, 2, 0, "[;{(]$" },

	/* SQL */
	{ L_SQL, 3, 1, KEY | CASELESS, "^[ \\t]*SELECT\\b[^;]{1,400}?\\bFROM\\b" },
	{ L_SQL, 3, 1, KEY | CASELESS, "^[ \\t]*INSERT[ \\t]+INTO\\b" },
	{ L_SQL, 3, 1, KEY | CASELESS, "^[ \\t]*CREATE[ \\t]+(TABLE|INDEX|VIEW|DATABASE|SCHEMA|UNIQUE[ \\t]+INDEX)\\b" },
	{ L_SQL, 3, 1, KEY | CASELESS, "^[ \\t]*UPDATE[ \\t]+\\w+[ \\t]+SET\\b" },
	{ L_SQL, 3, 1, KEY | CASELESS, "^[ \\t]*DELETE[ \\t]+FROM\\b" },
	{ L_SQL, 1, 1, CASELESS, "\\bWHERE\\b" },
	{ L_SQL, 1, 1, CASELESS, "\\b(INNER|LEFT|RIGHT|OUTER|CROSS)[ \\t]+JOIN\\b|\\bJOIN\\b[^\\n]+\\bON\\b" },
	{ L_SQL, 2, 1, CASELESS, "\\b(PRIMARY[ \\t]+KEY|VARCHAR|NOT[ \\t]+NULL|AUTO_INCREMENT|GROUP[ \\t]+BY|ORDER[ \\t]+BY)\\b" },
	{ L_SQL, 1, 1, 0, ";[ \\t]*$" },

	/* diff */
	{ L_DIFF, 3, 1, KEY, "^diff --git a/" },
	{ L_DIFF, 1, 1, 0, "^--- \\S" },
	{ L_DIFF, 1, 1, 0, "^\\+\\+\\+ \\S" },
	{ L_DIFF, 3, 1, KEY, "^@@ -\\d+(,\\d+)? \\+\\d+(,\\d+)? @@" },
	{ L_DIFF, 2, 1, 0, "^index [0-9a-f]+\\.\\.[0-9a-f]+" },

	/* LaTeX */
	{ L_LATEX, 5, 1, KEY, "\\\\documentclass(\\[[^\\]]*\\])?\\{" },
	{ L_LATEX, 3, 1, KEY, "\\\\begin\\{document\\}" },
	{ L_LATEX, 3, 1, KEY, "\\\\usepackage(\\[[^\\]]*\\])?\\{" },
	{ L_LATEX, 2, 1, KEY, "^[ \\t]*\\\\(part|chapter|section|subsection|subsubsection|paragraph)\\*?\\{" },
	{ L_LATEX, 1, 1, 0, "\\\\begin\\{[a-zA-Z*]+\\}" },
	{ L_LATEX, 1, 1, 0, "\\\\end\\{[a-zA-Z*]+\\}" },
	{ L_LATEX, 1, 1, 0, "\\\\(textbf|textit|emph|cite|ref|label|item|maketitle|title|author)\\b" },

	/* C */
	{ L_C, 3, 1, KEY, "^#[ \\t]*include[ \\t]*<[\\w./]+\\.h>" },
	{ L_C, 2, 1, KEY, "^#[ \\t]*include[ \\t]*\"[\\w./-]+\"" },
	{ L_C, 2, 1, KEY, "^#[ \\t]*(define|ifdef|ifndef|endif|pragma|undef)\\b" },
	{ L_C, 2, 1, KEY, "^(static[ \\t]+)?(const[ \\t]+)?(unsigned[ \\t]+)?(int|void|char|long|short|double|float|size_t|bool|struct[ \\t]+\\w+)[ \\t]+\\**\\w+[ \\t]*\\([^)]*\\)[ \\t]*\\{?[ \\t]*$" },
	{ L_C, 2, 1, 0, "\\b(printf|fprintf|sprintf|snprintf|malloc|calloc|free|memcpy|memset|strlen|strcmp)[ \\t]*\\(" },
	{ L_C, 1, 3, 0, ";[ \\t]*$" },
	{ L_C, 1, 1, 0, "\\bstruct[ \\t]+\\w+" },
	{ L_C, 1, 1, 0, "\\w->\\w" },
	{ L_C, 1, 1, 0, "\\bNULL\\b" },
	{ L_C, 1, 1, 0, "\\bsizeof[ \\t]*\\(" },

	/* C++ (C's signs count for it too, see decide ()) */
	{ L_CPP, 3, 1, KEY, "^#[ \\t]*include[ \\t]*<(iostream|vector|string|map|unordered_map|memory|algorithm|cstdio|cstdlib|cstring|fstream|sstream|utility|array|thread|functional)>" },
	{ L_CPP, 3, 1, KEY, "\\bstd::\\w" },
	{ L_CPP, 2, 1, KEY, "^[ \\t]*template[ \\t]*<" },
	{ L_CPP, 2, 1, KEY, "^[ \\t]*(public|private|protected):[ \\t]*$" },
	{ L_CPP, 2, 1, 0, "^[ \\t]*class[ \\t]+\\w+([ \\t]*:[ \\t]*(public|private|protected)[ \\t]+\\w+)?[ \\t]*\\{?[ \\t]*$" },
	{ L_CPP, 2, 1, 0, "\\b(cout|cin|cerr|endl)\\b" },
	{ L_CPP, 1, 1, 0, "^[ \\t]*namespace[ \\t]+\\w+" },
	{ L_CPP, 1, 1, 0, "\\w::\\w" },
	{ L_CPP, 1, 1, 0, "\\bauto[ \\t]+&?\\w+[ \\t]*[=:]" },
	{ L_CPP, 1, 1, 0, "\\b(nullptr|constexpr|virtual|override)\\b" },
	{ L_CPP, -3, 1, 0, "^[ \\t]*(pub[ \\t]+)?fn[ \\t]+\\w+|^use[ \\t]+\\w+::|\\blet[ \\t]+(mut[ \\t]+)?\\w+[ \\t]*[=:]" },

	/* C# */
	{ L_CS, 3, 1, KEY, "^using[ \\t]+System(\\.[\\w.]+)?;" },
	{ L_CS, 3, 1, KEY, "\\bConsole\\.(WriteLine|Write|ReadLine|ReadKey)\\(" },
	{ L_CS, 3, 1, KEY, "\\{[ \\t]*get;[ \\t]*(private[ \\t]+)?(set|init)?;?[ \\t]*\\}" },
	{ L_CS, 2, 1, 0, "\\bvar[ \\t]+\\w+[ \\t]*=[ \\t]*new\\b" },
	{ L_CS, 1, 1, 0, "^[ \\t]*namespace[ \\t]+[\\w.]+[ \\t]*[;{]?[ \\t]*$" },
	{ L_CS, 1, 1, 0, "\\b(public|private|internal|protected)[ \\t]+(static[ \\t]+)?(async[ \\t]+)?(void|string|int|bool|Task(<[^>]*>)?)[ \\t]+\\w+[ \\t]*\\(" },
	{ L_CS, 2, 1, 0, "\\b(string|int|bool)\\[\\][ \\t]+args\\b|\\bstatic[ \\t]+void[ \\t]+Main\\b" },
	{ L_CS, 1, 1, 0, "^[ \\t]*\\[[A-Z]\\w*(\\([^)]*\\))?\\][ \\t]*$" },

	/* Java */
	{ L_JAVA, 3, 1, KEY, "^import[ \\t]+(static[ \\t]+)?javax?\\.[\\w.*]+;" },
	{ L_JAVA, 3, 1, KEY, "^package[ \\t]+[\\w.]+;" },
	{ L_JAVA, 3, 1, KEY, "\\bSystem\\.(out|err)\\.print(ln|f)?\\(" },
	{ L_JAVA, 3, 1, KEY, "\\bpublic[ \\t]+static[ \\t]+void[ \\t]+main[ \\t]*\\([ \\t]*String" },
	{ L_JAVA, 2, 1, 0, "^[ \\t]*@(Override|Deprecated|SuppressWarnings|FunctionalInterface)\\b" },
	{ L_JAVA, 1, 1, 0, "\\b(public|private|protected)[ \\t]+(static[ \\t]+)?(final[ \\t]+)?(void|String|int|boolean|long)[ \\t]+\\w+[ \\t]*\\(" },
	{ L_JAVA, 1, 1, 0, "\\bString\\[\\]|\\bArrayList<|\\bHashMap<" },
	{ L_JAVA, 1, 3, 0, ";[ \\t]*$" },

	/* Kotlin */
	{ L_KOTLIN, 3, 1, KEY, "^[ \\t]*((private|public|internal|override|suspend|inline)[ \\t]+)*fun[ \\t]+(<[^>]*>[ \\t]*)?[\\w.]+[ \\t]*\\(" },
	{ L_KOTLIN, 2, 1, KEY, "^[ \\t]*val[ \\t]+\\w+" },
	{ L_KOTLIN, 3, 1, KEY, "^import[ \\t]+kotlinx?\\." },
	{ L_KOTLIN, 3, 1, KEY, "\\bdata[ \\t]+class\\b" },
	{ L_KOTLIN, 1, 1, 0, "\\bprintln\\(" },
	{ L_KOTLIN, 2, 1, 0, "\\bwhen[ \\t]*(\\([^)]*\\))?[ \\t]*\\{" },
	{ L_KOTLIN, 1, 1, 0, ":[ \\t]*(Int|String|Boolean|Unit|Long|Double|List<|Map<)" },
	{ L_KOTLIN, 1, 1, 0, "\\?\\.|\\?:" },
	{ L_KOTLIN, -2, 3, 0, ";[ \\t]*$" },

	/* Go */
	{ L_GO, 3, 1, KEY, "^package[ \\t]+\\w+[ \\t]*$" },
	{ L_GO, 3, 1, KEY, "^func[ \\t]+(\\([^)]*\\)[ \\t]*)?\\w+[ \\t]*\\(" },
	{ L_GO, 2, 1, 0, "^import[ \\t]*\\([ \\t]*$|^import[ \\t]+\"[\\w./-]+\"" },
	{ L_GO, 2, 1, 0, "\\bfmt\\.\\w+\\(" },
	{ L_GO, 1, 1, 0, ":=" },
	{ L_GO, 1, 1, 0, "\\bgo[ \\t]+func\\b|\\bchan[ \\t]|\\bdefer[ \\t]" },
	{ L_GO, 1, 1, 0, "\\berr[ \\t]*!=[ \\t]*nil\\b" },

	/* Rust */
	{ L_RUST, 3, 1, KEY, "^[ \\t]*(pub([ \\t]*\\([^)]*\\))?[ \\t]+)?(async[ \\t]+)?fn[ \\t]+\\w+(<[^>]*>)?[ \\t]*\\(" },
	{ L_RUST, 3, 1, KEY, "\\blet[ \\t]+mut\\b" },
	{ L_RUST, 3, 1, KEY, "^use[ \\t]+(std|crate|super|self)::" },
	{ L_RUST, 2, 1, 0, "\\b(println|print|eprintln|format|vec|panic|assert|assert_eq|write|writeln)![ \\t]*[(\\[]" },
	{ L_RUST, 2, 1, 0, "^[ \\t]*impl\\b" },
	{ L_RUST, 1, 1, 0, "->[ \\t]*(Self|Option|Result|Vec|&|i32|i64|u8|u32|u64|usize|String|bool)\\b" },
	{ L_RUST, 2, 1, 0, "&mut[ \\t]|&self\\b" },
	{ L_RUST, 1, 1, 0, "\\bmatch[ \\t]+[\\w.&]+[ \\t]*\\{" },
	{ L_RUST, 3, 1, KEY, "^[ \\t]*#\\[(derive|cfg|test|allow|inline)\\b" },
	{ L_RUST, 1, 1, 0, "\\b(Some|Ok|Err)\\(|::new\\(" },

	/* JavaScript (its signs count for TypeScript too, see decide ()) */
	{ L_JS, 2, 1, KEY, "\\bfunction[ \\t]*\\*?[ \\t]*\\w*[ \\t]*\\([^)]*\\)[ \\t]*\\{" },
	{ L_JS, 2, 1, KEY, "^[ \\t]*(export[ \\t]+)?(const|let)[ \\t]+[\\w{}\\[\\], ]+[ \\t]*=" },
	{ L_JS, 1, 1, 0, "=>" },
	{ L_JS, 3, 1, KEY, "\\bconsole\\.(log|error|warn|info)\\(" },
	{ L_JS, 2, 1, 0, "\\brequire\\([ \\t]*['\"][^'\"]+['\"][ \\t]*\\)[ \\t]*;?[ \\t]*$" },
	{ L_JS, 2, 1, KEY, "\\bmodule\\.exports\\b|^[ \\t]*export[ \\t]+(default|const|function|class|async)\\b" },
	{ L_JS, 2, 1, KEY, "^import[ \\t]+[^\\n]*[ \\t]from[ \\t]+['\"]" },
	{ L_JS, 2, 1, 0, "\\b(document|window)\\.\\w+" },
	{ L_JS, 2, 1, 0, "[\\w)\\]][ \\t]*(===|!==)[ \\t]*[^=\\s]" },

	/* TypeScript only */
	{ L_TS, 3, 1, KEY, "^[ \\t]*(export[ \\t]+)?interface[ \\t]+\\w+(<[^>]*>)?[ \\t]*(extends[ \\t]+[\\w, <>]+)?\\{" },
	{ L_TS, 3, 1, KEY, "^[ \\t]*(export[ \\t]+)?type[ \\t]+\\w+(<[^>]*>)?[ \\t]*=" },
	{ L_TS, 2, 1, KEY, "[\\w)][ \\t]*\\??:[ \\t]*(string|number|boolean|void|any|unknown|never|bigint)(\\[\\])?\\b" },
	{ L_TS, 2, 1, 0, "\\bas[ \\t]+const\\b|\\breadonly[ \\t]+\\w|^[ \\t]*(public|private|protected)[ \\t]+(readonly[ \\t]+)?\\w+[ \\t]*[:=]" },
	{ L_TS, 1, 1, 0, "\\benum[ \\t]+\\w+[ \\t]*\\{" },

	/* Python */
	{ L_PYTHON, 3, 1, KEY, "^[ \\t]*(async[ \\t]+)?def[ \\t]+\\w+[ \\t]*\\([^\\n]*\\)[ \\t]*(->[ \\t]*[^:\\n]+)?:[ \\t]*(#[^\\n]*)?$" },
	{ L_PYTHON, 2, 1, KEY, "^(from[ \\t]+[\\w.]+[ \\t]+import[ \\t]+[\\w., ()*]+|import[ \\t]+[\\w.]+([ \\t]+as[ \\t]+\\w+)?(,[ \\t]*[\\w.]+)*)[ \\t]*$" },
	{ L_PYTHON, 3, 1, KEY, "^if[ \\t]+__name__[ \\t]*==" },
	{ L_PYTHON, 2, 1, KEY, "^[ \\t]*(class[ \\t]+\\w+(\\([^)]*\\))?|elif[ \\t][^\\n]*|else|try|finally|except[^\\n]*|with[ \\t][^\\n]*|for[ \\t][^\\n]*[ \\t]in[ \\t][^\\n]*|while[ \\t][^\\n]*|if[ \\t][^\\n]*)[ \\t]*:[ \\t]*$" },
	{ L_PYTHON, 2, 1, 0, "\\bself\\.\\w+" },
	{ L_PYTHON, 1, 1, 0, "\\bprint\\(" },
	{ L_PYTHON, 1, 1, 0, "\\b(None|True|False)\\b" },
	{ L_PYTHON, -2, 3, 0, "[;{]$" },

	/* Ruby */
	{ L_RUBY, 2, 1, KEY, "^[ \\t]*def[ \\t]+(self\\.)?[\\w?!=]+[ \\t]*(\\([^)]*\\))?[ \\t]*$" },
	{ L_RUBY, 1, 1, 0, "^[ \\t]*end[ \\t]*$" },
	{ L_RUBY, 2, 1, 0, "^[ \\t]*puts[ \\t]+" },
	{ L_RUBY, 3, 1, KEY, "^require(_relative)?[ \\t]+['\"]" },
	{ L_RUBY, 3, 1, KEY, "\\.each(_with_index)?[ \\t]+do[ \\t]*\\||\\bdo[ \\t]*\\|[^|\\n]*\\|[ \\t]*$" },
	{ L_RUBY, 3, 1, KEY, "\\battr_(accessor|reader|writer)\\b" },
	{ L_RUBY, 2, 1, 0, "^[ \\t]*class[ \\t]+\\w+[ \\t]*<[ \\t]*[\\w:]+" },
	{ L_RUBY, 1, 1, 0, "@\\w+[ \\t]*=[^=]" },
	{ L_RUBY, 2, 1, 0, "^[ \\t]*(elsif|unless)\\b" },

	/* Lua */
	{ L_LUA, 3, 1, KEY, "^[ \\t]*local[ \\t]+(function[ \\t]+)?\\w+" },
	{ L_LUA, 2, 1, KEY, "^[ \\t]*(local[ \\t]+)?function[ \\t]+[\\w.:]+[ \\t]*\\([^)]*\\)[ \\t]*$" },
	{ L_LUA, 2, 1, 0, "\\bthen[ \\t]*$" },
	{ L_LUA, 2, 1, 0, "^[ \\t]*elseif\\b" },
	{ L_LUA, 2, 1, 0, "~=" },
	{ L_LUA, 1, 1, 0, "^[ \\t]*--[^-\\n]" },
	{ L_LUA, 1, 1, 0, "^[ \\t]*end[ \\t]*$" },
	{ L_LUA, 1, 1, 0, "\\bnil\\b" },

	/* PHP (besides "<?php") */
	{ L_PHP, 3, 1, KEY, "\\$this->" },
	{ L_PHP, 3, 1, KEY, "\\bfunction[ \\t]+\\w+[ \\t]*\\([ \\t]*(\\??\\w+[ \\t]+)?\\$" },
	{ L_PHP, 2, 2, 0, "\\$\\w+[ \\t]*=[^=]" },
	{ L_PHP, 1, 1, 0, "\\becho[ \\t]+[\"'$]" },

	/* CSS */
	{ L_CSS, 2, 1, KEY, "^[ \\t]*([.#]?[A-Za-z][\\w-]*|\\*|:root)([ \\t]*[,>+~]?[ \\t]*[.#:]{0,2}[\\w-]+(\\([^)]*\\))?)*[ \\t]*\\{[ \\t]*$" },
	{ L_CSS, 2, 2, KEY, "^[ \\t]*-?[a-z][a-z-]*[ \\t]*:[ \\t]*[^;{}\\n]+;[ \\t]*$" },
	{ L_CSS, 3, 1, KEY, "^@(media|import|font-face|keyframes|charset|supports|layer)\\b" },
	{ L_CSS, 2, 1, 0, "\\d(px|em|rem|vh|vw|pt)\\b" },
	{ L_CSS, 1, 1, 0, "#[0-9a-fA-F]{3,8}\\b" },
	{ L_CSS, 2, 1, 0, "!important\\b" },
	{ L_CSS, -3, 1, 0, "\\(\\)[ \\t]*\\{|\\breturn\\b|=>|\\bfunction\\b" },

	/* HTML (besides "<!DOCTYPE html>") */
	{ L_HTML, 3, 1, KEY | CASELESS, "<html[\\s>]" },
	{ L_HTML, 3, 1, KEY | CASELESS, "<(head|body)[\\s>]" },
	{ L_HTML, 2, 2, KEY | CASELESS, "<(div|span|p|a|ul|ol|li|h[1-6]|table|tr|td|th|img|br|script|style|meta|link|form|input|button|section|nav)\\b[^>\\n]*>" },
	{ L_HTML, 2, 1, CASELESS, "</(div|span|p|a|ul|ol|li|h[1-6]|table|tr|td|script|style|form|section|nav)>" },

	/* XML (besides "<?xml") */
	{ L_XML, 3, 1, KEY, "\\bxmlns(:\\w+)?=[\"']" },
	{ L_XML, 2, 1, KEY, "<[A-Za-z_][\\w.-]*:[\\w.-]+[\\s/>]" },
	{ L_XML, 1, 2, 0, "</[A-Za-z_][\\w.:-]*>" },
	{ L_XML, 1, 1, 0, "<[A-Za-z_][\\w.:-]*(\\s+[\\w:.-]+=\"[^\"]*\")+\\s*/?>" },
};

static GRegex *compiled[G_N_ELEMENTS (signs)];
static GRegex *modeline_re;

static void
compile_all (void)
{
	static gsize done = 0;

	if (g_once_init_enter (&done))
	{
		gsize i;

		for (i = 0; i < G_N_ELEMENTS (signs); i++)
		{
			GError *error = NULL;
			GRegexCompileFlags f = G_REGEX_MULTILINE | G_REGEX_OPTIMIZE;

			if (signs[i].flags & CASELESS)
			{
				f |= G_REGEX_CASELESS;
			}
			compiled[i] = g_regex_new (signs[i].re, f, 0, &error);
			if (compiled[i] == NULL)
			{
				g_critical ("obs-detect: sign %u: %s", (guint) i, error->message);
				g_error_free (error);
			}
		}
		modeline_re = g_regex_new ("(\\b(vi|vim|ex):[^\\n]*\\b(ft|filetype|syntax)=\\w)|"
		                           "(-\\*-[^\\n]*\\bmode:[ \\t]*[\\w+-]+[^\\n]*-\\*-)|"
		                           "(-\\*-[ \\t]*[\\w+-]+[ \\t]*-\\*-)|"
		                           "(\\bkate:[^\\n]*\\bhl[ \\t]+\\w)",
		                           G_REGEX_OPTIMIZE, 0, NULL);
		g_once_init_leave (&done, 1);
	}
}

/* --- JSON (RFC 8259), iterative-recursive with a depth limit ------------ */

typedef struct
{
	const gchar *p;
	const gchar *end;
	gint depth;
	gint members;   /* members/elements of the outermost value */
} JsonParser;

static void
json_ws (JsonParser *j)
{
	while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' || *j->p == '\n' || *j->p == '\r'))
	{
		j->p++;
	}
}

static gboolean json_value (JsonParser *j);

static gboolean
json_string (JsonParser *j)
{
	if (j->p >= j->end || *j->p != '"')
	{
		return FALSE;
	}
	j->p++;
	while (j->p < j->end)
	{
		guchar c = (guchar) *j->p;

		if (c == '"')
		{
			j->p++;
			return TRUE;
		}
		if (c < 0x20)
		{
			return FALSE;
		}
		if (c == '\\')
		{
			j->p++;
			if (j->p >= j->end)
			{
				return FALSE;
			}
			if (*j->p == 'u')
			{
				gint k;

				for (k = 1; k <= 4; k++)
				{
					if (j->p + k >= j->end || !g_ascii_isxdigit (j->p[k]))
					{
						return FALSE;
					}
				}
				j->p += 4;
			}
			else if (strchr ("\"\\/bfnrt", *j->p) == NULL || *j->p == '\0')
			{
				return FALSE;
			}
		}
		j->p++;
	}
	return FALSE;
}

static gboolean
json_number (JsonParser *j)
{
	const gchar *start = j->p;

	if (j->p < j->end && *j->p == '-')
	{
		j->p++;
	}
	if (j->p >= j->end || !g_ascii_isdigit (*j->p))
	{
		return FALSE;
	}
	if (*j->p == '0')
	{
		j->p++;
	}
	else
	{
		while (j->p < j->end && g_ascii_isdigit (*j->p))
		{
			j->p++;
		}
	}
	if (j->p < j->end && *j->p == '.')
	{
		j->p++;
		if (j->p >= j->end || !g_ascii_isdigit (*j->p))
		{
			return FALSE;
		}
		while (j->p < j->end && g_ascii_isdigit (*j->p))
		{
			j->p++;
		}
	}
	if (j->p < j->end && (*j->p == 'e' || *j->p == 'E'))
	{
		j->p++;
		if (j->p < j->end && (*j->p == '+' || *j->p == '-'))
		{
			j->p++;
		}
		if (j->p >= j->end || !g_ascii_isdigit (*j->p))
		{
			return FALSE;
		}
		while (j->p < j->end && g_ascii_isdigit (*j->p))
		{
			j->p++;
		}
	}
	return j->p > start;
}

static gboolean
json_literal (JsonParser *j,
              const gchar *word)
{
	gsize n = strlen (word);

	if ((gsize) (j->end - j->p) >= n && memcmp (j->p, word, n) == 0)
	{
		j->p += n;
		return TRUE;
	}
	return FALSE;
}

static gboolean
json_container (JsonParser *j,
                gchar close)
{
	gboolean object = close == '}';
	gboolean outer = j->depth == 1;

	j->p++;
	json_ws (j);
	if (j->p < j->end && *j->p == close)
	{
		j->p++;
		return TRUE;
	}
	for (;;)
	{
		if (object)
		{
			if (!json_string (j))
			{
				return FALSE;
			}
			json_ws (j);
			if (j->p >= j->end || *j->p != ':')
			{
				return FALSE;
			}
			j->p++;
		}
		if (!json_value (j))
		{
			return FALSE;
		}
		if (outer)
		{
			j->members++;
		}
		json_ws (j);
		if (j->p >= j->end)
		{
			return FALSE;
		}
		if (*j->p == close)
		{
			j->p++;
			return TRUE;
		}
		if (*j->p != ',')
		{
			return FALSE;
		}
		j->p++;
		json_ws (j);
	}
}

static gboolean
json_value (JsonParser *j)
{
	gboolean ok;

	json_ws (j);
	if (j->p >= j->end)
	{
		return FALSE;
	}
	switch (*j->p)
	{
		case '{':
		case '[':
			if (++j->depth > 512)
			{
				return FALSE;
			}
			ok = json_container (j, *j->p == '{' ? '}' : ']');
			j->depth--;
			return ok;
		case '"':
			return json_string (j);
		case 't':
			return json_literal (j, "true");
		case 'f':
			return json_literal (j, "false");
		case 'n':
			return json_literal (j, "null");
		default:
			return json_number (j);
	}
}

gboolean
obs_detect_is_json (const gchar *text,
                    gsize        len)
{
	JsonParser j = { text, text + len, 0, 0 };

	json_ws (&j);
	if (j.p >= j.end || (*j.p != '{' && *j.p != '['))
	{
		return FALSE;
	}
	if (!json_value (&j))
	{
		return FALSE;
	}
	json_ws (&j);
	/* a whole value, with something in it ("{}" or "[1]" alone are no
	 * sign of anything) */
	return j.p == j.end && j.members >= 1 && !(text[0] == '[' && j.members < 2);
}

/* --- definitive signs ---------------------------------------------------- */

static const gchar *
shebang_language (const gchar *text,
                  gsize        len)
{
	static const struct { const gchar *name; const gchar *id; } map[] = {
		{ "python", "python3" }, { "python3", "python3" }, { "python2", "python" },
		{ "pypy", "python3" }, { "pypy3", "python3" },
		{ "sh", "sh" }, { "bash", "sh" }, { "dash", "sh" }, { "zsh", "sh" }, { "ksh", "sh" },
		{ "ash", "sh" }, { "busybox", "sh" },
		{ "perl", "perl" }, { "ruby", "ruby" }, { "node", "js" }, { "nodejs", "js" },
		{ "deno", "typescript" }, { "bun", "js" }, { "ts-node", "typescript" },
		{ "lua", "lua" }, { "luajit", "lua" }, { "php", "php" }, { "tclsh", "tcl" }, { "wish", "tcl" },
		{ "awk", "awk" }, { "gawk", "awk" }, { "make", "makefile" }, { "Rscript", "r" },
		{ "julia", "julia" }, { "fish", "sh" },
	};
	const gchar *nl = memchr (text, '\n', len);
	gchar *line;
	gchar **words;
	const gchar *prog = NULL;
	const gchar *id = NULL;
	gint i;

	if (len < 3 || text[0] != '#' || text[1] != '!')
	{
		return NULL;
	}
	line = g_strndup (text + 2, (gsize) ((nl != NULL ? nl : text + len) - (text + 2)));
	words = g_strsplit_set (g_strstrip (line), " \t", -1);
	for (i = 0; words[i] != NULL; i++)
	{
		const gchar *base;

		if (words[i][0] == '\0' || words[i][0] == '-')
		{
			continue;
		}
		base = strrchr (words[i], '/');
		base = base != NULL ? base + 1 : words[i];
		if (strcmp (base, "env") == 0 && prog == NULL)
		{
			continue;
		}
		prog = base;
		break;
	}
	if (prog != NULL)
	{
		gsize k;
		gchar *name = g_strdup (prog);
		gsize n = strlen (name);

		/* python3.12, lua5.4, ruby3.2 */
		while (n > 0 && (g_ascii_isdigit (name[n - 1]) || name[n - 1] == '.'))
		{
			name[--n] = '\0';
		}
		for (k = 0; k < G_N_ELEMENTS (map) && id == NULL; k++)
		{
			if (strcmp (map[k].name, prog) == 0 || strcmp (map[k].name, name) == 0)
			{
				id = map[k].id;
			}
		}
		/* "python" alone runs Python 3 on current systems */
		g_free (name);
	}
	g_strfreev (words);
	g_free (line);
	return id;
}

static const gchar *
skip_ws (const gchar *p,
         const gchar *end)
{
	if (end - p >= 3 && (guchar) p[0] == 0xEF && (guchar) p[1] == 0xBB && (guchar) p[2] == 0xBF)
	{
		p += 3;
	}
	while (p < end && g_ascii_isspace (*p))
	{
		p++;
	}
	return p;
}

static gboolean
starts_with_ci (const gchar *p,
                const gchar *end,
                const gchar *word)
{
	gsize n = strlen (word);

	return (gsize) (end - p) >= n && g_ascii_strncasecmp (p, word, n) == 0;
}

gboolean
obs_detect_has_modeline (const gchar *text,
                         gsize        len)
{
	const gchar *end = text + len;
	const gchar *head_end = text;
	const gchar *tail_start = end;
	gint n;
	gboolean found;

	/* the expressions work on UTF-8: invalid text has no modeline
	 * (found by fuzz-detect) */
	if (!g_utf8_validate_len (text, len, NULL))
	{
		return FALSE;
	}
	compile_all ();
	for (n = 0; n < 5 && head_end < end; n++)
	{
		const gchar *nl = memchr (head_end, '\n', (gsize) (end - head_end));

		head_end = nl != NULL ? nl + 1 : end;
	}
	for (n = 0; n < 6 && tail_start > text; n++)
	{
		tail_start--;
		while (tail_start > text && tail_start[-1] != '\n')
		{
			tail_start--;
		}
	}
	found = g_regex_match_full (modeline_re, text, head_end - text, 0, 0, NULL, NULL);
	if (tail_start < head_end)
	{
		tail_start = head_end;
	}
	if (!found && tail_start < end)
	{
		found = g_regex_match_full (modeline_re, tail_start, end - tail_start, 0, 0, NULL, NULL);
	}
	return found;
}

/* --- the judgement -------------------------------------------------------- */

typedef struct
{
	gint score;
	gint signs;
	gint keys;
} Tally;

static gboolean
is_candidate (const Tally *t,
              Lang l)
{
	return t->keys >= min_keys[l] && t->signs >= min_signs[l] && t->score >= min_score[l];
}

static const gchar *
decide (const gchar *text,
        gsize        len)
{
	Tally t[N_LANGS];
	gsize i;
	gint best = -1;
	gint second = -1;
	gint l;

	memset (t, 0, sizeof t);
	compile_all ();
	for (i = 0; i < G_N_ELEMENTS (signs); i++)
	{
		GMatchInfo *mi = NULL;
		gint count = 0;
		const Sign *s = &signs[i];

		if (compiled[i] == NULL)
		{
			continue;
		}
		if (g_regex_match_full (compiled[i], text, (gssize) len, 0, 0, &mi, NULL))
		{
			while (g_match_info_matches (mi) && count < MAX (MAX_COUNT, s->min_count))
			{
				count++;
				g_match_info_next (mi, NULL);
			}
		}
		g_match_info_free (mi);
		if (count < s->min_count)
		{
			continue;
		}
		if (s->weight < 0)
		{
			t[s->lang].score += s->weight * MIN (count, MAX_COUNT);
			continue;
		}
		t[s->lang].score += s->weight * MIN (count, MAX_COUNT);
		t[s->lang].signs++;
		if (s->flags & KEY)
		{
			t[s->lang].keys++;
		}
	}

	/* C++ is C with more: with a sign of its own, C's signs are its too */
	if (t[L_CPP].keys > 0)
	{
		t[L_CPP].score += MAX (t[L_C].score, 0);
		t[L_CPP].signs += t[L_C].signs;
		t[L_CPP].keys += t[L_C].keys;
		memset (&t[L_C], 0, sizeof t[L_C]);
	}
	/* the same for TypeScript and JavaScript */
	if (t[L_TS].keys > 0)
	{
		t[L_TS].score += MAX (t[L_JS].score, 0);
		t[L_TS].signs += t[L_JS].signs;
		t[L_TS].keys += t[L_JS].keys;
		memset (&t[L_JS], 0, sizeof t[L_JS]);
	}
	else
	{
		memset (&t[L_TS], 0, sizeof t[L_TS]);
	}

	if (g_getenv ("OBS_DETECT_DEBUG") != NULL)
	{
		for (l = 0; l < N_LANGS; l++)
		{
			if (t[l].score != 0 || t[l].signs != 0)
			{
				g_printerr ("  %-10s score %3d signs %d keys %d\n", lang_ids[l], t[l].score, t[l].signs, t[l].keys);
			}
		}
	}
	for (l = 0; l < N_LANGS; l++)
	{
		if (!is_candidate (&t[l], (Lang) l))
		{
			continue;
		}
		if (best < 0 || t[l].score > t[best].score)
		{
			second = best;
			best = l;
		}
		else if (second < 0 || t[l].score > t[second].score)
		{
			second = l;
		}
	}
	if (best < 0)
	{
		return NULL;
	}
	/* a second type close by: unclear */
	if (second >= 0 && t[second].score * 2 > t[best].score)
	{
		return NULL;
	}
	/* other types with a key and a second sign that are no candidates
	 * still weigh: they must stay below half the score as well (one kind
	 * of sign alone, like "# " lines that are Python comments, does not) */
	for (l = 0; l < N_LANGS; l++)
	{
		if (l != best && t[l].keys > 0 && t[l].signs >= 2 && t[l].score * 2 > t[best].score)
		{
			return NULL;
		}
	}
	return lang_ids[best];
}

const gchar *
obs_detect_language (const gchar *text,
                     gsize        len)
{
	const gchar *end;
	const gchar *p;
	const gchar *id;
	gsize sample;

	if (text == NULL || len == 0 || !g_utf8_validate_len (text, MIN (len, (gsize) OBS_DETECT_JSON_MAX), NULL))
	{
		return NULL;
	}
	end = text + len;

	/* a "#!" line names the interpreter */
	id = shebang_language (text, len);
	if (id != NULL)
	{
		return id;
	}

	p = skip_ws (text, end);
	if (p >= end)
	{
		return NULL;
	}
	if (starts_with_ci (p, end, "<?php"))
	{
		return "php";
	}
	if (starts_with_ci (p, end, "<!doctype html"))
	{
		return "html";
	}
	if (starts_with_ci (p, end, "<?xml"))
	{
		return "xml";
	}
	if ((*p == '{' || *p == '[') && len <= OBS_DETECT_JSON_MAX && obs_detect_is_json (p, (gsize) (end - p)))
	{
		return "json";
	}

	/* the other types: the first OBS_DETECT_SAMPLE characters */
	sample = len;
	if (g_utf8_strlen (text, (gssize) MIN (len, (gsize) OBS_DETECT_SAMPLE * 4)) > OBS_DETECT_SAMPLE)
	{
		sample = (gsize) (g_utf8_offset_to_pointer (text, OBS_DETECT_SAMPLE) - text);
	}
	if (!g_utf8_validate_len (text, sample, NULL))
	{
		return NULL;
	}
	/* code blocks of Markdown are no signs of their language: blanked */
	if ((sample >= 3 && strncmp (text, "```", 3) == 0) || g_strstr_len (text, (gssize) sample, "\n```") != NULL ||
	    g_strstr_len (text, (gssize) sample, "\n~~~") != NULL)
	{
		gchar *copy = g_strndup (text, sample);
		gchar *q = copy;
		gchar fence = 0;

		while (*q != '\0')
		{
			gchar *nl = strchr (q, '\n');
			gsize n = nl != NULL ? (gsize) (nl - q) : strlen (q);

			if (n >= 3 && (strncmp (q, "```", 3) == 0 || strncmp (q, "~~~", 3) == 0) &&
			    (fence == 0 || q[0] == fence))
			{
				fence = fence == 0 ? q[0] : 0;
			}
			else if (fence != 0)
			{
				memset (q, ' ', n);
			}
			q = nl != NULL ? nl + 1 : q + n;
		}
		id = decide (copy, sample);
		g_free (copy);
		return id;
	}
	return decide (text, sample);
}
