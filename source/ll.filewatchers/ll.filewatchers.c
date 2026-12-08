/**
	filewatchers - watch many paths
	joe steccato - joe@joesteccato.com
*/

#include "ext.h"							// standard Max include, always required
#include "ext_obex.h"						// required for new style Max object

////////////////////////// watched entry
// One per path given, in the order given. A path that could not be found keeps
// its place (watcher == NULL) so the indexes match the list the user sent.
typedef struct _fw_entry
{
    void    *watcher;                       // filewatcher, or NULL if the path was not found
    short   path;                           // Max path id: the folder (for a file) or the folder itself
    char    filename[MAX_FILENAME_CHARS];   // file name, or "" when watching a folder
} t_fw_entry;

////////////////////////// object struct
typedef struct _filewatchers
{
	t_object	ob;
    char        enabled;
    char        bang_only;
    void		*outlet1;     // index + path of what changed (or bang)

    t_linklist  *entries;     // t_fw_entry*, owned by this object
} t_filewatchers;

///////////////////////// function prototypes
void *filewatchers_new(t_symbol *s, long argc, t_atom *argv);
void filewatchers_free(t_filewatchers *x);
void filewatchers_assist(t_filewatchers *x, void *b, long m, long a, char *s);

t_max_err filewatchers_set_enabled(t_filewatchers *x, void *attr, long argc, t_atom *argv);

void filewatchers_int(t_filewatchers *x, long n);
void filewatchers_bang(t_filewatchers *x);

void filewatchers_list(t_filewatchers *x, t_symbol *s, long argc, t_atom *argv);
void filewatchers_watch(t_filewatchers *x, t_symbol *s, long argc, t_atom *argv);
void filewatchers_anything(t_filewatchers *x, t_symbol *s, long argc, t_atom *argv);
void filewatchers_symbol(t_filewatchers *x, t_symbol *s);
void filewatchers_append(t_filewatchers *x, t_symbol *s);

void filewatchers_filechanged(t_filewatchers *x, char *filename, short path);
void filewatchers_clear(t_filewatchers *x);

//////////////////////// global class pointer variable
void *filewatchers_class;
static t_symbol *s_sym_enabled = NULL;

void ext_main(void *r)
{
	t_class *c;

	c = class_new("ll.filewatchers", (method)filewatchers_new, (method)filewatchers_free, (long)sizeof(t_filewatchers),
				  0L /* leave NULL!! */, A_GIMME, 0);

    class_addmethod(c, (method)filewatchers_list,           "list",         A_GIMME,    0);
    class_addmethod(c, (method)filewatchers_watch,          "watch",        A_GIMME,    0);
    class_addmethod(c, (method)filewatchers_anything,       "anything",     A_GIMME,    0);
    class_addmethod(c, (method)filewatchers_symbol,         "symbol",       A_SYM,      0);
    class_addmethod(c, (method)filewatchers_filechanged,    "filechanged",  A_CANT,     0);
    class_addmethod(c, (method)filewatchers_clear,          "clear",                    0);
    class_addmethod(c, (method)filewatchers_append,         "append",       A_SYM,      0);

	class_addmethod(c, (method)filewatchers_bang,			"bang",                     0);
	class_addmethod(c, (method)filewatchers_int,			"int",		    A_LONG,     0);

	class_addmethod(c, (method)filewatchers_assist,			"assist",		A_CANT,     0);

    CLASS_ATTR_CHAR(c,                  "bangonly", 0, t_filewatchers, bang_only);
    CLASS_ATTR_STYLE(c,                 "bangonly", 0, "onoff");
    CLASS_ATTR_STYLE_LABEL(c,           "bangonly", 0, "onoff", "Output Bang Only");
    CLASS_ATTR_DEFAULT_SAVE(c,          "bangonly", 0, "0");

    CLASS_ATTR_CHAR(c,                  "enabled", 0, t_filewatchers, enabled);
    CLASS_ATTR_ACCESSORS(c,             "enabled", NULL, (method)filewatchers_set_enabled);
    CLASS_ATTR_STYLE(c,                 "enabled", 0, "onoff");
    CLASS_ATTR_STYLE_LABEL(c,           "enabled", 0, "onoff", "Enable");
    CLASS_ATTR_DEFAULT_SAVE(c,          "enabled", 0, "0");

	class_register(CLASS_BOX, c);
	class_alias(c, gensym("ll_filewatchers"));
	filewatchers_class = c;

    s_sym_enabled = gensym("enabled");
}

void filewatchers_assist(t_filewatchers *x, void *b, long m, long a, char *s)
{
	if (m == ASSIST_INLET)
		snprintf(s, 256, "watch/append paths, 1/0 or bang to turn on/off");
	else
		snprintf(s, 256, "index and path of the change (or bang)");
}

void *filewatchers_new(t_symbol *s, long argc, t_atom *argv)
{
	t_filewatchers *x = (t_filewatchers *)object_alloc(filewatchers_class);
	if (!x)
        return NULL;

    // Create everything before processing attributes: "@enabled 1" calls the setter,
    // which walks the entry list.
    x->outlet1 = outlet_new(x, NULL);
    x->entries = linklist_new();
    linklist_flags(x->entries, OBJ_FLAG_DATA); // we free entries ourselves

    attr_args_process(x, argc, argv);
	return x;
}

void filewatchers_free(t_filewatchers *x)
{
    filewatchers_clear(x);
    if (x->entries)
        object_free(x->entries);
}

/* ------------------------------------------------------------------ on / off */

