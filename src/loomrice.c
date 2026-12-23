/*
 * loom-rice: save, apply and switch between desktop "rices".
 *
 * Configuration lives in ~/.config/loom/rices.lua (or
 * $XDG_CONFIG_HOME/loom/rices.lua, or -c PATH):
 *
 *   files = { "~/.config/loom/config.lua", "~/.config/gtk-3.0/settings.ini" }
 *   commands = { "pkill -USR1 some-app" }
 *   rices = {
 *     ["blue rice"] = {
 *       files = { "~/.config/other-app/colors.conf" },
 *       commands = { "swaybg -i ~/walls/blue.png" },
 *     },
 *   }
 *
 * Top-level `files` and `commands` are included in every rice; a rice may add
 * more of its own.  Applying a rice restores the files saved in its snapshot
 * and then runs its commands (useful for wallpaper setters, pywal, etc.).
 * Snapshots are stored in ~/.local/share/loom/rices/ (or $XDG_DATA_HOME).
 *
 * Run without arguments for the terminal UI, or use the subcommands:
 *   loom-rice list
 *   loom-rice save <name>
 *   loom-rice apply <name>
 *   loom-rice delete <name>
 */
#define _XOPEN_SOURCE 700

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#define ERR_LEN 1024

typedef struct {
	char **v;
	size_t n, cap;
} StrList;

typedef struct {
	char *name;
	StrList files;
	StrList commands;
} Rice;

static Rice *g_rices;
static size_t g_nrices;
static char *g_config_path;
static char *g_config_dir;
static char *g_data_dir;
static char g_err[ERR_LEN];

static void
seterr(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(g_err, sizeof(g_err), fmt, ap);
	va_end(ap);
}

static void *
xmalloc(size_t n)
{
	void *p = malloc(n ? n : 1);

	if (!p) {
		fprintf(stderr, "loom-rice: out of memory\n");
		exit(EXIT_FAILURE);
	}
	return p;
}

static char *
xstrdup(const char *s)
{
	char *p = strdup(s ? s : "");

	if (!p) {
		fprintf(stderr, "loom-rice: out of memory\n");
		exit(EXIT_FAILURE);
	}
	return p;
}

static void
strlist_push(StrList *l, const char *s)
{
	if (l->n == l->cap) {
		size_t cap = l->cap ? l->cap * 2 : 8;
		char **grown = realloc(l->v, cap * sizeof(*grown));

		if (!grown) {
			fprintf(stderr, "loom-rice: out of memory\n");
			exit(EXIT_FAILURE);
		}
		l->v = grown;
		l->cap = cap;
	}
	l->v[l->n++] = xstrdup(s);
}

static int
strlist_has(const StrList *l, const char *s)
{
	size_t i;

	for (i = 0; i < l->n; i++)
		if (strcmp(l->v[i], s) == 0)
			return 1;
	return 0;
}

static void
strlist_push_unique(StrList *l, const char *s)
{
	if (!strlist_has(l, s))
		strlist_push(l, s);
}

static void
strlist_append(StrList *dst, const StrList *src)
{
	size_t i;

	for (i = 0; i < src->n; i++)
		strlist_push_unique(dst, src->v[i]);
}

static void
strlist_free(StrList *l)
{
	size_t i;

	for (i = 0; i < l->n; i++)
		free(l->v[i]);
	free(l->v);
	memset(l, 0, sizeof(*l));
}

static char *
path_dirname(const char *path)
{
	const char *slash = strrchr(path, '/');
	size_t len;
	char *dir;

	if (!slash)
		return xstrdup(".");
	if (slash == path)
		return xstrdup("/");
	len = (size_t)(slash - path);
	dir = xmalloc(len + 1);
	memcpy(dir, path, len);
	dir[len] = '\0';
	return dir;
}

static char *
path_join(const char *a, const char *b)
{
	size_t alen = strlen(a), blen = strlen(b);
	char *out = xmalloc(alen + blen + 2);

	snprintf(out, alen + blen + 2, "%s/%s", a, b);
	return out;
}

static char *
expand_home(const char *path)
{
	if (path[0] == '~' && (path[1] == '/' || path[1] == '\0')) {
		const char *home = getenv("HOME");
		size_t hlen, rlen;
		char *out;

		if (!home || !*home)
			return NULL;
		hlen = strlen(home);
		rlen = strlen(path + 1);
		out = xmalloc(hlen + rlen + 1);
		snprintf(out, hlen + rlen + 1, "%s%s", home, path + 1);
		return out;
	}
	return xstrdup(path);
}

static char *
resolve_config_path(const char *raw)
{
	char *expanded, *out;

	if (raw[0] == '/')
		return xstrdup(raw);
	if (raw[0] == '~') {
		expanded = expand_home(raw);
		return expanded;
	}
	expanded = xstrdup(raw);
	out = path_join(g_config_dir, expanded);
	free(expanded);
	return out;
}

