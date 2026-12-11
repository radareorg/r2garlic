#include "r2garlic.h"
#include "memstream.h"

#include <r_core.h>
#include <r_config.h>
#include <r_cons.h>
#include <r_io.h>
#include <r_bin.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/jd_context.h"
#include "parser/dex/metadata.h"
#include "parser/dex/dex.h"
#include "dalvik/dex_decompile.h"
#include "dalvik/dex_structure.h"
#include "dalvik/dex_class.h"
#include "dalvik/dex_dump.h"
#include "dalvik/dex_smali.h"
#include "decompiler/expression_writter.h"
#include "decompiler/structure.h"
#include "decompiler/method.h"
#include "libs/memory/mem_pool.h"
#include "common/types.h"
#include "common/str_tools.h"
#include "libs/list/list.h"
#include "libs/trie/trie_tree.h"

static void set_node_output_stream(jd_node *node, FILE *stream);

static void set_source_file_output_stream(jsource_file *jf, FILE *stream) {
	if (!jf) {
		return;
	}
	jf->source = stream;
	if (!jf->blocks) {
		return;
	}
	for (size_t i = 0; i < jf->blocks->size; i++) {
		set_node_output_stream (lget_obj (jf->blocks, i), stream);
	}
}

static void set_node_output_stream(jd_node *node, FILE *stream) {
	if (!node) {
		return;
	}
	if ((node->type == JD_NODE_CLASS_ROOT ||
		node->type == JD_NODE_PACKAGE_IMPORT ||
		node->type == JD_NODE_CLASS ||
		node->type == JD_NODE_FIELD) &&
		node->data) {
		jsource_file *jf = (jsource_file *)node->data;
		if (jf->source != stream) {
			set_source_file_output_stream (jf, stream);
		}
	}
	if (!node->children) {
		return;
	}
	for (size_t i = 0; i < node->children->size; i++) {
		set_node_output_stream (lget_obj (node->children, i), stream);
	}
}

static const char *help_msg[] = {
	"Usage: pd:G[cmd] [args]",
	"",
	"Garlic DEX/Dalvik decompiler plugin for radare2",
	"",
	"  pd:G            Decompile the method at current seek",
	"  pd:Gc           Decompile the full class at current seek",
	"  pd:Ga           Decompile all classes in the DEX",
	"  pd:Gi           Show DEX file info (dexdump)",
	"  pd:Gs           Output smali for current class",
	"  pd:G?           Show this help",
	"",
	"Config:",
	"  e r2garlic.show_imports=false  Hide imports in pd:G output",
	"  e r2garlic.cache=false         Parse the DEX again on every call",
	"  e r2garlic.cache.classes=16    Decompiled classes kept between calls",
	"",
	"Only works on DEX files (format=dex, arch=dalvik).",
	NULL
};

static void print_help(RCore *core) {
	int i;
	for (i = 0; help_msg[i]; i++) {
		r_cons_println (core->cons, help_msg[i]);
	}
}

static bool is_dex_file(RCore *core) {
	RBinInfo *bi = r_bin_get_info (core->bin);
	if (bi) {
		if (bi->lang && !strcmp (bi->lang, "dalvik")) {
			return true;
		}
		if (bi->rclass && !strcmp (bi->rclass, "DEX CLASS")) {
			return true;
		}
	}
	const char *format = r_config_get (core->config, "bin.format");
	if (format && !strcmp (format, "dex")) {
		return true;
	}
	const char *arch = r_config_get (core->config, "bin.arch");
	if (arch && !strcmp (arch, "dalvik")) {
		return true;
	}
	return false;
}

static char *get_file_path(RCore *core) {
	RBinInfo *bi = r_bin_get_info (core->bin);
	if (bi && bi->file) {
		return strdup (bi->file);
	}
	const char *fp = r_config_get (core->config, "file.path");
	if (fp && *fp) {
		return strdup (fp);
	}
	return NULL;
}