t_max_err filewatchers_set_enabled(t_filewatchers *x, void *attr, long argc, t_atom *argv)
{
    if (!argc || !argv)
        return MAX_ERR_NONE;

    char on = atom_getlong(argv) != 0;
    if (on == x->enabled)
        return MAX_ERR_NONE;
    x->enabled = on;

    long size = x->entries ? linklist_getsize(x->entries) : 0;
    for (long i = 0; i < size; i++) {
        t_fw_entry *e = (t_fw_entry *)linklist_getindex(x->entries, i);
        if (!e || !e->watcher)
            continue;
        if (on) filewatcher_start(e->watcher);
        else    filewatcher_stop(e->watcher);
    }
    return MAX_ERR_NONE;
}

// Go through the attribute so the inspector and pattr see the change.
void filewatchers_int(t_filewatchers *x, long n)
{
    object_attr_setlong(x, s_sym_enabled, n != 0);
}

void filewatchers_bang(t_filewatchers *x)
{
    object_attr_setlong(x, s_sym_enabled, !x->enabled);
}

/* ------------------------------------------------------------------ paths */

// Find a full path or a name in the Max search path.
// On success, *path is the folder id and filename is the file name ("" for a folder).
static short filewatchers_resolve(t_symbol *s, short *path, char *filename)
{
    t_fourcc type;

    filename[0] = 0;
    if (!s || s == gensym(""))
        return 1;

    // Full path to a file or a folder
    if (!path_frompathname(s->s_name, path, filename))
        return 0;

    // Name of a file in the search path
    strncpy_zero(filename, s->s_name, MAX_FILENAME_CHARS);
    if (!locatefile_extended(filename, path, &type, NULL, 0))
        return 0;

    filename[0] = 0;
    return 1;
}

void filewatchers_append(t_filewatchers *x, t_symbol *s)
{
    t_fw_entry *e = (t_fw_entry *)sysmem_newptrclear(sizeof(t_fw_entry));
    if (!e)
        return;

    if (filewatchers_resolve(s, &e->path, e->filename)) {
        object_error((t_object *)x, "path not found: %s (index %ld)",
                     s ? s->s_name : "", linklist_getsize(x->entries));
        e->watcher = NULL; // keep the slot so later indexes stay put
    } else {
        // A file name watches just that file; "" watches the folder.
        e->watcher = filewatcher_new((t_object *)x, e->path, e->filename);
        if (e->watcher && x->enabled)
            filewatcher_start(e->watcher);
    }
    linklist_append(x->entries, e);
}

void filewatchers_list(t_filewatchers *x, t_symbol *s, long argc, t_atom *argv)
{
    filewatchers_clear(x);

    for (long i = 0; i < argc; i++) {
        if (atom_gettype(argv + i) != A_SYM) {
            object_error((t_object *)x, "not a path at index %ld", i);
            filewatchers_append(x, NULL); // placeholder keeps the indexes in line
            continue;
        }
        filewatchers_append(x, atom_getsym(argv + i));
    }
}

void filewatchers_watch(t_filewatchers *x, t_symbol *s, long argc, t_atom *argv)
{
    filewatchers_list(x, s, argc, argv);
}

// A message that starts with a path (e.g. "/a/b.txt /a/c.txt" in a message box)
// arrives with the first path as the selector: treat it like "watch".
void filewatchers_anything(t_filewatchers *x, t_symbol *s, long argc, t_atom *argv)
{
    long n = argc + 1;
    t_atom *all = (t_atom *)sysmem_newptr(n * sizeof(t_atom));
    if (!all)
        return;
    atom_setsym(all, s);
    for (long i = 0; i < argc; i++)
        all[i + 1] = argv[i];

    filewatchers_list(x, NULL, n, all);
    sysmem_freeptr(all);
}

// "symbol <path>", e.g. from absolutepath or opendialog: watch that one path.
void filewatchers_symbol(t_filewatchers *x, t_symbol *s)
{
    t_atom a;
    atom_setsym(&a, s);
    filewatchers_list(x, NULL, 1, &a);
}

void filewatchers_clear(t_filewatchers *x)
{
    if (!x->entries)
        return;

    while (linklist_getsize(x->entries) > 0) {
        t_fw_entry *e = (t_fw_entry *)linklist_getindex(x->entries, 0);
        linklist_chuckindex(x->entries, 0);
        if (!e)
            continue;
        if (e->watcher) {
            filewatcher_stop(e->watcher);
            object_free(e->watcher);
        }
        sysmem_freeptr(e);
    }
}

/* ------------------------------------------------------------------ change */

void filewatchers_filechanged(t_filewatchers *x, char *filename, short path)
{
    // Find which entry this is: same folder, and the same file name for a file entry.
    // If only the folder matches (a folder entry), use the first such entry.
    long index = -1, folder_match = -1;
    long size = linklist_getsize(x->entries);

    for (long i = 0; i < size; i++) {
        t_fw_entry *e = (t_fw_entry *)linklist_getindex(x->entries, i);
        if (!e || !e->watcher || e->path != path)
            continue;
        if (e->filename[0] && filename && !strcmp(e->filename, filename)) {
            index = i;
            break;
        }
        if (!e->filename[0] && folder_match < 0)
            folder_match = i;
    }
    if (index < 0)
        index = folder_match;
    if (index < 0)
        return;

    if (x->bang_only) {
        outlet_bang(x->outlet1);
        return;
    }

    char fullpath[MAX_PATH_CHARS];
    short path_err = path_topathname(path, filename ? filename : "", fullpath);
    if (path_err) {
        object_error((t_object *)x, "error resolving path: %s (error %ld)", filename ? filename : "", (long)path_err);
        return;
    }

    t_atom path_info[2];
    atom_setlong(path_info, index);
    atom_setsym(path_info + 1, gensym(fullpath));
    outlet_list(x->outlet1, NULL, 2, path_info);
}