static int
mkdir_p(const char *path)
{
	char *copy = xstrdup(path);
	char *p;
	int rc = 0;

	for (p = copy + 1; *p; p++) {
		if (*p != '/')
			continue;
		*p = '\0';
		if (mkdir(copy, 0700) != 0 && errno != EEXIST) {
			seterr("mkdir %s: %s", copy, strerror(errno));
			rc = -1;
			break;
		}
		*p = '/';
	}
	if (rc == 0 && mkdir(copy, 0700) != 0 && errno != EEXIST) {
		seterr("mkdir %s: %s", copy, strerror(errno));
		rc = -1;
	}
	free(copy);
	return rc;
}

static int
rm_rf(const char *path)
{
	struct stat st;

	if (lstat(path, &st) != 0) {
		if (errno == ENOENT)
			return 0;
		return -1;
	}
	if (S_ISDIR(st.st_mode) && !S_ISLNK(st.st_mode)) {
		DIR *dp = opendir(path);
		struct dirent *de;
		int rc = 0;

		if (!dp)
			return -1;
		while ((de = readdir(dp))) {
			char *child;

			if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
				continue;
			child = path_join(path, de->d_name);
			if (rm_rf(child) != 0)
				rc = -1;
			free(child);
		}
		closedir(dp);
		if (rc == 0 && rmdir(path) != 0)
			rc = -1;
		return rc;
	}
	return unlink(path);
}

static int
copy_file(const char *src, const char *dst)
{
	struct stat st;
	char buf[65536];
	int in, out;
	ssize_t n;
	int rc = 0;

	in = open(src, O_RDONLY | O_CLOEXEC);
	if (in < 0) {
		seterr("open %s: %s", src, strerror(errno));
		return -1;
	}
	if (fstat(in, &st) != 0) {
		seterr("stat %s: %s", src, strerror(errno));
		close(in);
		return -1;
	}
	out = open(dst, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC,
			st.st_mode & 0777);
	if (out < 0) {
		seterr("open %s: %s", dst, strerror(errno));
		close(in);
		return -1;
	}
	while ((n = read(in, buf, sizeof(buf))) > 0) {
		ssize_t off = 0;

		while (off < n) {
			ssize_t w = write(out, buf + off, (size_t)(n - off));
			if (w < 0) {
				if (errno == EINTR)
					continue;
				seterr("write %s: %s", dst, strerror(errno));
				rc = -1;
				break;
			}
			off += w;
		}
		if (rc != 0)
			break;
	}
	if (n < 0 && rc == 0) {
		seterr("read %s: %s", src, strerror(errno));
		rc = -1;
	}
	if (rc == 0 && fchmod(out, st.st_mode & 0777) != 0)
		rc = -1;
	if (close(out) != 0 && rc == 0) {
		seterr("close %s: %s", dst, strerror(errno));
		rc = -1;
	}
	close(in);
	if (rc != 0)
		unlink(dst);
	return rc;
}

static char *
hex_encode(const char *s)
{
	static const char hex[] = "0123456789abcdef";
	size_t len = strlen(s), i;
	char *out = xmalloc(len * 2 + 1);

	for (i = 0; i < len; i++) {
		unsigned char c = (unsigned char)s[i];

		out[i * 2] = hex[c >> 4];
		out[i * 2 + 1] = hex[c & 15];
	}
	out[len * 2] = '\0';
	return out;
}