static ut8 *get_file_bytes(RCore *core, size_t *out_size) {
	ut64 sz = r_io_size (core->io);
	if (sz == 0 || sz == UT64_MAX) {
		return NULL;
	}
	ut8 *buf = malloc ((size_t)sz);
	if (!buf) {
		return NULL;
	}
	bool ok = r_io_read_at (core->io, 0, buf, (int)sz);
	if (!ok) {
		free (buf);
		return NULL;
	}
	*out_size = (size_t)sz;
	return buf;
}

static char *decompile_class_to_string(jd_dex *dex, dex_class_def *cf) {
	R2GarlicMemStream ms;
	if (!mem_stream_open (&ms)) {
		return NULL;
	}
	jsource_file *jf = dex_class_inside (dex, cf, NULL);
	if (!jf) {
		mem_stream_discard (&ms);
		return NULL;
	}
	if (jf->parent != NULL) {
		mem_stream_discard (&ms);
		return NULL;
	}
	set_source_file_output_stream (jf, ms.stream);
	writter_for_class (jf, NULL);
	set_source_file_output_stream (jf, NULL);
	return mem_stream_close (&ms);
}

static void find_class_name_from_type(jd_meta_dex *meta, u4 class_idx, char *out, size_t out_size) {
	string name = dex_str_of_type_id (meta, class_idx);
	if (name) {
		const char *p = name;
		if (*p == 'L') {
			p++;
		}
		size_t i = 0;
		while (*p && *p != ';' && i < out_size - 1) {
			out[i++] = (*p == '/')? '.': *p;
			p++;
		}
		out[i] = '\0';
	} else {
		snprintf (out, out_size, "class_%u", class_idx);
	}
}

static bool get_r2_class_name(RCore *core, char *out, size_t out_size) {
	char *ic_result = r_core_cmd_str (core, "ic.");
	if (!ic_result || !*ic_result) {
		free (ic_result);
		return false;
	}
	char *first_line = ic_result;
	char *nl = strchr (first_line, '\n');
	if (nl) {
		*nl = '\0';
	}
	char *colon = strchr (first_line, ':');
	if (!colon) {
		free (ic_result);
		return false;
	}
	const char *classname = colon + 1;
	while (*classname == ':') {
		classname++;
	}
	size_t i = 0;
	while (*classname && *classname != '.' && *classname != ';' && i < out_size - 2) {
		out[i++] = *classname++;
	}
	out[i++] = ';';
	out[i] = '\0';
	free (ic_result);
	return (i > 1);
}

static int find_class_by_name(jd_meta_dex *meta, const char *dex_type_name) {
	dex_header *hdr = meta->header;
	for (int i = 0; i < (int)hdr->class_defs_size; i++) {
		dex_class_def *cf = &meta->class_defs[i];
		string name = dex_str_of_type_id (meta, cf->class_idx);
		if (name && strcmp (name, dex_type_name) == 0) {
			return i;
		}
	}
	return -1;
}

static int find_class_at_seek(jd_meta_dex *meta, ut64 seek_addr) {
	dex_header *hdr = meta->header;
	int found = -1;
	for (int i = 0; i < (int)hdr->class_defs_size; i++) {
		dex_class_def *cf = &meta->class_defs[i];
		if (cf->is_inner || cf->is_anonymous) {
			continue;
		}
		if (cf->class_data_off != 0 && cf->class_data_off <= seek_addr) {
			if (found == -1 || cf->class_data_off > meta->class_defs[found].class_data_off) {
				found = i;
			}
		}
	}
	if (found == -1) {
		for (int i = 0; i < (int)hdr->class_defs_size; i++) {
			dex_class_def *cf = &meta->class_defs[i];
			if (cf->is_inner || cf->is_anonymous) {
				continue;
			}
			found = i;
			break;
		}
	}
	return found;
}