static int
hex_val(int c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

static char *
hex_decode(const char *s)
{
	size_t len = strlen(s), i;
	char *out;

	if (len % 2 != 0)
		return NULL;
	out = xmalloc(len / 2 + 1);
	for (i = 0; i < len; i += 2) {
		int hi = hex_val((unsigned char)s[i]);
		int lo = hex_val((unsigned char)s[i + 1]);

		if (hi < 0 || lo < 0) {
			free(out);
			return NULL;
		}
		out[i / 2] = (char)((hi << 4) | lo);
	}
	out[len / 2] = '\0';
	return out;
}

static char *
slugify(const char *name)
{
	static const char hex[] = "0123456789abcdef";
	size_t len = strlen(name), i, j = 0;
	char *out = xmalloc(len * 3 + 16);

	for (i = 0; i < len; i++) {
		unsigned char c = (unsigned char)name[i];

		if (isalnum(c) || c == '-') {
			out[j++] = (char)c;
		} else {
			out[j++] = '_';
			out[j++] = hex[c >> 4];
			out[j++] = hex[c & 15];
		}
	}
	if (j == 0) {
		out[j++] = '_';
		out[j++] = '0';
		out[j++] = '0';
	}
	out[j] = '\0';
	if (strlen(out) > 200) {
		unsigned long hash = 1469598103934665603UL;

		for (i = 0; i < len; i++) {
			hash ^= (unsigned char)name[i];
			hash *= 1099511628211UL;
		}
		free(out);
		out = xmalloc(32);
		snprintf(out, 32, "rice_%016lx", hash & 0xffffffffffffffffUL);
	}
	return out;
}

static char *
snapshot_dir(const char *name)
{
	char *slug = slugify(name);
	char *dir = path_join(g_data_dir, slug);

	free(slug);
	return dir;
}

/* ------------------------------------------------------------------ */
/* configuration                                                       */
/* ------------------------------------------------------------------ */

static void
free_config(void)
{
	size_t i;

	for (i = 0; i < g_nrices; i++) {
		free(g_rices[i].name);
		strlist_free(&g_rices[i].files);
		strlist_free(&g_rices[i].commands);
	}
	free(g_rices);
	g_rices = NULL;
	g_nrices = 0;
}

static void
add_files_table(lua_State *L, int idx, StrList *out)
{
	lua_Integer i, n;

	if (!lua_istable(L, idx))
		return;
	n = (lua_Integer)lua_rawlen(L, idx);
	for (i = 1; i <= n; i++) {
		if (lua_rawgeti(L, idx, i) == LUA_TSTRING) {
			const char *s = lua_tostring(L, -1);

			if (s && *s) {
				char *resolved = resolve_config_path(s);
				if (resolved) {
					strlist_push_unique(out, resolved);
					free(resolved);
				}
			}
		}
		lua_pop(L, 1);
	}
}

static void
add_commands_table(lua_State *L, int idx, StrList *out)
{
	lua_Integer i, n;

	if (!lua_istable(L, idx))
		return;
	n = (lua_Integer)lua_rawlen(L, idx);
	for (i = 1; i <= n; i++) {
		if (lua_rawgeti(L, idx, i) == LUA_TSTRING) {
			const char *s = lua_tostring(L, -1);

			if (s && *s)
				strlist_push_unique(out, s);
		}
		lua_pop(L, 1);
	}
}

static int
rice_cmp(const void *a, const void *b)
{
	const Rice *x = a, *y = b;

	return strcmp(x->name, y->name);
}

static int
load_config(void)
{
	lua_State *L;
	StrList base_files = {0}, base_cmds = {0};
	Rice *fresh = NULL;
	size_t nfresh = 0, capfresh = 0;
	int rc;

	L = luaL_newstate();
	if (!L) {
		seterr("failed to create Lua state");
		return -1;
	}
	luaL_openlibs(L);
	rc = luaL_loadfile(L, g_config_path);
	if (rc == LUA_OK)
		rc = lua_pcall(L, 0, 0, 0);
	if (rc != LUA_OK) {
		seterr("%s: %s", g_config_path,
				lua_tostring(L, -1) ? lua_tostring(L, -1) : "Lua error");
		lua_close(L);
		return -1;
	}

	lua_getglobal(L, "files");
	add_files_table(L, lua_gettop(L), &base_files);
	lua_pop(L, 1);
	lua_getglobal(L, "commands");
	add_commands_table(L, lua_gettop(L), &base_cmds);
	lua_pop(L, 1);

	lua_getglobal(L, "rices");
	if (lua_istable(L, lua_gettop(L))) {
		int rt = lua_gettop(L);

		lua_pushnil(L);
		while (lua_next(L, rt) != 0) {
			int vt = lua_gettop(L);
			char *name = NULL;

			if (lua_type(L, vt - 1) == LUA_TSTRING) {
				name = xstrdup(lua_tostring(L, vt - 1));
			} else if (lua_istable(L, vt)) {
				lua_getfield(L, vt, "name");
				if (lua_type(L, -1) == LUA_TSTRING)
					name = xstrdup(lua_tostring(L, -1));
				lua_pop(L, 1);
			}
			if (name && *name && lua_istable(L, vt)) {
				Rice *r;

				if (nfresh == capfresh) {
					size_t cap = capfresh ? capfresh * 2 : 8;
					Rice *grown = realloc(fresh, cap * sizeof(*grown));
					if (!grown) {
						free(name);
						lua_close(L);
						seterr("out of memory");
						goto fail;
					}
					fresh = grown;
					capfresh = cap;
				}
				r = &fresh[nfresh++];
				memset(r, 0, sizeof(*r));
				r->name = name;
				strlist_append(&r->files, &base_files);
				strlist_append(&r->commands, &base_cmds);
				lua_getfield(L, vt, "files");
				add_files_table(L, lua_gettop(L), &r->files);
				lua_pop(L, 1);
				lua_getfield(L, vt, "commands");
				add_commands_table(L, lua_gettop(L), &r->commands);
				lua_pop(L, 1);
			} else {
				free(name);
			}
			lua_pop(L, 1); /* value, keep key for lua_next */
		}
	}
	lua_pop(L, 1); /* rices */
	lua_close(L);
	strlist_free(&base_files);
	strlist_free(&base_cmds);

	if (nfresh > 1)
		qsort(fresh, nfresh, sizeof(*fresh), rice_cmp);

	free_config();
	g_rices = fresh;
	g_nrices = nfresh;
	return 0;

fail:
	{
		size_t i;

		for (i = 0; i < nfresh; i++) {
			free(fresh[i].name);
			strlist_free(&fresh[i].files);
			strlist_free(&fresh[i].commands);
		}
		free(fresh);
	}
	strlist_free(&base_files);
	strlist_free(&base_cmds);
	return -1;
}

static Rice *
find_rice(const char *name)
{
	size_t i;

	for (i = 0; i < g_nrices; i++)
		if (strcmp(g_rices[i].name, name) == 0)
			return &g_rices[i];
	return NULL;
}

/* ------------------------------------------------------------------ */
/* snapshots                                                           */
/* ------------------------------------------------------------------ */

/* Returns number of files saved, or -1 on error. */
static int
save_rice(const Rice *r)
{
	char *dir = snapshot_dir(r->name);
	char *tmp = xmalloc(strlen(dir) + 8);
	char *old = xmalloc(strlen(dir) + 8);
	char *manifest_path;
	FILE *fp = NULL;
	size_t i;
	int saved = 0;

	sprintf(tmp, "%s.tmp", dir);
	sprintf(old, "%s.old", dir);
	rm_rf(tmp);
	if (mkdir_p(tmp) != 0)
		goto fail;
	manifest_path = path_join(tmp, "manifest");
	fp = fopen(manifest_path, "w");
	if (!fp) {
		seterr("open %s: %s", manifest_path, strerror(errno));
		free(manifest_path);
		goto fail;
	}
	free(manifest_path);

	for (i = 0; i < r->files.n; i++) {
		struct stat st;
		char namebuf[64];
		char *snapfile, *encoded;

		if (stat(r->files.v[i], &st) != 0 || !S_ISREG(st.st_mode))
			continue;
		snprintf(namebuf, sizeof(namebuf), "file.%zu", i);
		snapfile = path_join(tmp, namebuf);
		if (copy_file(r->files.v[i], snapfile) != 0) {
			free(snapfile);
			goto fail;
		}
		free(snapfile);
		encoded = hex_encode(r->files.v[i]);
		fprintf(fp, "%zu\t%s\n", i, encoded);
		free(encoded);
		saved++;
	}
	if (fclose(fp) != 0) {
		fp = NULL;
		seterr("close manifest: %s", strerror(errno));
		goto fail;
	}
	fp = NULL;
	if (saved == 0) {
		seterr("none of the configured files for \"%s\" exist", r->name);
		goto fail;
	}

	rm_rf(old);
	if (access(dir, F_OK) == 0)
		rename(dir, old);
	if (rename(tmp, dir) != 0) {
		seterr("rename %s: %s", dir, strerror(errno));
		rename(old, dir);
		goto fail;
	}
	rm_rf(old);
	free(dir);
	free(tmp);
	free(old);
	return saved;

fail:
	if (fp)
		fclose(fp);
	rm_rf(tmp);
	free(dir);
	free(tmp);
	free(old);
	return -1;
}

static int
snapshot_file_count(const char *name)
{
	char *dir = snapshot_dir(name);
	char *mpath = path_join(dir, "manifest");
	FILE *fp = fopen(mpath, "r");
	char *line = NULL;
	size_t cap = 0;
	int n = 0;

	free(dir);
	free(mpath);
	if (!fp)
		return -1;
	while (getline(&line, &cap, fp) >= 0) {
		if (line[0] && line[0] != '\n')
			n++;
	}
	free(line);
	fclose(fp);
	return n;
}

static int
apply_rice(const Rice *r, int *files_out, int *cmds_out)
{
	char *dir = snapshot_dir(r->name);
	char *mpath = path_join(dir, "manifest");
	FILE *fp = fopen(mpath, "r");
	char *line = NULL;
	size_t cap = 0;
	int nfiles = 0, ncmds = 0;
	size_t i;

	if (!fp) {
		seterr("\"%s\" has no saved snapshot; save it first", r->name);
		free(dir);
		free(mpath);
		return -1;
	}
	while (getline(&line, &cap, fp) >= 0) {
		char *tab;
		char *encoded, *target;
		char namebuf[64];
		char *snapfile, *dest, *tmpdest;
		struct stat st;
		char *real;

		line[strcspn(line, "\r\n")] = '\0';
		if (!line[0])
			continue;
		tab = strchr(line, '\t');
		if (!tab) {
			seterr("corrupt snapshot manifest for \"%s\"", r->name);
			goto fail;
		}
		*tab++ = '\0';
		encoded = tab;
		target = hex_decode(encoded);
		if (!target) {
			seterr("corrupt snapshot manifest for \"%s\"", r->name);
			goto fail;
		}
		snprintf(namebuf, sizeof(namebuf), "file.%s", line);
		snapfile = path_join(dir, namebuf);
		if (stat(snapfile, &st) != 0) {
			seterr("missing snapshot file for %s", target);
			free(snapfile);
			free(target);
			goto fail;
		}
		real = realpath(target, NULL);
		dest = real ? real : xstrdup(target);
		tmpdest = xmalloc(strlen(dest) + 32);
		sprintf(tmpdest, "%s.loom-rice-tmp-%ld", dest, (long)getpid());
		{
			char *parent = path_dirname(dest);
			int mrc = mkdir_p(parent);

			free(parent);
			if (mrc != 0) {
				free(snapfile);
				free(target);
				free(dest);
				free(tmpdest);
				goto fail;
			}
		}
		if (copy_file(snapfile, tmpdest) != 0) {
			free(snapfile);
			free(target);
			free(dest);
			free(tmpdest);
			goto fail;
		}
		if (rename(tmpdest, dest) != 0) {
			seterr("rename %s: %s", dest, strerror(errno));
			unlink(tmpdest);
			free(snapfile);
			free(target);
			free(dest);
			free(tmpdest);
			goto fail;
		}
		free(snapfile);
		free(target);
		free(dest);
		free(tmpdest);
		nfiles++;
	}
	free(line);
	fclose(fp);
	fp = NULL;
	free(mpath);

	for (i = 0; i < r->commands.n; i++) {
		char *wrapped;
		FILE *pp;
		char outbuf[ERR_LEN];
		size_t got = 0;
		int status;

		wrapped = xmalloc(strlen(r->commands.v[i]) + 16);
		sprintf(wrapped, "{ %s; } 2>&1", r->commands.v[i]);
		pp = popen(wrapped, "r");
		if (!pp) {
			seterr("cannot run command \"%s\": %s", r->commands.v[i],
					strerror(errno));
			free(wrapped);
			free(dir);
			goto fail;
		}
		for (;;) {
			char chunk[512];
			size_t n = fread(chunk, 1, sizeof(chunk), pp);
			size_t take;

			if (n == 0)
				break;
			if (got + 1 >= sizeof(outbuf))
				continue; /* keep draining so the child never blocks */
			take = n;
			if (take > sizeof(outbuf) - 1 - got)
				take = sizeof(outbuf) - 1 - got;
			memcpy(outbuf + got, chunk, take);
			got += take;
		}
		outbuf[got] = '\0';
		status = pclose(pp);
		free(wrapped);
		ncmds++;
		if (status != -1 && WIFEXITED(status) && WEXITSTATUS(status) == 0)
			continue;
		while (got > 0 && (outbuf[got - 1] == '\n' || outbuf[got - 1] == '\r'))
			outbuf[--got] = '\0';
		seterr("command failed: %s%s%s", r->commands.v[i],
				got ? ": " : "", outbuf);
		free(dir);
		if (files_out)
			*files_out = nfiles;
		if (cmds_out)
			*cmds_out = ncmds;
		return -1;
	}
	free(dir);
	if (files_out)
		*files_out = nfiles;
	if (cmds_out)
		*cmds_out = ncmds;
	return 0;

fail:
	free(line);
	if (fp)
		fclose(fp);
	free(mpath);
	free(dir);
	if (files_out)
		*files_out = nfiles;
	if (cmds_out)
		*cmds_out = ncmds;
	return -1;
}

static int
delete_snapshot(Rice *r)
{
	char *dir = snapshot_dir(r->name);
	int rc;

	if (access(dir, F_OK) != 0) {
		seterr("\"%s\" has no saved snapshot", r->name);
		free(dir);
		return -1;
	}
	rc = rm_rf(dir);
	if (rc != 0)
		seterr("cannot delete snapshot for \"%s\": %s", r->name,
				strerror(errno));
	free(dir);
	return rc;
}

/* ------------------------------------------------------------------ */
/* TUI                                                                 */
/* ------------------------------------------------------------------ */

static struct termios g_saved_termios;
static int g_raw_mode;
static volatile sig_atomic_t g_stop, g_resized;

static void
sig_handler(int signo)
{
	if (signo == SIGWINCH)
		g_resized = 1;
	else
		g_stop = 1;
}

static void
term_leave(void)
{
	if (g_raw_mode) {
		const char *seq = "\x1b[0m\x1b[?25h\x1b[?1049l";

		if (write(STDOUT_FILENO, seq, strlen(seq)) < 0)
			{ /* ignore */ }
		tcsetattr(STDIN_FILENO, TCSAFLUSH, &g_saved_termios);
		g_raw_mode = 0;
	}
}

static int
term_enter(void)
{
	struct termios raw;
	struct sigaction sa;
	const char *seq = "\x1b[?1049h\x1b[?25l\x1b[2J\x1b[H";

	if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
		seterr("TUI needs an interactive terminal");
		return -1;
	}
	if (tcgetattr(STDIN_FILENO, &g_saved_termios) != 0) {
		seterr("tcgetattr: %s", strerror(errno));
		return -1;
	}
	raw = g_saved_termios;
	raw.c_lflag &= (tcflag_t)~(ICANON | ECHO | ISIG | IEXTEN);
	raw.c_iflag &= (tcflag_t)~(IXON | ICRNL | BRKINT | INPCK | ISTRIP);
	raw.c_cc[VMIN] = 1;
	raw.c_cc[VTIME] = 0;
	if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) != 0) {
		seterr("tcsetattr: %s", strerror(errno));
		return -1;
	}
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = sig_handler;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGWINCH, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGHUP, &sa, NULL);
	if (write(STDOUT_FILENO, seq, strlen(seq)) < 0)
		{ /* ignore */ }
	g_raw_mode = 1;
	atexit(term_leave);
	return 0;
}

static void
term_size(int *rows, int *cols)
{
	struct winsize ws;

	*rows = 24;
	*cols = 80;
	if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_row > 0
			&& ws.ws_col > 0) {
		*rows = ws.ws_row;
		*cols = ws.ws_col;
	}
}

/* Print at most `width` bytes of s (good enough for ASCII/UTF-8 names). */
static void
print_fit(const char *s, int width)
{
	int len = (int)strlen(s);
	int use = len > width ? width : len;

	if (width <= 0)
		return;
	fwrite(s, 1, (size_t)use, stdout);
}

static int
read_key(void)
{
	unsigned char c;
	ssize_t n;

	for (;;) {
		n = read(STDIN_FILENO, &c, 1);
		if (n == 1)
			break;
		if (n < 0 && errno == EINTR)
			return -2; /* signal: let caller redraw */
		return -1;
	}
	if (c != 27)
		return c;
	{
		struct pollfd pfd = { .fd = STDIN_FILENO, .events = POLLIN };
		unsigned char b;

		if (poll(&pfd, 1, 40) <= 0)
			return 27;
		if (read(STDIN_FILENO, &b, 1) != 1)
			return 27;
		if (b == '[' || b == 'O') {
			if (poll(&pfd, 1, 40) <= 0)
				return 27;
			if (read(STDIN_FILENO, &b, 1) != 1)
				return 27;
			if (b == 'A')
				return 'k';
			if (b == 'B')
				return 'j';
			if (b == 'H')
				return 'g';
			if (b == 'F')
				return 'G';
		}
	}
	return 27;
}