static bool get_r2_method_name(RCore *core, char *out, size_t out_size) {
	char *ic_result = r_core_cmd_str (core, "ic.");
	if (!ic_result || !*ic_result) {
		free (ic_result);
		return false;
	}
	char *first_line = ic_result;
	char *nl = strchr (first_line, '\n');
	if (nl) {
		*nl = '\0';
	}
	const char *marker = strstr (first_line, ".method.");
	if (!marker) {
		marker = strstr (first_line, ".method ");
	}
	if (!marker) {
		free (ic_result);
		return false;
	}
	const char *method_start = marker + strlen (".method.");
	const char *paren = strchr (method_start, '(');
	size_t len = paren? (size_t) (paren - method_start): strlen (method_start);
	if (len == 0 || len >= out_size) {
		free (ic_result);
		return false;
	}
	memcpy (out, method_start, len);
	out[len] = '\0';
	free (ic_result);
	return true;
}

// the method whose instructions start at addr: code_off points at the code item, its insns are 16 bytes in
static jd_node *find_method_at(jd_node *node, ut64 addr) {
	if (!node || !node->children) {
		return NULL;
	}
	if (node->type == JD_NODE_METHOD && node->data) {
		jd_method *m = (jd_method *)node->data;
		const encoded_method *em = m->meta_method;
		if (m->type == JD_TYPE_DALVIK && em && em->code_off && (em->code_off == addr || em->code_off + 16 == addr)) {
			return (method_is_lambda (m) || method_is_hide (m))? NULL: node;
		}
	}
	size_t i;
	for (i = 0; i < node->children->size; i++) {
		jd_node *hit = find_method_at (lget_obj (node->children, i), addr);
		if (hit) {
			return hit;
		}
	}
	return NULL;
}

static void find_method_nodes(jd_node *node, const char *method_name, jd_node **result, int *result_count, int max_results) {
	if (!node || !node->children || *result_count >= max_results) {
		return;
	}
	if (node->type == JD_NODE_METHOD && node->data) {
		jd_method *m = (jd_method *)node->data;
		if (method_is_lambda (m) || method_is_hide (m)) {
			return;
		}
		if (m->name && strcmp (m->name, method_name) == 0) {
			result[*result_count] = node;
			(*result_count)++;
			return;
		}
	}
	for (size_t i = 0; i < node->children->size; i++) {
		find_method_nodes (lget_obj (node->children, i), method_name, result, result_count, max_results);
	}
}

static char *decompile_method_to_string(jsource_file *jf, jd_node *method_node) {
	jd_method *m = (jd_method *)method_node->data;
	string ident = get_node_ident (method_node);
	R2GarlicMemStream ms;
	if (!mem_stream_open (&ms)) {
		return NULL;
	}
	FILE *stream = ms.stream;
	string def = create_method_defination (m);
	if (method_is_empty (m)) {
		fprintf (stream, "%s%s;\n", ident, def);
	} else {
		fprintf (stream, "%s%s {\n", ident, def);
		set_source_file_output_stream (jf, stream);
		writter_for_class (jf, method_node);
		set_source_file_output_stream (jf, NULL);
		fprintf (stream, "%s}\n", ident);
	}
	return mem_stream_close (&ms);
}

// A parsed DEX stays alive between calls: parsing it and the lambda scan in
// dex_init are most of the cost of a single pd:G.  The decompiled classes are
// kept in a small LRU, each in its own pool, so that the other methods of the
// same class do not decompile it again.
#define GARLIC_CLASS_CACHE_MAX 64

typedef struct {
	mem_pool *pool; // owns the jsource_file and what writing it allocates
	jsource_file *jf;
	int index;
	ut64 used;
} GarlicClass;

struct GarlicDex {
	jd_context jc;
	mem_pool *pool; // parse and init allocations that outlive a call
	jd_meta_dex *meta;
	jd_dex *dex;
	GarlicClass classes[GARLIC_CLASS_CACHE_MAX];
	int nclasses;
	ut64 tick;
};

typedef struct GarlicDex GarlicDex;

static void garlic_class_drop(GarlicClass *gc) {
	mem_pool_free (gc->pool);
	memset (gc, 0, sizeof (*gc));
}