static void
tui_draw(int sel, int top, const char *msg, const char *help)
{
	int rows, cols, list_h, i, line;
	char header[1024];

	term_size(&rows, &cols);
	list_h = rows - 5;
	if (list_h < 1)
		list_h = 1;
	if (sel < top)
		top = sel;
	if (sel >= top + list_h)
		top = sel - list_h + 1;
	if (top < 0)
		top = 0;

	printf("\x1b[H");
	printf("\x1b[1m");
	snprintf(header, sizeof(header), " Loom rice switcher  (%zu rice%s)  %s",
			g_nrices, g_nrices == 1 ? "" : "s", g_config_path);
	print_fit(header, cols - 1);
	printf("\x1b[0m\x1b[K\r\n");

	for (line = 0; line < list_h; line++) {
		i = top + line;
		if (i >= (int)g_nrices) {
			if (g_nrices == 0 && line == 0) {
				char empty[1024];

				snprintf(empty, sizeof(empty),
						" No rices in %s - add a `rices = { ... }` table",
						g_config_path);
				print_fit(empty, cols - 1);
				printf("\x1b[K\r\n");
			} else {
				printf("\x1b[K\r\n");
			}
			continue;
		}
		{
			int cnt = snapshot_file_count(g_rices[i].name);
			char linebuf[2048];
			const char *state;

			if (cnt < 0)
				state = "unsaved";
			else if (cnt == 0)
				state = "empty";
			else
				state = "saved";
			if (cnt >= 0) {
				snprintf(linebuf, sizeof(linebuf), " %c %-28s %s (%d file%s)",
						i == sel ? '>' : ' ', g_rices[i].name,
						state, cnt, cnt == 1 ? "" : "s");
			} else {
				snprintf(linebuf, sizeof(linebuf), " %c %-28s %s",
						i == sel ? '>' : ' ', g_rices[i].name, state);
			}
			if (i == sel)
				printf("\x1b[7m");
			print_fit(linebuf, cols - 1);
			if (i == sel) {
				int len = (int)strlen(linebuf);
				int pad = cols - 1 - len;

				while (pad-- > 0)
					putchar(' ');
				printf("\x1b[0m");
			}
			printf("\x1b[K\r\n");
		}
	}

	printf("\x1b[K");
	print_fit(msg && *msg ? msg : "", cols - 1);
	printf("\x1b[K\r\n");
	print_fit(help && *help ? help : "", cols - 1);
	printf("\x1b[K");
	fflush(stdout);
}

static int
tui_run(void)
{
	int sel = 0, top = 0;
	int confirm = 0, confirm_sel = 0;
	char msg[ERR_LEN + 64] = "";
	const char *help = " Up/Down: select  Enter: apply  s: save current  d: delete  r: reload  q: quit";

	if (term_enter() != 0)
		return -1;
	while (!g_stop) {
		int key;

		g_resized = 0;
		{
			char shown[ERR_LEN + 64];

			if (confirm) {
				snprintf(shown, sizeof(shown),
						"Delete saved snapshot of \"%s\"? (y/N)",
						g_rices[confirm_sel].name);
			} else {
				snprintf(shown, sizeof(shown), "%s", msg);
			}
			tui_draw(sel, top, shown, help);
		}
		key = read_key();
		if (key == -2)
			continue;
		if (key < 0)
			break;

		if (confirm) {
			if (key == 'y' || key == 'Y') {
				if (delete_snapshot(&g_rices[confirm_sel]) == 0)
					snprintf(msg, sizeof(msg), "Deleted snapshot of \"%s\"",
							g_rices[confirm_sel].name);
				else
					snprintf(msg, sizeof(msg), "Error: %s", g_err);
			} else {
				snprintf(msg, sizeof(msg), "Cancelled");
			}
			confirm = 0;
			continue;
		}

		if (key == 'q' || key == 'Q' || key == 3)
			break;
		if (key == 'k' || key == 'K') {
			if (g_nrices > 0)
				sel = (sel + (int)g_nrices - 1) % (int)g_nrices;
			continue;
		}
		if (key == 'j' || key == 'J') {
			if (g_nrices > 0)
				sel = (sel + 1) % (int)g_nrices;
			continue;
		}
		if (key == 'g') {
			sel = 0;
			continue;
		}
		if (key == 'G') {
			if (g_nrices > 0)
				sel = (int)g_nrices - 1;
			continue;
		}
		if (key == 'r' || key == 'R') {
			char *keep = g_nrices ? xstrdup(g_rices[sel].name) : NULL;

			if (load_config() == 0) {
				size_t i;

				sel = 0;
				if (keep) {
					for (i = 0; i < g_nrices; i++)
						if (strcmp(g_rices[i].name, keep) == 0) {
							sel = (int)i;
							break;
						}
				}
				snprintf(msg, sizeof(msg), "Reloaded %s", g_config_path);
			} else {
				snprintf(msg, sizeof(msg), "Error: %s", g_err);
			}
			free(keep);
			continue;
		}
		if (g_nrices == 0)
			continue;
		if (key == '\r' || key == '\n' || key == 'a' || key == 'A') {
			int nf = 0, nc = 0;

			if (apply_rice(&g_rices[sel], &nf, &nc) == 0)
				snprintf(msg, sizeof(msg),
						"Applied \"%s\" (%d file%s, %d command%s)",
						g_rices[sel].name, nf, nf == 1 ? "" : "s",
						nc, nc == 1 ? "" : "s");
			else
				snprintf(msg, sizeof(msg), "Error: %s", g_err);
			continue;
		}
		if (key == 's' || key == 'S') {
			int n = save_rice(&g_rices[sel]);

			if (n >= 0)
				snprintf(msg, sizeof(msg), "Saved \"%s\" (%d file%s)",
						g_rices[sel].name, n, n == 1 ? "" : "s");
			else
				snprintf(msg, sizeof(msg), "Error: %s", g_err);
			continue;
		}
		if (key == 'd' || key == 'D') {
			confirm = 1;
			confirm_sel = sel;
			continue;
		}
	}
	term_leave();
	return 0;
}