static void garlic_dex_free(GarlicContext *ctx) {
	GarlicDex *gd = ctx->gd;
	if (!gd) {
		return;
	}
	int i;
	for (i = 0; i < GARLIC_CLASS_CACHE_MAX; i++) {
		garlic_class_drop (&gd->classes[i]);
	}
	mem_pool *meta_pool = gd->meta? gd->meta->pool: NULL;
	mem_pool_free (gd->pool);
	mem_pool_free (meta_pool);
	jd_context_fini (&gd->jc);
	free (gd);
	ctx->gd = NULL;
}

static GarlicDex *garlic_dex_get(GarlicContext *ctx, RCore *core) {
	if (ctx->gd) {
		return ctx->gd;
	}
	if (!ctx->file_buf || ctx->file_size == 0) {
		R_LOG_WARN ("r2garlic: no file loaded");
		return NULL;
	}
	GarlicDex *gd = R_NEW0 (GarlicDex);
	if (!gd) {
		return NULL;
	}
	if (!jd_context_init (&gd->jc)) {
		free (gd);
		R_LOG_ERROR ("r2garlic: could not initialize the decompiler");
		return NULL;
	}
	const int nclasses = (int)r_config_get_i (core->config, "r2garlic.cache.classes");
	gd->nclasses = R_MAX (1, R_MIN (nclasses, GARLIC_CLASS_CACHE_MAX));
	ctx->gd = gd;
	jd_context_scope scope;
	jd_context_enter (&scope, &gd->jc);
	gd->meta = parse_dex_from_buffer ((char *)ctx->file_buf, ctx->file_size);
	// what the parser took from the scratch pool is referenced by meta
	gd->pool = scope.pool;
	scope.pool = NULL;
	jd_context_leave (&scope);
	if (!gd->meta) {
		garlic_dex_free (ctx);
		R_LOG_ERROR ("r2garlic: failed to parse DEX file");
		return NULL;
	}
	gd->meta->source_dir = NULL;
	return gd;
}

// must run inside a scope: the dex is built in the pool that lives with gd
static bool garlic_dex_ensure(GarlicDex *gd) {
	if (!gd->dex) {
		jd_context_scope *scope = jd_context_current_scope ();
		mem_pool *call_pool = scope->pool;
		scope->pool = gd->pool;
		gd->dex = dex_init_without_thread (gd->meta);
		gd->pool = scope->pool;
		scope->pool = call_pool;
	}
	if (!gd->dex) {
		R_LOG_ERROR ("r2garlic: failed to init DEX context");
		return false;
	}
	return true;
}

static GarlicClass *garlic_class_open(GarlicDex *gd, int index) {
	GarlicClass *victim = NULL;
	int i;
	for (i = 0; i < gd->nclasses; i++) {
		GarlicClass *gc = &gd->classes[i];
		if (gc->pool && gc->index == index) {
			gc->used = ++gd->tick;
			return gc;
		}
		if (!gc->pool) {
			if (!victim || victim->pool) {
				victim = gc;
			}
		} else if (!victim || (victim->pool && gc->used < victim->used)) {
			victim = gc;
		}
	}
	garlic_class_drop (victim);
	jd_context_scope *scope = jd_context_current_scope ();
	mem_pool *call_pool = scope->pool;
	scope->pool = mem_create_pool ();
	jsource_file *jf = dex_class_inside (gd->dex, &gd->meta->class_defs[index], NULL);
	victim->pool = scope->pool;
	scope->pool = call_pool;
	if (!jf || jf->parent != NULL) {
		garlic_class_drop (victim);
		return NULL;
	}
	victim->jf = jf;
	victim->index = index;
	victim->used = ++gd->tick;
	return victim;
}

// whatever is allocated while using a cached class has to live as long as it
static mem_pool *garlic_class_enter(GarlicClass *gc) {
	jd_context_scope *scope = jd_context_current_scope ();
	mem_pool *call_pool = scope->pool;
	scope->pool = gc->pool;
	return call_pool;
}