/* ------------------------------------------------------------------ */
/* startup and CLI                                                     */
/* ------------------------------------------------------------------ */

static char *
default_config_path(void)
{
	const char *xdg = getenv("XDG_CONFIG_HOME");
	const char *home = getenv("HOME");
	char *out;

	if (xdg && *xdg)
		return path_join(xdg, "loom/rices.lua");
	if (home && *home) {
		out = path_join(home, ".config/loom/rices.lua");
		return out;
	}
	return xstrdup("rices.lua");
}

static char *
default_data_dir(void)
{
	const char *env = getenv("LOOM_RICE_DATA");
	const char *xdg = getenv("XDG_DATA_HOME");
	const char *home = getenv("HOME");

	if (env && *env)
		return expand_home(env);
	if (xdg && *xdg)
		return path_join(xdg, "loom/rices");
	if (home && *home) {
		char *base = path_join(home, ".local/share");
		char *out = path_join(base, "loom/rices");

		free(base);
		return out;
	}
	return xstrdup("loom-rices");
}

static void
setup_paths(const char *cfg_arg)
{
	char *expanded;
	const char *env;

	if (cfg_arg && *cfg_arg) {
		g_config_path = expand_home(cfg_arg);
	} else {
		env = getenv("LOOM_RICE_CONFIG");
		if (env && *env)
			g_config_path = expand_home(env);
		else
			g_config_path = default_config_path();
	}
	if (!g_config_path) {
		fprintf(stderr, "loom-rice: HOME is not set\n");
		exit(EXIT_FAILURE);
	}
	expanded = expand_home(g_config_path);
	free(g_config_path);
	g_config_path = expanded ? expanded : xstrdup("rices.lua");
	g_config_dir = path_dirname(g_config_path);
	g_data_dir = default_data_dir();
}