static void garlic_class_leave(GarlicClass *gc, mem_pool *call_pool) {
	jd_context_scope *scope = jd_context_current_scope ();
	gc->pool = scope->pool;
	scope->pool = call_pool;
}

static void emit_class_source(RCore *core, jsource_file *jf) {
	R2GarlicMemStream ms;
	if (mem_stream_open (&ms)) {
		set_source_file_output_stream (jf, ms.stream);
		writter_for_class (jf, NULL);
		set_source_file_output_stream (jf, NULL);
		char *result = mem_stream_close (&ms);
		if (result) {
			r_cons_print (core->cons, result);
			r_cons_newline (core->cons);
			free (result);
		}
	}
}

static void emit_method(RCore *core, jd_meta_dex *meta, dex_class_def *cf, jsource_file *jf, bool has_method, const char *method_name) {
	jd_node *root = lget_obj_first (jf->blocks);
	if (!root || !root->children) {
		R_LOG_ERROR ("r2garlic: decompilation failed for this class");
		return;
	}
	char class_name[256] = { 0 };
	find_class_name_from_type (meta, cf->class_idx, class_name, sizeof (class_name));
	if (!has_method) {
		r_cons_printf (core->cons, "/* Decompiled by r2garlic (Garlic) - Class: %s */\n", class_name);
		emit_class_source (core, jf);
		return;
	}
	jd_node *matched_nodes[16] = { NULL };
	int match_count = 0;
	// overloads share a name: the method at the seek wins, all of them otherwise
	matched_nodes[0] = find_method_at (root, core->addr);
	if (matched_nodes[0]) {
		match_count = 1;
	} else {
		find_method_nodes (root, method_name, matched_nodes, &match_count, 16);
	}
	if (match_count == 0) {
		r_cons_printf (core->cons, "/* Decompiled by r2garlic (Garlic) - Class: %s (method: %s not found) */\n", class_name, method_name);
		emit_class_source (core, jf);
		return;
	}
	r_cons_printf (core->cons, "/* Decompiled by r2garlic (Garlic) - Class: %s Method: %s */\n", class_name, method_name);
	R2GarlicMemStream ms;
	if (mem_stream_open (&ms)) {
		bool show_imports = r_config_get_i (core->config, "r2garlic.show_imports");
		if (show_imports) {
			set_source_file_output_stream (jf, ms.stream);
			if (jf->pname) {
				fprintf (ms.stream, "package ");
				for (size_t i = 0; i < strlen (jf->pname); i++) {
					unsigned char c = (unsigned char)jf->pname[i];
					fputc (c == '/'? '.': c, ms.stream);
				}
				fprintf (ms.stream, ";\n\n");
			}
			trie_leaf_to_stream (jf->imports, ms.stream);
			fprintf (ms.stream, "\n// class: %s\n", jf->fname);
			fprintf (ms.stream, "%s {\n", jf->defination);
			set_source_file_output_stream (jf, NULL);
		} else {
			fprintf (ms.stream, "// class: %s\n%s {\n", jf->fname, jf->defination);
		}
		char *result = mem_stream_close (&ms);
		if (result) {
			r_cons_print (core->cons, result);
			free (result);
		}
	}
	int i;
	for (i = 0; i < match_count; i++) {
		char *method_result = decompile_method_to_string (jf, matched_nodes[i]);
		if (method_result) {
			r_cons_print (core->cons, method_result);
			free (method_result);
		}
	}
	r_cons_println (core->cons, "}");
}

static int find_class_for_seek(RCore *core, jd_meta_dex *meta) {
	int found = -1;
	char r2_class[256] = { 0 };
	if (get_r2_class_name (core, r2_class, sizeof (r2_class))) {
		found = find_class_by_name (meta, r2_class);
	}
	if (found == -1) {
		found = find_class_at_seek (meta, core->addr);
	}
	return found;
}

static void cmd_decompile_method(RCore *core, GarlicDex *gd) {
	if (!garlic_dex_ensure (gd)) {
		return;
	}
	jd_meta_dex *meta = gd->meta;
	const int found = find_class_for_seek (core, meta);
	if (found == -1) {
		R_LOG_WARN ("r2garlic: no decompilable class found at current seek");
		return;
	}
	char method_name[256] = { 0 };
	bool has_method = get_r2_method_name (core, method_name, sizeof (method_name));
	GarlicClass *gc = garlic_class_open (gd, found);
	if (!gc) {
		R_LOG_ERROR ("r2garlic: decompilation failed for this class");
		return;
	}
	mem_pool *call_pool = garlic_class_enter (gc);
	emit_method (core, meta, &meta->class_defs[found], gc->jf, has_method, method_name);
	garlic_class_leave (gc, call_pool);
}


static char *smali_class_to_string(jd_meta_dex *meta, dex_class_def *cf) {
	R2GarlicMemStream ms;
	if (!mem_stream_open (&ms)) {
		return NULL;
	}
	dex_class_def_to_smali (meta, cf, ms.stream);
	return mem_stream_close (&ms);
}

static char *dexdump_to_string(jd_meta_dex *meta) {
	R2GarlicMemStream ms;
	if (!mem_stream_open (&ms)) {
		return NULL;
	}
	dexdump_to_stream (meta, ms.stream);
	return mem_stream_close (&ms);
}

static void cmd_decompile_class(RCore *core, GarlicDex *gd) {
	if (!garlic_dex_ensure (gd)) {
		return;
	}
	jd_meta_dex *meta = gd->meta;
	const int found = find_class_for_seek (core, meta);
	if (found == -1) {
		R_LOG_WARN ("r2garlic: no decompilable class found at current seek");
		return;
	}
	dex_class_def *cf = &meta->class_defs[found];
	char class_name[256] = { 0 };
	find_class_name_from_type (meta, cf->class_idx, class_name, sizeof (class_name));
	r_cons_printf (core->cons, "/* Decompiled by r2garlic (Garlic) - Class: %s */\n", class_name);
	char *result = decompile_class_to_string (gd->dex, cf);
	if (result) {
		r_cons_print (core->cons, result);
		r_cons_newline (core->cons);
		free (result);
	} else {
		R_LOG_ERROR ("r2garlic: decompilation failed for this class");
	}
}

static void cmd_decompile_all(RCore *core, GarlicDex *gd) {
	if (!garlic_dex_ensure (gd)) {
		return;
	}
	jd_meta_dex *meta = gd->meta;
	r_cons_println (core->cons, "[r2garlic] Decompiling all classes...");
	dex_header *hdr = meta->header;
	int i;
	for (i = 0; i < (int)hdr->class_defs_size; i++) {
		dex_class_def *cf = &meta->class_defs[i];
		if (cf->is_inner || cf->is_anonymous) {
			continue;
		}
		char class_name[256] = { 0 };
		find_class_name_from_type (meta, cf->class_idx, class_name, sizeof (class_name));
		r_cons_printf (core->cons, "\n/* ===== %s ===== */\n", class_name);
		char *result = decompile_class_to_string (gd->dex, cf);
		if (result) {
			r_cons_print (core->cons, result);
			r_cons_newline (core->cons);
			free (result);
		}
	}
}

static void cmd_dexdump(RCore *core, GarlicDex *gd) {
	char *result = dexdump_to_string (gd->meta);
	if (result) {
		r_cons_print (core->cons, result);
		free (result);
	}
}

static void cmd_smali_class(RCore *core, GarlicDex *gd) {
	jd_meta_dex *meta = gd->meta;
	const int found = find_class_for_seek (core, meta);
	if (found >= 0) {
		char *result = smali_class_to_string (meta, &meta->class_defs[found]);
		if (result) {
			r_cons_print (core->cons, result);
			free (result);
		}
	} else {
		R_LOG_WARN ("r2garlic: no class found at current address");
	}
}