static void
usage(FILE *fp)
{
	fprintf(fp,
			"Usage: loom-rice [-c CONFIG] [COMMAND]\n"
			"\n"
			"  (no command)      open the interactive TUI\n"
			"  list              list configured rices and whether they are saved\n"
			"  save NAME         save the current files of NAME as a snapshot\n"
			"  apply NAME        restore snapshot NAME and run its commands\n"
			"  delete NAME       delete the saved snapshot of NAME\n"
			"\n"
			"Config defaults to ~/.config/loom/rices.lua (or $LOOM_RICE_CONFIG).\n");
}

int
main(int argc, char **argv)
{
	const char *cfg_arg = NULL;
	const char *cmd = NULL;
	int i = 1;

	while (i < argc && argv[i][0] == '-') {
		if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
			usage(stdout);
			return EXIT_SUCCESS;
		}
		if (!strcmp(argv[i], "-c") && i + 1 < argc) {
			cfg_arg = argv[++i];
			i++;
			continue;
		}
		fprintf(stderr, "loom-rice: unknown option %s\n", argv[i]);
		usage(stderr);
		return EXIT_FAILURE;
	}
	setup_paths(cfg_arg);
	if (i < argc)
		cmd = argv[i++];

	if (load_config() != 0) {
		fprintf(stderr, "loom-rice: %s\n", g_err);
		return EXIT_FAILURE;
	}

	if (!cmd || !strcmp(cmd, "tui")) {
		if (tui_run() != 0) {
			fprintf(stderr, "loom-rice: %s\n", g_err);
			free_config();
			return EXIT_FAILURE;
		}
		free_config();
		return EXIT_SUCCESS;
	}

	if (!strcmp(cmd, "list")) {
		size_t k;

		for (k = 0; k < g_nrices; k++) {
			int n = snapshot_file_count(g_rices[k].name);

			if (n < 0)
				printf("%s\tunsaved\n", g_rices[k].name);
			else
				printf("%s\tsaved (%d files)\n", g_rices[k].name, n);
		}
		free_config();
		return EXIT_SUCCESS;
	}

	if (!strcmp(cmd, "save") || !strcmp(cmd, "apply")
			|| !strcmp(cmd, "delete")) {
		Rice *r;
		int rc = 0;

		if (i >= argc) {
			fprintf(stderr, "loom-rice: %s needs a rice name\n", cmd);
			free_config();
			return EXIT_FAILURE;
		}
		r = find_rice(argv[i]);
		if (!r) {
			fprintf(stderr, "loom-rice: no rice named \"%s\" in %s\n",
					argv[i], g_config_path);
			free_config();
			return EXIT_FAILURE;
		}
		if (!strcmp(cmd, "save")) {
			int n = save_rice(r);

			if (n < 0) {
				fprintf(stderr, "loom-rice: %s\n", g_err);
				rc = 1;
			} else {
				printf("Saved \"%s\" (%d file%s)\n", r->name, n,
						n == 1 ? "" : "s");
			}
		} else if (!strcmp(cmd, "delete")) {
			if (delete_snapshot(r) != 0) {
				fprintf(stderr, "loom-rice: %s\n", g_err);
				rc = 1;
			} else {
				printf("Deleted snapshot of \"%s\"\n", r->name);
			}
		} else {
			int nf = 0, nc = 0;

			if (apply_rice(r, &nf, &nc) != 0) {
				fprintf(stderr, "loom-rice: %s\n", g_err);
				rc = 1;
			} else {
				printf("Applied \"%s\" (%d file%s, %d command%s)\n",
						r->name, nf, nf == 1 ? "" : "s",
						nc, nc == 1 ? "" : "s");
			}
		}
		free_config();
		return rc ? EXIT_FAILURE : EXIT_SUCCESS;
	}

	fprintf(stderr, "loom-rice: unknown command %s\n", cmd);
	usage(stderr);
	free_config();
	return EXIT_FAILURE;
}