static bool r2garlic_call(RCorePluginSession *cps, const char *input) {
	RCore *core = cps? cps->core: NULL;
	if (!core || !input) {
		return false;
	}
	if (!r_str_startswith (input, "pd:G")) {
		return false;
	}
	if (!is_dex_file (core)) {
		R_LOG_ERROR ("r2garlic: this plugin only works on DEX files (format=dex, arch=dalvik)");
		return true;
	}
	GarlicContext *ctx = (GarlicContext *)cps->data;
	if (!ctx) {
		return false;
	}
	const char *arg = input + 4;
	switch (*arg) {
	case '\0':
	case ' ':
	case 'c':
	case 'a':
	case 'i':
	case 's':
		break;
	case '?':
	default:
		print_help (core);
		return true;
	}
	char *fp = get_file_path (core);
	if (!ctx->file_path || !fp || strcmp (ctx->file_path, fp? fp: "") != 0) {
		// the parsed dex points into the file buffer
		garlic_dex_free (ctx);
		free (ctx->file_path);
		ctx->file_path = fp;
		free (ctx->file_buf);
		ctx->file_buf = NULL;
		ctx->file_size = 0;
		ctx->file_buf = get_file_bytes (core, &ctx->file_size);
	} else {
		free (fp);
	}
	GarlicDex *gd = garlic_dex_get (ctx, core);
	if (!gd) {
		return true;
	}
	jd_context_scope scope;
	jd_context_enter (&scope, &gd->jc);
	switch (*arg) {
	case '\0':
	case ' ':
		cmd_decompile_method (core, gd);
		break;
	case 'c':
		cmd_decompile_class (core, gd);
		break;
	case 'a':
		cmd_decompile_all (core, gd);
		break;
	case 'i':
		cmd_dexdump (core, gd);
		break;
	case 's':
		cmd_smali_class (core, gd);
		break;
	}
	jd_context_leave (&scope);
	if (!r_config_get_b (core->config, "r2garlic.cache")) {
		garlic_dex_free (ctx);
	}
	return true;
}


static bool r2garlic_init(RCorePluginSession *cps) {
	RCore *core = cps? cps->core: NULL;
	if (!core) {
		return false;
	}
	GarlicContext *ctx = calloc (1, sizeof (GarlicContext));
	if (!ctx) {
		return false;
	}
	ctx->core = core;
	cps->data = ctx;
	RConfig *cfg = core->config;
	r_config_lock (cfg, false);
	r_config_set (cfg, "r2garlic.threads", "1");
	r_config_set (cfg, "r2garlic.show_imports", "true");
	r_config_set (cfg, "r2garlic.cache", "true");
	r_config_set (cfg, "r2garlic.cache.classes", "16");
	r_config_lock (cfg, true);
	return true;
}

static bool r2garlic_fini(RCorePluginSession *cps) {
	if (!cps) {
		return false;
	}
	GarlicContext *ctx = (GarlicContext *)cps->data;
	if (ctx) {
		garlic_dex_free (ctx);
		free (ctx->file_path);
		free (ctx->file_buf);
		free (ctx);
	}
	cps->data = NULL;
	return true;
}

RCorePlugin r_core_plugin_r2garlic = {
	.meta = {
		.name = "r2garlic",
		.desc = "Garlic DEX/Dalvik decompiler plugin",
		.license = "MIT",
		.author = "AbhiTheModder",
		.version = R2GARLIC_VERSION,
	},
	.call = r2garlic_call,
	.init = r2garlic_init,
	.fini = r2garlic_fini,
};

#ifndef R2_PLUGIN_INCORE
R_API RLibStruct radare_plugin = {
	.type = R_LIB_TYPE_CORE,
	.data = &r_core_plugin_r2garlic,
	.version = R2_VERSION,
	.abiversion = R2_ABIVERSION,
	.pkgname = "r2garlic"
};
#endif
