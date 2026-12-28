/*
 * This file is part of irc9 - A very simple terminal IRC client.
 * https://xw3.org/murx/irc9
 *
 * Copyright 2026 Armin Jenewein <a@bsd.pm>
 * Licensed under the terms of the Apache-2.0 license.
 * https://opensource.org/license/apache-2-0
 */

/*
 * irc9 - a deliberately minimal console IRC client.
 *
 * No networks, no settings commands, no plugins. Just servers, windows,
 * and ctrl-n / ctrl-p to walk through them.
 */

#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700
#endif

#include <curses.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <locale.h>
#include <netdb.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>
#include <wctype.h>
#ifdef WITH_FUN
#include <fun/parser.h>
#include <fun/vm.h>
#endif
#ifdef USE_OPENSSL
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#endif

#define IRC9_VERSION "1.0"

#define HOSTLEN     128
#define NICKLEN      64
#define CHANLEN     128
#define INBUF      4096
#define MAXLINE     512
#define MAXINPUT    512
#define MAXHIST     256
#define MAXSCROLL  500
#define MAXWRAPROWS 128
#define TREEW       24
#define RETRY       5

#define CAP_NONE    0
#define CAP_LS      1
#define CAP_REQ     2
#define CAP_AUTH    3

typedef enum { W_SERVER, W_CHANNEL, W_QUERY } Wintype;

typedef struct Member {
    char nick[NICKLEN];
    uint32_t status;
    struct Member *next;
} Member;

typedef struct ScrollLine {
    char *text;
    size_t body_offset;
} ScrollLine;

typedef struct Window {
    char name[CHANLEN];
    char hostmask[128];
    char topic[MAXLINE];
    Wintype type;
    struct Server *srv;
    struct Window *next;
    ScrollLine *lines;
    int query_offline;
    int nlines;
    int unread;
    int channel_color;
    int sticky;
    int scroll;
    int syncing;
    struct timespec join_ts;
    Member *members;
} Window;

typedef struct AutojoinChannel {
    char name[CHANLEN];
    char *commands;
    const char *next_command;
    int joined;
    struct timespec due_at;
    struct AutojoinChannel *next;
} AutojoinChannel;

typedef struct BlacklistedNick {
    char nick[NICKLEN];
    struct BlacklistedNick *next;
} BlacklistedNick;

typedef struct ActiveNick {
    char nick[NICKLEN];
    int color;
    struct ActiveNick *next;
} ActiveNick;

typedef struct Server {
    char host[HOSTLEN];
    char *name;
    int port;
    char nick[NICKLEN];
    char user[NICKLEN];
    char real[128];
    int fd;
    int connected;
    int monitor;
    int connecting;
    char startup_spinner;
    unsigned long connect_gen;
    time_t retry_at;
    char inbuf[INBUF];
    size_t inlen;
    Window *windows;
    int tree_folded;
    Window *reply_win; /* where command replies are printed */
    int tls;
    int sasl;
    char sasl_user[NICKLEN];
    char sasl_pass[128];
    char *autocommand;
    char *startup_sticky;
    const char *next_autocommand;
    struct timespec autocommand_at;
    BlacklistedNick *blacklist;
    ActiveNick *active_nicks;
    int cap_state;
    char caps[512]; /* accumulated multi-line CAP LS reply */
    char umode[32];
    char prefix_modes[32], prefix_symbols[32], chanmodes[128];
#ifdef USE_OPENSSL
    SSL *ssl;
#endif
    AutojoinChannel *autojoin;
    AutojoinChannel *pending_autojoin;
    struct timespec next_autojoin;
    struct Server *next;
} Server;

/* A finished connection attempt, handed from the worker to the UI thread. */
typedef struct ConnectResult {
    Server *s;
    unsigned long gen;
    int fd;
    char err[128];
#ifdef USE_OPENSSL
    SSL *ssl;
#endif
} ConnectResult;

/* Immutable snapshot passed to a worker; the UI may change the Server meanwhile. */
typedef struct ConnectJob {
    Server *s;
    char host[HOSTLEN];
    int port;
#ifdef USE_OPENSSL
    int tls;
#endif
    unsigned long gen;
} ConnectJob;

static Server *servers;
static int connect_pipe[2] = { -1, -1 };
static Window *curwin;
static volatile sig_atomic_t quit_flag;
enum {
    DRAW_TREE = 1 << 0,
    DRAW_CHAT = 1 << 1,
    DRAW_STATUS = 1 << 2,
    DRAW_LAYOUT = 1 << 3,
    DRAW_CONTENT = DRAW_TREE | DRAW_CHAT | DRAW_STATUS
};
static unsigned int dirty = DRAW_LAYOUT;
static int input_column;
static int input_dirty;
static time_t status_minute;
static int scrollback_limit = MAXSCROLL;
static int log_limit;
static int cache_lock = -1;
static char cache_dir[PATH_MAX];
static ScrollLine *cache_lines;
static int cols = 80, lines = 24;
static int tree_offset;
static int hide_read_windows;
static int treew = TREEW, mainh = 1, chat_top = 1;
static SCREEN *screen;
static struct termios saved_terminal;
static int terminal_active;
static int terminal_color;
static int terminal_256_colors;
static int colored_nicks;
static int copy_view;
static int tree_hidden;
static long accent_color = -1;

enum {
    KEY_DELETE = KEY_MAX + 1,
    KEY_WORD_LEFT, KEY_WORD_RIGHT, KEY_TREE_UP, KEY_TREE_DOWN,
};

#ifdef USE_OPENSSL
static SSL_CTX *tls_ctx;
static int tls_verify;
#endif
static char g_nick[NICKLEN] = "irc9";
static char g_user[NICKLEN] = "irc9";
static char g_real[128] = "irc9 user";
typedef struct CommandAlias {
    char *name;
    char *command;
    struct CommandAlias *next;
} CommandAlias;

static CommandAlias *command_aliases;
static int strip_formatting = 1;
static int silent;

static char input[MAXINPUT];
static int input_len, input_pos;
static int saving;
static char save_path[MAXINPUT];
static int save_len, save_pos;
static char history[MAXHIST][MAXINPUT];
static int hist_n, hist_cur = -1;
static int history_enabled;
static char history_path[PATH_MAX];
static int comp_active, comp_index;
static char comp_prefix[MAXINPUT], comp_last[NICKLEN];
#define MAXRECENT 16
#define MAXCAND  128
static char recent_nicks[MAXRECENT][NICKLEN];
static int nrecent;
static char comp_cands[MAXCAND][NICKLEN];
static int comp_count, comp_start, comp_end;

/* ------------------------------------------------------------------ */
/* small helpers                                                       */

static void terminal_finish(void)
{
    if (!terminal_active) return;
    endwin();
    delscreen(screen);
    tcsetattr(STDIN_FILENO, TCSANOW, &saved_terminal);
    terminal_active = 0;
}

static void fatal(const char *msg)
{
    terminal_finish();
    fprintf(stderr, "irc9: %s\n", msg);
    exit(1);
}

static void *xmalloc(size_t n)
{
    void *p = malloc(n);
    if (!p) fatal("out of memory");
    return p;
}

static size_t size_add(size_t a, size_t b)
{
    if (a > SIZE_MAX - b) fatal("integer overflow");
    return a + b;
}

static size_t size_mul(size_t a, size_t b)
{
    if (a && b > SIZE_MAX / a) fatal("integer overflow");
    return a * b;
}

static void *xalloc_array(size_t n, size_t size)
{
    return xmalloc(size_mul(n, size));
}

static char *dupstr(const char *s)
{
    size_t n = size_add(strlen(s), 1);
    char *p = xmalloc(n);
    memcpy(p, s, n);
    return p;
}

static char *dupnstr(const char *s, size_t n)
{
    char *p = xmalloc(size_add(n, 1));
    memcpy(p, s, n);
    p[n] = 0;
    return p;
}

static void fmttime(char *buf, size_t sz, const char *fmt)
{
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    strftime(buf, sz, fmt, &tm);
}

static int is_channel(const char *s)
{
    return s && (*s == '#' || *s == '&' || *s == '+' || *s == '!');
}

static Server *server_window_owner(void)
{
    return servers;
}

static Window *serverwin(Server *s)
{
    return s->windows; /* created first for every server */
}

static Window *reply_window(Server *s)
{
    return s->reply_win ? s->reply_win : serverwin(s);
}

/* ------------------------------------------------------------------ */
/* windows and scrollback                                              */

static void appendf(Window *w, const char *fmt, ...);

static int conversation_path(const Window *w, char *path, size_t size)
{
    char key[HOSTLEN + CHANLEN + 32], name[CHANLEN];
    snprintf(key, sizeof key, "%s/%d/%d/%s", w->srv->host, w->srv->port, w->type, w->name);
    uint64_t hash = UINT64_C(14695981039346656037);
    for (const unsigned char *c = (const unsigned char *)key; *c; c++) {
        unsigned char lower = *c >= 'A' && *c <= 'Z' ? *c + ('a' - 'A') : *c;
        hash = (hash ^ lower) * UINT64_C(1099511628211);
    }
    size_t name_length = strlen(w->name);
    for (size_t i = 0; i < name_length; i++) {
        unsigned char c = (unsigned char)w->name[i];
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        name[i] = strchr("abcdefghijklmnopqrstuvwxyz0123456789#&-_.", c) ? c : '_';
    }
    name[name_length] = 0;
    return snprintf(path, size, "%s/%s-%016llx", cache_dir, name,
                    (unsigned long long)hash) < (int)size ? 0 : -1;
}

static int write_conversation(const char *path, size_t first, size_t count)
{
    char temp[PATH_MAX];
    if (snprintf(temp, sizeof temp, "%s/.tmp-XXXXXX", cache_dir) >= (int)sizeof temp)
        return -1;
    int fd = mkstemp(temp);
    if (fd < 0) return -1;
    FILE *file = fdopen(fd, "w");
    int ok = file != NULL;
    if (file) {
        /* Store the copy-view offset and escaped text on one line. */
        for (size_t i = 0; i < count && ok; i++) {
            const ScrollLine *line = &cache_lines[(first + i) % log_limit];
            fprintf(file, "%zu\t", line->body_offset);
            for (const char *c = line->text; *c; c++) {
                if (*c == '\n') fputs("\\n", file);
                else if (*c == '\\') fputs("\\\\", file);
                else fputc((unsigned char)*c, file);
            }
            ok = fputc('\n', file) != EOF && !ferror(file);
        }
        if (fclose(file) != 0) ok = 0;
    } else {
        close(fd);
    }
    if (ok && rename(temp, path) == 0) return 0;
    unlink(temp);
    return -1;
}

static void conversation_cache(Window *w, const ScrollLine *added)
{
    if (cache_lock < 0 || w->type == W_SERVER) return;

    char path[PATH_MAX];
    /* Lock across both reading and replacing the file to keep concurrent writes. */
    struct flock lock = { .l_type = F_WRLCK, .l_whence = SEEK_SET };
    if (conversation_path(w, path, sizeof path) < 0 ||
        fcntl(cache_lock, F_SETLKW, &lock) < 0) return;

    size_t first = 0, count = 0, limit = (size_t)log_limit;
    int trim = 0, failed = 0;
    FILE *file = fopen(path, "r");
    if (file) {
        char *record = NULL;
        size_t capacity = 0;
        ssize_t length;
        while ((length = getline(&record, &capacity, file)) > 0) {
            if (record[length - 1] != '\n' || memchr(record, 0, (size_t)length)) continue;
            record[length - 1] = 0;
            char *end;
            unsigned long offset = strtoul(record, &end, 10);
            if (!isdigit((unsigned char)record[0]) || *end != '\t') continue;

            char *text = end + 1, *out = text;
            for (const char *c = text; *c; c++) {
                if (*c == '\\' && c[1] == 'n') {
                    *out++ = '\n';
                    c++;
                } else {
                    if (*c == '\\' && c[1] == '\\') c++;
                    *out++ = *c;
                }
            }
            *out = 0;
            if (offset > (size_t)(out - text)) continue;
            if (count == limit) {
                free(cache_lines[first].text);
                first = (first + 1) % limit;
                count--;
                trim = 1;
            }
            cache_lines[(first + count++) % limit] = (ScrollLine){dupstr(text), offset};
        }
        free(record);
        failed = ferror(file);
        fclose(file);
    } else {
        failed = errno != ENOENT;
    }

    if (added) {
        if (count == limit) {
            free(cache_lines[first].text);
            first = (first + 1) % limit;
            count--;
        }
        cache_lines[(first + count++) % limit] =
            (ScrollLine){dupstr(added->text), added->body_offset};
    }

    if (!failed && (added || trim))
        failed = write_conversation(path, first, count) < 0;
    lock.l_type = F_UNLCK;
    fcntl(cache_lock, F_SETLK, &lock);

    for (size_t i = 0; i < count; i++) {
        ScrollLine line = cache_lines[(first + i) % limit];
        if (!added && count - i <= (size_t)scrollback_limit)
            w->lines[w->nlines++] = line;
        else
            free(line.text);
    }
    if (failed) {
        close(cache_lock);
        cache_lock = -1;
        appendf(w->srv->windows, "* cannot update conversation cache %s", path);
    }
}

static void window_insert(Server *s, Window *w)
{
    Window **link = &s->windows;
    while (*link && ((*link)->type < w->type ||
           ((*link)->type == w->type && strcmp((*link)->name, w->name) <= 0)))
        link = &(*link)->next;
    w->next = *link;
    *link = w;
}

static void sendf(Server *s, const char *fmt, ...);

static void monitor_query(Window *w, char action)
{
    if (w->type == W_QUERY && w->srv->monitor &&
        w->name[0] && !strpbrk(w->name, " ,\t\r\n"))
        sendf(w->srv, "MONITOR %c %s", action, w->name);
}

static Window *window_new(Server *s, const char *name, Wintype type)
{
    Window *w = xmalloc(sizeof *w);
    memset(w, 0, sizeof *w);
    snprintf(w->name, sizeof w->name, "%s", name);
    w->type = type;
    w->srv = s;
    w->lines = xalloc_array(scrollback_limit, sizeof *w->lines);
    window_insert(s, w);
    conversation_cache(w, NULL);
    dirty |= DRAW_TREE;
    monitor_query(w, '+');
    return w;
}

static Window *window_find(Server *s, const char *name)
{
    for (Window *w = s->windows; w; w = w->next)
        if (strcasecmp(w->name, name) == 0)
            return w;
    return NULL;
}

static Window *window_get(Server *s, const char *name, Wintype type)
{
    Window *w = window_find(s, name);
    if (!w) w = window_new(s, name, type);
    return w;
}

static int window_visible_in_tree(const Window *w)
{
    if (w->type == W_SERVER) return 1;
    return !w->srv->tree_folded &&
           (!hide_read_windows || w == curwin || w->sticky || w->unread);
}

static Window *next_visible_window(Window *w)
{
    if (w->srv->tree_folded) return NULL;
    for (w = w->next; w; w = w->next)
        if (window_visible_in_tree(w)) return w;
    return NULL;
}

static void position_tree(int delta, int reveal_current)
{
    int height = lines > 5 ? lines - 5 : 1;
    int count = 0, current = -1;
    for (Server *s = servers; s; s = s->next)
        for (Window *w = s->windows; w; w = next_visible_window(w), count++)
            if (w == curwin) current = count;

    int offset = tree_offset + delta;
    if (reveal_current && current >= 0) {
        if (current < offset) offset = current;
        if (current >= offset + height) offset = current - height + 1;
    }
    int limit = count > height ? count - height : 0;
    if (offset < 0) offset = 0;
    if (offset > limit) offset = limit;
    tree_offset = offset;
}

static void focus_window(Window *w)
{
    if (!w || w == curwin) return;
    curwin = w;
    if (w->type != W_SERVER) w->srv->tree_folded = 0;
    curwin->scroll = 0;
    curwin->unread = 0;
    position_tree(0, 1);
    dirty |= DRAW_CONTENT;
}

static void window_clear(Window *w)
{
    if (!w) return;
    for (int i = 0; i < w->nlines; i++) free(w->lines[i].text);
    w->nlines = 0;
    w->scroll = 0;
    w->unread = 0;
    dirty |= DRAW_CONTENT;
}

static void window_close(Server *s, Window *w)
{
    if (!w || w == s->windows) return; /* never close the server window */
    Window **p = &s->windows;
    while (*p && *p != w) p = &(*p)->next;
    if (!*p) return;
    monitor_query(w, '-');
    *p = w->next;
    for (int i = 0; i < w->nlines; i++) free(w->lines[i].text);
    free(w->lines);
    for (Member *m = w->members; m; ) {
        Member *mn = m->next; free(m); m = mn;
    }
    if (s->reply_win == w) s->reply_win = NULL;
    if (curwin == w) {
        if (saving) input_dirty = 1;
        saving = 0;
        focus_window(s->windows);
    }
    free(w);
    dirty |= DRAW_CONTENT;
}

static int hex_digit(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + c - 'a';
    if (c >= 'A' && c <= 'F') return 10 + c - 'A';
    return -1;
}

static int parse_rrggbb(const char *s, long *rgb)
{
    long value = 0;
    for (int i = 0; i < 6; i++) {
        int digit = hex_digit((unsigned char)s[i]);
        if (digit < 0) return 0;
        value = value * 16 + digit;
    }
    *rgb = value;
    return 1;
}

static int rgb24_to_term(int rgb)
{
    rgb &= 0xffffff;
    if (terminal_color && COLORS >= 256) {
        int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
        /* xterm 6x6x6 color cube: 16 + 36*r + 6*g + b (levels 0..5). */
        return 16 + 36 * ((r + 25) / 51) + 6 * ((g + 25) / 51) + (b + 25) / 51;
    }
    {
        int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
        int maxc = r > g ? (r > b ? r : b) : (g > b ? g : b);
        int minc = r < g ? (r < b ? r : b) : (g < b ? g : b);
        int ansi;
        if (maxc < 48) ansi = 0;
        else if (maxc - minc < 32) ansi = (maxc > 160) ? 7 : 8;
        else if (r >= g && r >= b) ansi = (g > 96) ? 3 : 1;
        else if (g >= r && g >= b) ansi = (b > 96) ? 6 : 2;
        else ansi = (r > 96) ? 5 : 4;
        /* sentinel: terminal basic ANSI color index (0-8), not mIRC 0-15 */
        return 0x2000000 + ansi;
    }
}

static void append_hex_rgb(char *out, size_t outsz, size_t *j, long rgb)
{
    /* Internal escape: \004<color>; sets foreground. Decimal terminal color
     * index, or 0x1000000+RGB for direct color. Terminated by ';'. */
    int color = rgb24_to_term((int)rgb);
    *j += (size_t)snprintf(out + *j, outsz > *j ? outsz - *j : 0, "\004%d;", color);
}

static char *expand_fun_colors(const char *s)
{
    size_t n = strlen(s);
    size_t outsz = size_add(n * 4, 32);
    char *out = xmalloc(outsz);
    size_t j = 0;

    for (size_t i = 0; i < n; ) {
        if (s[i] == '<') {
            long rgb;
            if (i + 8 <= n && s[i + 1] != '/' && parse_rrggbb(s + i + 1, &rgb) && s[i + 7] == '>') {
                append_hex_rgb(out, outsz, &j, rgb);
                i += 8;
                continue;
            }
            if (i + 9 <= n && s[i + 1] == '/' && parse_rrggbb(s + i + 2, &rgb) && s[i + 8] == '>') {
                j += (size_t)snprintf(out + j, outsz > j ? outsz - j : 0, "\004;");
                i += 9;
                continue;
            }
        }
        out[j++] = s[i++];
        if (j + 32 >= outsz) {
            outsz = size_add(outsz * 2, 32);
            char *grown = realloc(out, outsz);
            if (!grown) { free(out); return dupstr(s); }
            out = grown;
                    }
    }
    out[j] = '\0';
    return out;
}

static char *strip_ircfmt(const char *s)
{
    size_t n = strlen(s);
    char *out = xmalloc(size_add(n, 1));
    size_t j = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == 0x02 || c == 0x1d || c == 0x1f || c == 0x16 || c == 0x0f) continue;
        if (c == 0x04) {
            size_t k = i + 1;
            while (k < n && isdigit((unsigned char)s[k])) k++;
            if (k < n && s[k] == ';') i = k;
            continue;
        }
        if (c == 0x03) {
            i++;
            if (i < n && isdigit((unsigned char)s[i])) {
                i++;
                if (i < n && isdigit((unsigned char)s[i])) i++;
                while (i < n && isdigit((unsigned char)s[i])) i++;
                if (i < n && s[i] == ',' && i + 1 < n && isdigit((unsigned char)s[i + 1])) {
                    i += 2;
                    while (i < n && isdigit((unsigned char)s[i])) i++;
                }
            }
            i--;
            continue;
        }
        out[j++] = (char)c;
    }
    out[j] = 0;
    return out;
}

static void set_channel_topic(Window *w, const char *topic)
{
    if (!w || w->type != W_CHANNEL) return;
    char *plain = strip_formatting ? strip_ircfmt(topic) : NULL;
    snprintf(w->topic, sizeof w->topic, "%s", plain ? plain : topic);
    free(plain);
    if (w == curwin) dirty |= DRAW_CHAT;
}

static void win_append_raw(Window *w, const char *text, int keep_formatting, size_t body_offset)
{
    if (w->nlines == scrollback_limit) {
        free(w->lines[0].text);
        memmove(w->lines, w->lines + 1, (scrollback_limit - 1) * sizeof *w->lines);
        w->nlines--;
    }
    char stamp[16], *line;
    char *clean = strip_formatting && !keep_formatting ? strip_ircfmt(text) : dupstr(text);
    fmttime(stamp, sizeof stamp, "[%H:%M] ");
    size_t sz = size_add(size_add(strlen(stamp), strlen(clean)), 1);
    line = xmalloc(sz);
    snprintf(line, sz, "%s%s", stamp, clean);
    if (body_offset > strlen(clean)) body_offset = strlen(clean);
    w->lines[w->nlines++] = (ScrollLine){line, strlen(stamp) + body_offset};
    free(clean);
    conversation_cache(w, &w->lines[w->nlines - 1]);
    if (w->scroll > 0 && w->scroll < scrollback_limit * MAXWRAPROWS) w->scroll++;
    dirty |= w == curwin ? DRAW_CHAT : DRAW_TREE;
}

static void appendf(Window *w, const char *fmt, ...)
{
    char buf[MAXLINE * 2];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    win_append_raw(w, buf, 0, 0);
}

static void check_day_change(time_t now)
{
    static struct tm previous;
    static time_t last_check;
    struct tm today;
    if (now == last_check || !localtime_r(&now, &today)) return;
    last_check = now;
    int changed = previous.tm_mday && (previous.tm_year != today.tm_year ||
                                      previous.tm_yday != today.tm_yday);
    previous = today;
    if (!changed) return;

    char date[128];
    if (!strftime(date, sizeof date, "%a %b %d %Y", &today)) return;
    for (Server *s = servers; s; s = s->next)
        for (Window *w = s->windows; w; w = w->next)
            if (w->type == W_CHANNEL)
                appendf(w, "--- Day changed %s", date);
}

static ActiveNick **active_nick_slot(Server *s, const char *nick)
{
    ActiveNick **slot = &s->active_nicks;
    while (*slot && strcasecmp((*slot)->nick, nick) != 0)
        slot = &(*slot)->next;
    return slot;
}

static int chat_color(const char *name)
{
    static const int palette[] = {2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13};
    uint32_t hash = 0;
    for (const unsigned char *c = (const unsigned char *)name; *c; c++)
        hash = hash * 33 + (unsigned char)tolower(*c);
    if (terminal_256_colors) return 28 + hash % 60;
    return palette[hash % (sizeof palette / sizeof *palette)];
}

static void activate_nick(Server *s, const char *nick)
{
    if (!*nick || strcasecmp(s->nick, nick) == 0) return;
    ActiveNick **slot = active_nick_slot(s, nick);
    if (*slot) return;

    ActiveNick *entry = xmalloc(sizeof *entry);
    snprintf(entry->nick, sizeof entry->nick, "%s", nick);
    entry->color = chat_color(nick);
    entry->next = s->active_nicks;
    s->active_nicks = entry;
    if (colored_nicks) dirty |= DRAW_TREE;
}

static void rename_active_nick(Server *s, const char *oldnick, const char *newnick)
{
    ActiveNick *entry = *active_nick_slot(s, oldnick);
    if (!entry || strcasecmp(oldnick, newnick) == 0) return;

    ActiveNick **slot = active_nick_slot(s, newnick);
    if (*slot) {
        ActiveNick *previous = *slot;
        *slot = previous->next;
        free(previous);
    }
    snprintf(entry->nick, sizeof entry->nick, "%s", newnick);
}

static int nick_color(const Server *s, const char *nick, size_t len)
{
    if (strlen(s->nick) == len && strncasecmp(s->nick, nick, len) == 0) return 3;
    for (const ActiveNick *entry = s->active_nicks; entry; entry = entry->next)
        if (strlen(entry->nick) == len && strncasecmp(entry->nick, nick, len) == 0)
            return entry->color;
    return 15;
}

static void append_nickf(Window *w, const char *before, const char *identity,
                         const char *separator, const char *fmt, ...)
{
    char after[MAXLINE * 2];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(after, sizeof after, fmt, ap);
    va_end(ap);

    char *plain = strip_formatting ? strip_ircfmt(after) : NULL;
    const char *body = plain ? plain : after;
    size_t prefix = strlen(before) + strlen(identity) + strlen(separator);
    if (colored_nicks && terminal_color && w->type != W_SERVER) {
        size_t len = strcspn(identity, "!@");
        prefix += 4; /* Three bytes to set the IRC color, one to reset it. */
        size_t size = size_add(prefix, size_add(strlen(body), 1));
        char *line = xmalloc(size);
        snprintf(line, size, "%s\003%02d%.*s\003%s%s%s",
                 before, nick_color(w->srv, identity, len), (int)len, identity,
                 identity + len, separator, body);
        win_append_raw(w, line, 1, prefix);
        free(line);
    } else {
        char line[MAXLINE * 2];
        snprintf(line, sizeof line, "%s%s%s%s", before, identity, separator, body);
        win_append_raw(w, line, 1, prefix);
    }
    free(plain);
}

static void switch_window(int dir)
{
    if (!curwin) return;
    Window *target = NULL;

    if (dir > 0) {
        target = next_visible_window(curwin);
        if (!target)
            for (Server *s = curwin->srv->next; s; s = s->next)
                if (s->windows) { target = s->windows; break; }
        if (!target)
            for (Server *t = servers; t; t = t->next)
                if (t->windows) { target = t->windows; break; }
    } else {
        for (Server *s = servers; s; s = s->next)
            for (Window *w = s->windows; w; w = next_visible_window(w)) {
                if (w == curwin) goto found;
                target = w;
            }
    found:;
        if (!target)
            for (Server *s = servers; s; s = s->next)
                if (s->windows) {
                    Window *last = s->windows;
                    for (Window *w = next_visible_window(last); w; w = next_visible_window(w))
                        last = w;
                    target = last;
                }
    }
    focus_window(target);
}

/* ------------------------------------------------------------------ */
/* channel members (only used to route QUIT / NICK notices)            */

static Member *member_find(Window *w, const char *nick)
{
    for (Member *m = w->members; m; m = m->next)
        if (strcasecmp(m->nick, nick) == 0)
            return m;
    return NULL;
}

static Member *member_add(Window *w, const char *nick)
{
    Member *existing = member_find(w, nick);
    if (existing) return existing;
    Member *m = xmalloc(sizeof *m);
    snprintf(m->nick, sizeof m->nick, "%s", nick);
    m->status = 0;
    m->next = w->members;
    w->members = m;
    return m;
}

static void member_modes(Window *w, const char *modes, char **args, int count)
{
    Server *s = w->srv;
    int adding = 1;
    int param = 0;
    for (const char *p = modes; *p; p++) {
        if (*p == '+' || *p == '-') {
            adding = *p == '+';
            continue;
        }
        const char *prefix = strchr(s->prefix_modes, *p);
        if (prefix) {
            if (param >= count) break;
            Member *m = member_find(w, args[param++]);
            if (m) {
                uint32_t bit = UINT32_C(1) << (prefix - s->prefix_modes);
                if (adding) m->status |= bit;
                else m->status &= ~bit;
            }
        } else {
            int group = 0;
            for (const char *c = s->chanmodes; *c; c++) {
                if (*c == ',') group++;
                else if (*c == *p) {
                    if (group < 2 || (group == 2 && adding)) param++;
                    break;
                }
            }
        }
    }
}

static void member_remove(Window *w, const char *nick)
{
    Member **p = &w->members;
    while (*p) {
        if (strcasecmp((*p)->nick, nick) == 0) {
            Member *old = *p;
            *p = old->next;
            free(old);
            return;
        }
        p = &(*p)->next;
    }
}

static void member_rename(Window *w, const char *oldnick, const char *newnick)
{
    Member *m = member_find(w, oldnick);
    if (m) snprintf(m->nick, sizeof m->nick, "%s", newnick);
}

static int member_cmp(const void *a, const void *b)
{
    const Member *const *left = (const Member *const *)a;
    const Member *const *right = (const Member *const *)b;
    return strcasecmp((*left)->nick, (*right)->nick);
}

/* Print the locally tracked nicklist in a channel's scrollback. */
static void show_names(Window *w)
{
    if (!w) return;
    if (w->type != W_CHANNEL) {
        appendf(w, "* no nicklist here; select a channel");
        return;
    }

    size_t count = 0;
    for (Member *m = w->members; m; m = m->next) count++;

    Member **sorted = NULL;
    if (count > 0) {
        sorted = xmalloc(count * sizeof *sorted);
        size_t i = 0;
        for (Member *m = w->members; m; m = m->next)
            sorted[i++] = m;
        qsort(sorted, count, sizeof *sorted, member_cmp);
    }

    char line[MAXLINE * 2];
    int len = snprintf(line, sizeof line, "* %zu on %s:", count, w->name);
    if (len < 0) len = 0;
    if ((size_t)len >= sizeof line) len = (int)sizeof line - 1;

    for (size_t i = 0; i < count; i++) {
        Member *m = sorted[i];
        size_t room = sizeof line - (size_t)len - 1;
        int add;
        if (colored_nicks && terminal_color)
            add = snprintf(line + len, room, " \003%02d%s\003%s",
                           nick_color(w->srv, m->nick, strlen(m->nick)), m->nick,
                           m->status ? "*" : "");
        else
            add = snprintf(line + len, room, " %s%s", m->nick, m->status ? "*" : "");
        if (add <= 0 || (size_t)add >= room) break;
        len += add;
    }
    line[len] = 0;
    win_append_raw(w, line, colored_nicks, 0);
    free(sorted);
}

/* ------------------------------------------------------------------ */
/* config                                                              */

static int parse_port(const char *str)
{
    char *end = NULL;
    errno = 0;
    long v = strtol(str, &end, 10);
    if (errno == ERANGE || end == str || *end != '\0' || v < 1 || v > 65535)
        return 6667;
    return (int)v;
}

static void load_blacklist(Server *s, char *list)
{
    char *save = NULL;
    for (char *nick = strtok_r(list, ",", &save); nick;
         nick = strtok_r(NULL, ",", &save)) {
        nick += strspn(nick, " \t");
        size_t len = strlen(nick);
        while (len && (nick[len - 1] == ' ' || nick[len - 1] == '\t'))
            nick[--len] = 0;
        if (!len) continue;
        if (len >= NICKLEN || strpbrk(nick, " \t\r")) {
            fprintf(stderr, "irc9: ignoring invalid blacklist nickname: %s\n", nick);
            continue;
        }
        BlacklistedNick *entry = xmalloc(sizeof *entry);
        strcpy(entry->nick, nick);
        entry->next = s->blacklist;
        s->blacklist = entry;
    }
}

static int is_fun_command(const char *line)
{
    return strncmp(line, ":fun", 4) == 0 &&
           (line[4] == 0 || line[4] == ' ' || line[4] == '\t');
}

/* A comma starts another command before a slash command or :fun. */
static const char *configured_command_end(const char *command, const char **next)
{
    for (const char *comma = strchr(command, ','); comma; comma = strchr(comma + 1, ',')) {
        const char *following = comma + 1 + strspn(comma + 1, " \t");
        if (*following == '/' || is_fun_command(following)) {
            *next = following;
            return comma;
        }
    }
    *next = NULL;
    return command + strlen(command);
}

static int valid_configured_commands(const char *command, int allow_raw)
{
    if (!*command || strchr(command, '\r')) return 0;
    while (command) {
        const char *next;
        const char *end = configured_command_end(command, &next);
        if (*command == '/' || is_fun_command(command)) {
            if (end - command >= MAXINPUT ||
                command + 1 + strspn(command + 1, " \t") >= end)
                return 0;
        } else if (!allow_raw || end - command > MAXLINE - 2) {
            return 0;
        }
        command = next;
    }
    return 1;
}

static CommandAlias *find_command_alias(const char *line, size_t len)
{
    for (CommandAlias *alias = command_aliases; alias; alias = alias->next) {
        if (strlen(alias->name) == len &&
            (line[0] == '/' ? strncasecmp(alias->name, line, len) == 0
                            : strncmp(alias->name, line, len) == 0))
            return alias;
    }
    return NULL;
}

static void load_config(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) {
        fprintf(stderr, "irc9: cannot open config %s: %s\n", path, strerror(errno));
        exit(1);
    }

    char line[1024];
    Server *last = NULL;
    AutojoinChannel **channel_tail = NULL;
    while (fgets(line, sizeof line, f)) {
        size_t n = strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
        char *p = line;
        while (isspace((unsigned char)*p)) p++;
        if (!*p || *p == '#') continue; /* whole-line comments only */

        char *key = NULL, *a1 = NULL, *a2 = NULL, *a3 = NULL;
        char *save = NULL;
        key = strtok_r(p, " \t", &save);
        if (!key) continue;
        if (strcasecmp(key, "name") == 0) {
            if (save) save += strspn(save, " \t");
            size_t len = save ? strlen(save) : 0;
            while (len && (save[len - 1] == ' ' || save[len - 1] == '\t'))
                save[--len] = 0;
            if (last && len) {
                free(last->name);
                last->name = dupstr(save);
            } else {
                fprintf(stderr, "irc9: name requires a server and a display name\n");
            }
            continue;
        }
        if (strcasecmp(key, "blacklist") == 0) {
            if (last && save && *save)
                load_blacklist(last, save);
            else
                fprintf(stderr, "irc9: blacklist requires a server and a list of nicknames\n");
            continue;
        }
        if (strcasecmp(key, "sticky") == 0) {
            if (save) save += strspn(save, " \t");
            if (last && save && *save) {
                free(last->startup_sticky);
                last->startup_sticky = dupstr(save);
            } else {
                fprintf(stderr, "irc9: sticky requires a server and a list of channels and nicknames\n");
            }
            continue;
        }
        if (strcasecmp(key, "autocommand") == 0) {
            if (save) save += strspn(save, " \t");
            if (last && save && valid_configured_commands(save, 1)) {
                free(last->autocommand);
                last->autocommand = dupstr(save);
            } else {
                fprintf(stderr, "irc9: autocommand requires a server and valid commands\n");
            }
            continue;
        }
        a1 = strtok_r(NULL, " \t", &save);
        if (strcasecmp(key, "alias") == 0) {
            const char *command = save ? save + strspn(save, " \t") : "";
            if (!a1 || !strchr(":/", a1[0]) || !a1[1] ||
                (*command != ':' && *command != '/') ||
                strcspn(command, " \t") < 2 || strlen(command) >= MAXINPUT ||
                strchr(command, '\r')) {
                fprintf(stderr, "irc9: alias requires a prefixed name and command\n");
                continue;
            }
            CommandAlias *alias = find_command_alias(a1, strlen(a1));
            if (alias) {
                free(alias->command);
            } else {
                alias = xmalloc(sizeof *alias);
                *alias = (CommandAlias){ .name = dupstr(a1), .next = command_aliases };
                command_aliases = alias;
            }
            alias->command = dupstr(command);
            continue;
        }
        if (strcasecmp(key, "channel") == 0) {
            if (channel_tail && a1 && strlen(a1) < CHANLEN) {
                AutojoinChannel *channel = xmalloc(sizeof *channel);
                *channel = (AutojoinChannel){0};
                strcpy(channel->name, a1);
                *channel_tail = channel;
                channel_tail = &channel->next;

                const char *command = save ? save + strspn(save, " \t") : "";
                if (valid_configured_commands(command, 0)) {
                    channel->commands = dupstr(command);
                    channel->next_command = channel->commands;
                } else if (*command)
                    fprintf(stderr, "irc9: ignoring invalid command for channel %s\n", a1);
            }
            continue;
        }
        a2 = strtok_r(NULL, " \t", &save);
        a3 = strtok_r(NULL, " \t", &save);

        if (strcasecmp(key, "nick") == 0 && a1) {
            snprintf(g_nick, sizeof g_nick, "%s", a1);
        } else if (strcasecmp(key, "user") == 0 && a1) {
            snprintf(g_user, sizeof g_user, "%s", a1);
        } else if (strcasecmp(key, "real") == 0 && a1) {
            if (a2) snprintf(g_real, sizeof g_real, "%s %s", a1, a2);
            else snprintf(g_real, sizeof g_real, "%s", a1);
        } else if (strcasecmp(key, "server") == 0 && a1) {
            Server *s = xmalloc(sizeof *s);
            memset(s, 0, sizeof *s);
            snprintf(s->host, sizeof s->host, "%s", a1);
            s->port = a2 ? parse_port(a2) : 6667;
            if (a3 && (strcasecmp(a3, "ssl") == 0 || strcasecmp(a3, "tls") == 0))
                s->tls = 1;
            snprintf(s->nick, sizeof s->nick, "%s", g_nick);
            snprintf(s->user, sizeof s->user, "%s", g_user);
            snprintf(s->real, sizeof s->real, "%s", g_real);
            strcpy(s->prefix_modes, "qaohv");
            strcpy(s->prefix_symbols, "~&@%+");
            strcpy(s->chanmodes, "beI,k,l,imnst");
            s->fd = -1;
            s->retry_at = 0;
            if (!servers) servers = s; else last->next = s;
            last = s;
            channel_tail = &s->autojoin;
            window_new(s, s->host, W_SERVER);
        } else if (strcasecmp(key, "sasl") == 0 && a1 && a2 && last) {
            snprintf(last->sasl_user, sizeof last->sasl_user, "%s", a1);
            snprintf(last->sasl_pass, sizeof last->sasl_pass, "%s", a2);
            last->sasl = 1;
        } else if ((strcasecmp(key, "strip_formatting") == 0 ||
                    strcasecmp(key, "stripfmt") == 0) && a1) {
            strip_formatting = !strcasecmp(a1, "on") || !strcasecmp(a1, "true") ||
                               !strcasecmp(a1, "yes") || strcmp(a1, "1") == 0;
        } else {
            fprintf(stderr, "irc9: ignoring config line: %s\n", line);
        }
    }
    fclose(f);

    if (!servers) {
        fprintf(stderr, "irc9: config has no server lines\n");
        exit(1);
    }
}

/* ------------------------------------------------------------------ */
/* network                                                             */

static ssize_t net_read(Server *s, void *buf, size_t len)
{
    if (len > INT_MAX) len = INT_MAX; /* SSL_read/write take int */
#ifdef USE_OPENSSL
    if (s->ssl) return SSL_read(s->ssl, buf, (int)len);
#endif
    return recv(s->fd, buf, len, 0);
}

static ssize_t net_write(Server *s, const void *buf, size_t len)
{
    if (len > INT_MAX) len = INT_MAX; /* SSL_read/write take int */
#ifdef USE_OPENSSL
    if (s->ssl) return SSL_write(s->ssl, buf, (int)len);
#endif
    return send(s->fd, buf, len, 0);
}

static void send_all(Server *s, const char *buf, size_t len)
{
    size_t off = 0;
    while (off < len) {
        ssize_t n = net_write(s, buf + off, len - off);
        if (n > 0) { off += (size_t)n; continue; }
#ifdef USE_OPENSSL
        if (s->ssl) {
            int err = SSL_get_error(s->ssl, (int)n);
            if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) {
                struct pollfd pfd = {
                    .fd = s->fd,
                    .events = err == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT
                };
                poll(&pfd, 1, 1000);
                continue;
            }
            break;
        }
#endif
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) continue;
        break;
    }
}

static void sendf(Server *s, const char *fmt, ...)
{
    if (s->fd < 0) return;
    char buf[MAXLINE * 2];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf - 2, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= sizeof buf - 2) return; /* encoding error or truncation */
    size_t len = strlen(buf);
    buf[len] = '\r';
    buf[len + 1] = '\n';
    buf[len + 2] = 0;
    send_all(s, buf, len + 2);
}

static void connect_fail(Server *s, const char *why)
{
    appendf(serverwin(s), "* cannot connect to %s:%d (%s)", s->host, s->port, why);
    s->retry_at = time(NULL) + RETRY;
}

static void errno_string(int e, char *buf, size_t sz)
{
    strerror_r(e, buf, sz);
    buf[sz - 1] = 0;
}

#ifdef USE_OPENSSL
static int tls_connect(SSL *ssl, int fd)
{
    for (;;) {
        int r = SSL_connect(ssl);
        if (r == 1) return 0;
        int err = SSL_get_error(ssl, r);
        if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) {
            struct pollfd pfd = {
                .fd = fd,
                .events = err == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT
            };
            if (poll(&pfd, 1, 3000) <= 0) return -1;
            continue;
        }
        return -1;
    }
}
#endif

/* DNS, connect and TLS handshake all happen here, never on the UI thread. */
static void *connect_thread(void *arg)
{
    ConnectJob *job = arg;
    const char *host = job->host;
    int port = job->port;
#ifdef USE_OPENSSL
    int tls = job->tls;
#endif

    ConnectResult r;
    memset(&r, 0, sizeof r);
    r.s = job->s;
    r.gen = job->gen;
    r.fd = -1;

    char portstr[16];
    snprintf(portstr, sizeof portstr, "%d", port);

    struct addrinfo hints, *res = NULL, *rp;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    if (getaddrinfo(host, portstr, &hints, &res) != 0) {
        snprintf(r.err, sizeof r.err, "host not found");
        goto done;
    }

    int fd = -1;
    for (rp = res; rp; rp = rp->ai_next) {
        fd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (fd < 0) continue;
        int fl = fcntl(fd, F_GETFL, 0);
        fcntl(fd, F_SETFL, fl | O_NONBLOCK);
        if (connect(fd, rp->ai_addr, rp->ai_addrlen) == 0 || errno == EINPROGRESS)
            break;
        close(fd);
        fd = -1;
    }
    int saved_errno = errno;
    freeaddrinfo(res);
    if (fd < 0) {
        errno_string(saved_errno, r.err, sizeof r.err);
        goto done;
    }

    struct pollfd pfd = { .fd = fd, .events = POLLOUT, .revents = 0 };
    int rc = poll(&pfd, 1, 3000);
    int err = 0;
    socklen_t elen = sizeof err;
    if (rc <= 0) err = ETIMEDOUT;
    else if (pfd.revents & POLLOUT) getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &elen);
    else err = ECONNREFUSED;
    if (err) {
        close(fd);
        errno_string(err, r.err, sizeof r.err);
        goto done;
    }

#ifdef USE_OPENSSL
    SSL *ssl = NULL;
    if (tls) {
        if (!tls_ctx) {
            close(fd);
            snprintf(r.err, sizeof r.err, "TLS unavailable");
            goto done;
        }
        ssl = SSL_new(tls_ctx);
        if (!ssl || SSL_set_fd(ssl, fd) != 1 ||
            SSL_set_tlsext_host_name(ssl, host) != 1) {
            if (ssl) SSL_free(ssl);
            close(fd);
            snprintf(r.err, sizeof r.err, "TLS setup failed");
            goto done;
        }
        if (tls_verify)
            X509_VERIFY_PARAM_set1_host(SSL_get0_param(ssl), host, 0);
        if (tls_connect(ssl, fd) != 0) {
            char ebuf[256];
            unsigned long e = ERR_get_error();
            snprintf(r.err, sizeof r.err, "%s",
                     e ? ERR_error_string(e, ebuf) : "TLS handshake failed");
            SSL_free(ssl);
            close(fd);
            goto done;
        }
        r.ssl = ssl;
    }
#endif
    r.fd = fd;

done:
    free(job);
    for (;;) {
        ssize_t n = write(connect_pipe[1], &r, sizeof r);
        if (n == (ssize_t)sizeof r) break;
        if (n < 0 && errno == EINTR) continue;
        break; /* pipe is full or closed; nothing useful we can do here */
    }
    return NULL;
}

static void connect_server(Server *s)
{
    if (!s || s->connecting) return;
    s->connecting = 1;

    ConnectJob *job = xmalloc(sizeof *job);
    job->s = s;
    snprintf(job->host, sizeof job->host, "%s", s->host);
    job->port = s->port;
#ifdef USE_OPENSSL
    job->tls = s->tls;
#endif
    job->gen = s->connect_gen;

    pthread_t th;
    if (pthread_create(&th, NULL, connect_thread, job) != 0) {
        free(job);
        s->connecting = 0;
        connect_fail(s, "cannot start connection thread");
        return;
    }
    pthread_detach(th);
}

/* Pick up completed attempts and apply them to server state on this thread. */
static void handle_connect_results(void)
{
    ConnectResult r;
    while (read(connect_pipe[0], &r, sizeof r) == (ssize_t)sizeof r) {
        Server *s = r.s;
        if (!s || r.gen != s->connect_gen) {
#ifdef USE_OPENSSL
            if (r.ssl) SSL_free(r.ssl);
#endif
            if (r.fd >= 0) close(r.fd);
            continue;
        }
        s->connecting = 0;
        if (r.fd < 0) {
            connect_fail(s, r.err[0] ? r.err : "connection failed");
            continue;
        }
        s->fd = r.fd;
#ifdef USE_OPENSSL
        s->ssl = r.ssl;
#endif
        s->connected = 0;
        s->inlen = 0;
        s->cap_state = CAP_NONE;
        s->caps[0] = 0;
#ifdef USE_OPENSSL
        if (s->tls) appendf(serverwin(s), "* TLS connected to %s:%d", s->host, s->port);
        else
#endif
            appendf(serverwin(s), "* connected to %s:%d", s->host, s->port);
        sendf(s, "CAP LS 302");
        sendf(s, "NICK %s", s->nick);
        sendf(s, "USER %s 0 * :%s", s->user, s->real);
        if (s->sasl) s->cap_state = CAP_LS;
    }
}

/* Pace each server's startup JOINs to avoid flooding the connection. */
static void send_autojoin(Server *s)
{
    if (!s->connected || s->next_autocommand || !s->autojoin) return;

    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (now.tv_sec < s->next_autojoin.tv_sec ||
        (now.tv_sec == s->next_autojoin.tv_sec &&
         now.tv_nsec < s->next_autojoin.tv_nsec)) return;

    AutojoinChannel *channel = s->autojoin;
    s->autojoin = channel->next;
    sendf(s, "JOIN %s", channel->name);
    AutojoinChannel **pending = &s->pending_autojoin;
    while (*pending) pending = &(*pending)->next;
    channel->next = NULL;
    channel->due_at = now;
    channel->due_at.tv_sec += 30;
    *pending = channel;
    s->next_autojoin = now;
    s->next_autojoin.tv_sec += 2;
}

static void free_autojoin(AutojoinChannel **head)
{
    while (*head) {
        AutojoinChannel *channel = *head;
        *head = channel->next;
        free(channel->commands);
        free(channel);
    }
}

static void disconnect_server(Server *s)
{
    s->connect_gen++;
    s->connecting = 0;
    appendf(serverwin(s), "* disconnected from %s", s->host);
#ifdef USE_OPENSSL
    if (s->ssl) { SSL_shutdown(s->ssl); SSL_free(s->ssl); s->ssl = NULL; }
#endif
    close(s->fd);
    s->fd = -1;
    s->monitor = 0;
    for (Window *w = s->windows; w; w = w->next)
        w->query_offline = 0;
    s->connected = 0;
    dirty |= DRAW_TREE;
    s->next_autocommand = NULL;
    s->inlen = 0;
    s->cap_state = CAP_NONE;
    s->caps[0] = 0;
    s->retry_at = time(NULL) + RETRY;
    free_autojoin(&s->pending_autojoin);
    s->next_autojoin = (struct timespec){0};
}

/* ------------------------------------------------------------------ */
/* IRC protocol                                                        */

static char *base64_encode(const unsigned char *in, size_t len)
{
    static const char tbl[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t groups = size_add(len, 2) / 3;
    size_t cap = size_mul(groups, 4);
    char *out = xmalloc(size_add(cap, 1));
    size_t i = 0, j = 0;
    while (i + 2 < len) {
        unsigned v = (unsigned)in[i] << 16 | (unsigned)in[i + 1] << 8 | in[i + 2];
        out[j++] = tbl[(v >> 18) & 63];
        out[j++] = tbl[(v >> 12) & 63];
        out[j++] = tbl[(v >> 6) & 63];
        out[j++] = tbl[v & 63];
        i += 3;
    }
    if (i < len) {
        unsigned v = (unsigned)in[i] << 16;
        if (i + 1 < len) v |= (unsigned)in[i + 1] << 8;
        out[j++] = tbl[(v >> 18) & 63];
        out[j++] = tbl[(v >> 12) & 63];
        out[j++] = i + 1 < len ? tbl[(v >> 6) & 63] : '=';
        out[j++] = '=';
    }
    out[j] = 0;
    return out;
}

static void sasl_authenticate(Server *s)
{
    size_t ulen = strlen(s->sasl_user), plen = strlen(s->sasl_pass);
    size_t rawlen = size_add(size_add(ulen, plen), 2); /* NUL user NUL pass */
    unsigned char *raw = xmalloc(size_add(rawlen, 1));
    raw[0] = 0;
    memcpy(raw + 1, s->sasl_user, ulen);
    raw[1 + ulen] = 0;
    memcpy(raw + 2 + ulen, s->sasl_pass, plen);
    char *b64 = base64_encode(raw, rawlen);
    sendf(s, "AUTHENTICATE %s", b64);
    free(b64);
    free(raw);
}

static void prefix_nick(const char *prefix, char *out, size_t outsz)
{
    if (!outsz) return;
    if (!prefix) { out[0] = 0; return; }
    const char *p = prefix;
    while (*p && *p != '!' && *p != '@') p++;
    size_t n = (size_t)(p - prefix);
    if (n >= outsz) n = outsz - 1;
    memcpy(out, prefix, n);
    out[n] = 0;
}

/* Splits a raw IRC line in place. Returns the number of params. */
static int parse_irc(char *line, char **prefix, char **cmd, char **argv, int maxargv)
{
    char *p = line;
    *prefix = NULL;
    if (*p == ':') {
        *prefix = ++p;
        p = strchr(p, ' ');
        if (!p) return -1;
        *p++ = 0;
    }
    while (*p == ' ') p++;
    *cmd = p;
    p = strchr(p, ' ');
    if (!p) return 0;
    *p++ = 0;

    int n = 0;
    while (*p) {
        while (*p == ' ') p++;
        if (!*p) break;
        if (*p == ':') {
            if (n < maxargv) argv[n++] = p + 1;
            break;
        }
        if (n < maxargv) argv[n++] = p;
        p = strchr(p, ' ');
        if (!p) break;
        *p++ = 0;
    }
    return n;
}

static void mark_unread_message(Window *w)
{
    if (w->type == W_CHANNEL && !w->channel_color) {
        w->channel_color = chat_color(w->name);
        if (colored_nicks) dirty |= DRAW_TREE;
    }
    if (w != curwin && w->type != W_SERVER && w->unread < INT_MAX)
        w->unread++;
}

/* Returns 1 when the message was CTCP and has been dealt with. */
static int handle_ctcp(Server *s, const char *nick, char *text,
                       Window *w, int is_reply)
{
    size_t len = strlen(text);
    if (!*nick || len < 2 || text[0] != '\001') return 0;
    char *end = strrchr(text, '\001');
    if (!end || end == text) return 0;
    *end = 0;

    char *cmd = text + 1;
    char *argp = strchr(cmd, ' ');
    if (argp) {
        *argp++ = 0;
        while (*argp == ' ') argp++;
    }
    const char *arg = argp ? argp : "";

    if (is_reply) {
        append_nickf(w, "* ", nick, " ", "CTCP %s: %s", cmd, arg);
    } else if (strcasecmp(cmd, "ACTION") == 0) {
        mark_unread_message(w);
        append_nickf(w, "* ", nick, " ", "%s", arg);
    } else if (strcasecmp(cmd, "VERSION") == 0) {
        sendf(s, "NOTICE %s :\001VERSION irc9\001", nick);
    } else if (strcasecmp(cmd, "PING") == 0) {
        sendf(s, "NOTICE %s :\001PING %s\001", nick, arg);
    } else if (strcasecmp(cmd, "TIME") == 0) {
        char now[64];
        fmttime(now, sizeof now, "%Y-%m-%d %H:%M:%S");
        sendf(s, "NOTICE %s :\001TIME %s\001", nick, now);
    } else if (strcasecmp(cmd, "USERINFO") == 0) {
        sendf(s, "NOTICE %s :\001USERINFO %s\001", nick, g_real);
    } else {
        append_nickf(w, "* ", nick, " ", "CTCP %s", cmd);
    }
    return 1;
}

static void do_command(Window *window, char *line);
static void do_option_command(Window *w, char *command);

/* Copy one command into a mutable buffer for do_command. */
static void take_configured_command(const char **cursor, char line[MAXINPUT])
{
    const char *command = *cursor;
    const char *end = configured_command_end(command, cursor);
    if (*cursor)
        while (end > command && (end[-1] == ' ' || end[-1] == '\t')) end--;

    size_t len = (size_t)(end - command);
    memcpy(line, command, len);
    line[len] = 0;
}

static void run_autocommand(Server *s)
{
    char line[MAXINPUT];
    take_configured_command(&s->next_autocommand, line);
    if (s->next_autocommand) {
        clock_gettime(CLOCK_MONOTONIC, &s->autocommand_at);
        s->autocommand_at.tv_sec += 2;
    }

    if (is_fun_command(line))
        do_option_command(serverwin(s), line + 1);
    else if (*line == '/')
        do_command(serverwin(s), line);
    else
        sendf(s, "%s", line);
}

static int command_due(struct timespec now, struct timespec deadline)
{
    return now.tv_sec > deadline.tv_sec ||
           (now.tv_sec == deadline.tv_sec && now.tv_nsec >= deadline.tv_nsec);
}

static void run_pending_autocommands(Server *s)
{
    if (!s->next_autocommand) return;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (command_due(now, s->autocommand_at)) run_autocommand(s);
}

static void run_autojoin_command(AutojoinChannel **link, Window *w)
{
    AutojoinChannel *channel = *link;
    char line[MAXINPUT];
    take_configured_command(&channel->next_command, line);

    if (channel->next_command) {
        clock_gettime(CLOCK_MONOTONIC, &channel->due_at);
        channel->due_at.tv_sec += 2;
    } else {
        *link = channel->next;
        free(channel->commands);
        free(channel);
    }
    if (is_fun_command(line))
        do_option_command(w, line + 1);
    else
        do_command(w, line);
}

static void remove_pending_autojoin(AutojoinChannel **link)
{
    AutojoinChannel *channel = *link;
    *link = channel->next;
    free(channel->commands);
    free(channel);
    dirty |= DRAW_TREE;
}

static AutojoinChannel **find_pending_join(Server *s, const char *name)
{
    AutojoinChannel **link = &s->pending_autojoin;
    while (*link && ((*link)->joined || strcasecmp((*link)->name, name) != 0))
        link = &(*link)->next;
    return link;
}

static void confirm_autojoin(Window *w)
{
    AutojoinChannel **link = find_pending_join(w->srv, w->name);
    if (!*link) return;

    (*link)->joined = 1;
    dirty |= DRAW_TREE;
    if ((*link)->next_command)
        run_autojoin_command(link, w);
    else
        remove_pending_autojoin(link);
}

static void run_pending_autojoin_commands(Server *s)
{
    if (!s->pending_autojoin) return;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    for (AutojoinChannel **link = &s->pending_autojoin; *link; link = &(*link)->next) {
        AutojoinChannel *channel = *link;
        if (!command_due(now, channel->due_at)) continue;

        Window *w = channel->joined ? window_find(s, channel->name) : NULL;
        if (w) {
            run_autojoin_command(link, w);
        } else {
            remove_pending_autojoin(link);
        }
        return;
    }
}

static void apply_startup_sticky(Server *s)
{
    if (!s->startup_sticky || !s->connected || s->next_autocommand ||
        s->autojoin || s->pending_autojoin)
        return;

    char *save;
    for (char *name = strtok_r(s->startup_sticky, ", \t", &save); name;
         name = strtok_r(NULL, ", \t", &save)) {
        Window *w = window_find(s, name);
        if (w && w->type != W_SERVER) {
            w->sticky = 1;
            dirty |= DRAW_TREE;
        }
    }
    free(s->startup_sticky);
    s->startup_sticky = NULL;
}

static void handle_line(Server *s, char *line)
{
    char *prefix, *cmd;
    char *arg[16];
    int narg = parse_irc(line, &prefix, &cmd, arg, 16);
    if (narg < 0 || !*cmd) return;

    char nick[NICKLEN];
    prefix_nick(prefix, nick, sizeof nick);
    const char *hostmask = (prefix && *prefix) ? prefix : NULL;
    Window *sw = serverwin(s);

    if (strcasecmp(cmd, "PING") == 0) {
        sendf(s, "PONG :%s", narg > 0 ? arg[0] : "");
        return;
    }

    if (strcasecmp(cmd, "CAP") == 0 && narg >= 3) {
        if (strcasecmp(arg[1], "LS") == 0) {
            /* <me> LS [ * ] :<caps>; keep collecting until the final line. */
            int more = narg >= 4 && strcmp(arg[2], "*") == 0;
            const char *part = more ? arg[3] : arg[2];
            size_t used = strlen(s->caps);
            size_t room = used < sizeof s->caps ? sizeof s->caps - used - 1 : 0;
            if (part && room) strncat(s->caps, part, room - 1);
            if (more) return;

            if (s->sasl && strstr(s->caps, "sasl")) {
                sendf(s, "CAP REQ :sasl");
                s->cap_state = CAP_REQ;
            } else {
                sendf(s, "CAP END");
                s->cap_state = CAP_NONE;
            }
            s->caps[0] = 0;
        } else if (strcasecmp(arg[1], "ACK") == 0 && strstr(arg[2], "sasl")) {
            sendf(s, "AUTHENTICATE PLAIN");
            s->cap_state = CAP_AUTH;
        } else if (strcasecmp(arg[1], "NAK") == 0 && strstr(arg[2], "sasl")) {
            appendf(sw, "* server does not support SASL");
            sendf(s, "CAP END");
            s->cap_state = CAP_NONE;
        }
        return;
    }

    if (strcasecmp(cmd, "AUTHENTICATE") == 0) {
        if (s->cap_state == CAP_AUTH && narg > 0 && strcmp(arg[0], "+") == 0)
            sasl_authenticate(s);
        return;
    }

    if (strcmp(cmd, "903") == 0) {
        appendf(sw, "* SASL authentication successful");
        sendf(s, "CAP END");
        s->cap_state = CAP_NONE;
        return;
    }
    if (strcmp(cmd, "902") == 0 || strcmp(cmd, "904") == 0 ||
        strcmp(cmd, "905") == 0 || strcmp(cmd, "906") == 0 ||
        strcmp(cmd, "907") == 0) {
        if (narg > 0) appendf(sw, "* SASL authentication failed: %s", arg[narg - 1]);
        else appendf(sw, "* SASL authentication failed");
        sendf(s, "CAP END");
        s->cap_state = CAP_NONE;
        return;
    }

    if (strcasecmp(cmd, "PRIVMSG") == 0 || strcasecmp(cmd, "NOTICE") == 0) {
        int notice = (strcasecmp(cmd, "NOTICE") == 0);
        const char *text = narg > 1 ? arg[1] : "";
        if (narg < 1) return;
        for (BlacklistedNick *entry = s->blacklist; entry; entry = entry->next)
            if (strcasecmp(entry->nick, nick) == 0) return;
        Window *w;
        if (is_channel(arg[0]))
            w = window_get(s, arg[0], W_CHANNEL);
        else if (*nick && hostmask && !strchr(hostmask, '!') && !strchr(hostmask, '@'))
            w = sw;
        else if (*nick)
            w = window_get(s, nick, W_QUERY);
        else
            w = sw;
        if (w->type == W_QUERY) w->query_offline = 0;
        if (w->type == W_QUERY && hostmask && strchr(hostmask, '!'))
            snprintf(w->hostmask, sizeof w->hostmask, "%s", hostmask);
        if (narg > 1 && w->type != W_SERVER)
            activate_nick(s, nick);
        if (narg > 1 && handle_ctcp(s, nick, arg[1], w, notice)) return;
        mark_unread_message(w);
        if (notice) append_nickf(w, "-", *nick ? nick : "server", "- ", "%s", text);
        else append_nickf(w, "<", *nick ? nick : "server", "> ", "%s", text);
        return;
    }

    if (strcasecmp(cmd, "JOIN") == 0) {
        if (narg < 1) return;
        Window *w = window_get(s, arg[0], W_CHANNEL);
        member_add(w, nick);
        if (!silent) append_nickf(w, "* ", hostmask ? hostmask : "someone", " ", "joined %s", arg[0]);
        if (strcasecmp(nick, s->nick) == 0) confirm_autojoin(w);
        return;
    }

    if (strcasecmp(cmd, "PART") == 0) {
        if (narg < 1) return;
        char why[MAXLINE];
        if (narg > 1) snprintf(why, sizeof why, " (%s)", arg[1]); else why[0] = 0;
        Window *w;
        if (strcasecmp(nick, s->nick) == 0) {
            window_close(s, window_find(s, arg[0]));
            w = sw;
        } else {
            w = window_get(s, arg[0], W_CHANNEL);
            member_remove(w, nick);
        }
        if (!silent) append_nickf(w, "* ", hostmask ? hostmask : "someone", " ", "left %s%s", arg[0], why);
        return;
    }

    if (strcasecmp(cmd, "QUIT") == 0) {
        char why[MAXLINE];
        if (narg > 0) snprintf(why, sizeof why, " (%s)", arg[0]); else why[0] = 0;
        int shown = 0;
        for (Window *w = s->windows; w; w = w->next)
            if (w->type == W_CHANNEL && member_find(w, nick)) {
                if (!silent) append_nickf(w, "* ", hostmask ? hostmask : nick, " ", "quit%s", why);
                member_remove(w, nick);
                shown = 1;
            }
        Window *query = window_find(s, nick);
        if (query && query->type == W_QUERY) {
            if (!query->query_offline)
                appendf(query, "* %s went offline%s", nick, why);
            query->query_offline = 1;
            shown = 1;
        }
        if (!shown) appendf(sw, "* %s quit%s", hostmask ? hostmask : nick, why);
        return;
    }

    if (strcasecmp(cmd, "NICK") == 0) {
        if (narg < 1) return;
        int in_channel = 0;
        Window *renamed = NULL;
        for (Window **link = &s->windows; *link; ) {
            Window *w = *link;
            if (w->type == W_CHANNEL && member_find(w, nick)) {
                member_rename(w, nick, arg[0]);
                if (!silent) append_nickf(w, "* ", nick, " ", "is now known as %s", arg[0]);
                in_channel = 1;
            } else if (w->type == W_QUERY && strcasecmp(w->name, nick) == 0) {
                monitor_query(w, '-');
                snprintf(w->name, sizeof w->name, "%s", arg[0]);
                w->query_offline = 0;
                monitor_query(w, '+');
                *link = w->next;
                w->next = renamed;
                renamed = w;
                continue;
            }
            link = &w->next;
        }
        while (renamed) {
            Window *w = renamed;
            renamed = w->next;
            window_insert(s, w);
        }
        rename_active_nick(s, nick, arg[0]);
        if (strcasecmp(nick, s->nick) == 0)
            snprintf(s->nick, sizeof s->nick, "%s", arg[0]);
        if (!silent && !in_channel) appendf(sw, "* %s is now known as %s", nick, arg[0]);
        dirty |= DRAW_CONTENT;
        return;
    }

    if (strcasecmp(cmd, "KICK") == 0 && narg >= 2) {
        Window *w = window_get(s, arg[0], W_CHANNEL);
        char why[MAXLINE];
        if (narg > 2) snprintf(why, sizeof why, " (%s)", arg[2]); else why[0] = 0;
        append_nickf(w, "* ", arg[1], " ", "was kicked from %s by %s%s",
                arg[0], *nick ? nick : "server", why);
        member_remove(w, arg[1]);
        return;
    }

    if (strcasecmp(cmd, "MODE") == 0 && narg >= 2) {
        Window *w = window_find(s, arg[0]);
        if (!w) w = is_channel(arg[0]) ? window_get(s, arg[0], W_CHANNEL) : sw;
        if (w->type == W_CHANNEL) member_modes(w, arg[1], arg + 2, narg - 2);
        else if (strcasecmp(arg[0], s->nick) == 0)
            snprintf(s->umode, sizeof s->umode, "%s", arg[1]);
        if (!silent) {
            char params[MAXLINE] = "";
            for (int i = 1; i < narg; i++) {
                if (i > 1) strncat(params, " ", sizeof params - strlen(params) - 1);
                strncat(params, arg[i], sizeof params - strlen(params) - 1);
            }
            append_nickf(w, "* ", *nick ? nick : "server", " ", "sets mode %s on %s",
                         params, arg[0]);
        }
        dirty |= DRAW_CONTENT;
        return;
    }

    if (strcasecmp(cmd, "TOPIC") == 0 && narg >= 2) {
        Window *w = window_get(s, arg[0], W_CHANNEL);
        set_channel_topic(w, arg[1]);
        append_nickf(w, "* ", *nick ? nick : "server", " ", "changed topic of %s: %s",
                arg[0], arg[1]);
        return;
    }

    if (strcasecmp(cmd, "INVITE") == 0 && narg >= 2) {
        appendf(sw, "* %s invited you to %s", *nick ? nick : "server", arg[1]);
        return;
    }

    if (strcasecmp(cmd, "PONG") == 0) {
        appendf(sw, "* pong from %s", *nick ? nick : "server");
        return;
    }

    if (strcmp(cmd, "005") == 0) {
        for (int i = 1; i < narg; i++) {
            if (!s->monitor && (strcmp(arg[i], "MONITOR") == 0 ||
                                strncmp(arg[i], "MONITOR=", 8) == 0)) {
                s->monitor = 1;
                for (Window *w = s->windows; w; w = w->next)
                    monitor_query(w, '+');
            } else if (strncmp(arg[i], "PREFIX=(", 8) == 0) {
                const char *modes = arg[i] + 8;
                const char *end = strchr(modes, ')');
                if (end && (size_t)(end - modes) == strlen(end + 1) &&
                    (size_t)(end - modes) < sizeof s->prefix_modes) {
                    size_t len = (size_t)(end - modes);
                    memcpy(s->prefix_modes, modes, len);
                    s->prefix_modes[len] = 0;
                    strcpy(s->prefix_symbols, end + 1);
                }
            } else if (strncmp(arg[i], "CHANMODES=", 10) == 0 &&
                       strlen(arg[i] + 10) < sizeof s->chanmodes) {
                strcpy(s->chanmodes, arg[i] + 10);
            }
        }
    }

    if ((strcmp(cmd, "730") == 0 || strcmp(cmd, "731") == 0) && narg >= 2) {
        int offline = strcmp(cmd, "731") == 0;
        char *save = NULL;
        for (char *target = strtok_r(arg[1], ",", &save); target;
             target = strtok_r(NULL, ",", &save)) {
            char *host = strchr(target, '!');
            if (host) *host = 0;
            Window *w = window_find(s, target);
            if (!w || w->type != W_QUERY) continue;
            if (offline && !w->query_offline)
                appendf(w, "* %s is offline", w->name);
            w->query_offline = offline;
        }
        return;
    }

    if (strcmp(cmd, "353") == 0) {
        /* 353 <me> <symbol> <channel> :<names> */
        if (narg < 4) return;
        Window *w = window_get(s, arg[2], W_CHANNEL);
        char *p = arg[3];
        while (*p) {
            while (*p == ' ') p++;
            if (!*p) break;
            char *e = strchr(p, ' ');
            size_t len = e ? (size_t)(e - p) : strlen(p);
            uint32_t status = 0;
            while (len) {
                const char *prefix = strchr(s->prefix_symbols, *p);
                if (!prefix) break;
                status |= UINT32_C(1) << (prefix - s->prefix_symbols);
                p++;
                len--;
            }
            if (len) {
                char tmp[NICKLEN];
                size_t cp = len < sizeof tmp - 1 ? len : sizeof tmp - 1;
                memcpy(tmp, p, cp);
                tmp[cp] = 0;
                member_add(w, tmp)->status = status;
            }
            p = e ? e + 1 : p + len;
        }
        return;
    }

    if (strcmp(cmd, "366") == 0) {
        /* End of /NAMES: show the complete nicklist for the channel. */
        if (narg >= 2) {
            Window *w = window_find(s, arg[1]);
            if (!w) w = window_get(s, arg[1], W_CHANNEL);
            if (w->type == W_CHANNEL) {
                show_names(w);
                if (!silent && w->syncing) {
                    struct timespec now;
                    clock_gettime(CLOCK_MONOTONIC, &now);
                    double dt = (now.tv_sec - w->join_ts.tv_sec) +
                                (now.tv_nsec - w->join_ts.tv_nsec) / 1e9;
                    appendf(w, "* synced %s in %.2fs", w->name, dt);
                } else if (!silent) {
                    appendf(w, "* synced %s", w->name);
                }
                w->syncing = 0;
            }
        }
        return;
    }

    /* WHOIS replies go back to the window where /whois was issued. */
    /* Numeric replies start with our own nick: <me> <nick> ... */
    if (strcmp(cmd, "311") == 0 && narg >= 6) {
        appendf(reply_window(s), "* %s is %s@%s (%s)",
                arg[1], arg[2], arg[3], arg[5]);
        return;
    }
    if (strcmp(cmd, "301") == 0 && narg >= 3) {
        appendf(reply_window(s), "* %s is away: %s", arg[1], arg[2]);
        return;
    }
    if (strcmp(cmd, "312") == 0 && narg >= 4) {
        appendf(reply_window(s), "* %s is on server %s (%s)",
                arg[1], arg[2], arg[3]);
        return;
    }
    if (strcmp(cmd, "317") == 0 && narg >= 3) {
        appendf(reply_window(s), "* %s idle %ss", arg[1], arg[2]);
        return;
    }
    if (strcmp(cmd, "319") == 0 && narg >= 3) {
        appendf(reply_window(s), "* %s is on: %s", arg[1], arg[2]);
        return;
    }
    if (strcmp(cmd, "318") == 0) {
        if (narg >= 2)
            appendf(reply_window(s), "* end of whois for %s", arg[1]);
        s->reply_win = NULL;
        return;
    }
    if (strcmp(cmd, "401") == 0) {
        if (narg >= 3) {
            Window *w = window_find(s, arg[1]);
            if (w && w->type == W_QUERY)
                appendf(w, "* %s is offline or unavailable: %s", arg[1], arg[2]);
            if (!w || w->type != W_QUERY || (s->reply_win && s->reply_win != w))
                appendf(reply_window(s), "* %s: %s", arg[1], arg[2]);
        }
        s->reply_win = NULL;
        return;
    }

    /* Replies for /topic, /who, /list and the informational commands. */
    if (strcmp(cmd, "331") == 0 && narg >= 2) {
        set_channel_topic(window_find(s, arg[1]), "");
        appendf(reply_window(s), "* no topic for %s", arg[1]);
        return;
    }
    if (strcmp(cmd, "332") == 0 && narg >= 3) {
        set_channel_topic(window_find(s, arg[1]), arg[2]);
        appendf(reply_window(s), "* topic for %s: %s", arg[1], arg[2]);
        return;
    }
    if (strcmp(cmd, "333") == 0 && narg >= 4) {
        appendf(reply_window(s), "* topic for %s set by %s", arg[1], arg[2]);
        return;
    }
    if (strcmp(cmd, "352") == 0 && narg >= 8) {
        appendf(reply_window(s), "* %s is %s@%s on %s (%s)",
                arg[5], arg[2], arg[3], arg[1], arg[7]);
        return;
    }
    if (strcmp(cmd, "315") == 0) {
        if (narg >= 2) appendf(reply_window(s), "* end of who list: %s", arg[1]);
        s->reply_win = NULL;
        return;
    }
    if (strcmp(cmd, "322") == 0 && narg >= 4) {
        appendf(reply_window(s), "* %s (%s users): %s", arg[1], arg[2], arg[3]);
        return;
    }
    if (strcmp(cmd, "323") == 0) {
        appendf(reply_window(s), "* end of channel list");
        s->reply_win = NULL;
        return;
    }
    if (strcmp(cmd, "371") == 0 || strcmp(cmd, "372") == 0 ||
        strcmp(cmd, "257") == 0 || strcmp(cmd, "258") == 0 ||
        strcmp(cmd, "259") == 0 || strcmp(cmd, "212") == 0) {
        if (narg > 0) appendf(reply_window(s), "%s", arg[narg - 1]);
        return;
    }
    if (strcmp(cmd, "375") == 0) return; /* MOTD start */
    if (strcmp(cmd, "376") == 0 || strcmp(cmd, "369") == 0 ||
        strcmp(cmd, "219") == 0 || strcmp(cmd, "255") == 0) {
        s->reply_win = NULL;
        return;
    }
    if (strcmp(cmd, "251") == 0) {
        /* The counts are part of the trailing text for RPL_LUSERCLIENT. */
        if (narg > 0) appendf(reply_window(s), "%s", arg[narg - 1]);
        return;
    }
    if (strcmp(cmd, "252") == 0 || strcmp(cmd, "253") == 0 ||
        strcmp(cmd, "254") == 0) {
        /* RPL_LUSEROP/UNKNOWN/CHANNELS: <nick> <count> :<description>. */
        if (narg >= 3)
            appendf(reply_window(s), "%s %s", arg[narg - 2], arg[narg - 1]);
        else if (narg > 0) appendf(reply_window(s), "%s", arg[narg - 1]);
        return;
    }
    if (strcmp(cmd, "391") == 0 && narg >= 3) {
        appendf(reply_window(s), "* time at %s: %s", arg[1], arg[2]);
        return;
    }
    if (strcmp(cmd, "351") == 0 && narg >= 2) {
        appendf(reply_window(s), "* server version: %s", arg[narg - 1]);
        return;
    }
    if (strcmp(cmd, "341") == 0 && narg >= 4) {
        appendf(reply_window(s), "* invited %s to %s", arg[1], arg[2]);
        return;
    }
    if (strcmp(cmd, "221") == 0 && narg >= 2) {
        snprintf(s->umode, sizeof s->umode, "%s", arg[1]);
        if (curwin && curwin->srv == s) dirty |= DRAW_STATUS;
        return;
    }
    if (strcmp(cmd, "305") == 0 || strcmp(cmd, "306") == 0) {
        if (narg > 0) appendf(sw, "* %s", arg[narg - 1]);
        return;
    }
    if (narg >= 2 && (strcmp(cmd, "403") == 0 || strcmp(cmd, "405") == 0 ||
        strcmp(cmd, "471") == 0 || strcmp(cmd, "473") == 0 ||
        strcmp(cmd, "474") == 0 || strcmp(cmd, "475") == 0 ||
        strcmp(cmd, "476") == 0 || strcmp(cmd, "477") == 0)) {
        AutojoinChannel **link = find_pending_join(s, arg[1]);
        if (*link) remove_pending_autojoin(link);
    }
    if (strcmp(cmd, "461") == 0 || strcmp(cmd, "403") == 0 ||
        strcmp(cmd, "404") == 0 || strcmp(cmd, "405") == 0 ||
        strcmp(cmd, "482") == 0 ||
        strcmp(cmd, "471") == 0 || strcmp(cmd, "473") == 0 ||
        strcmp(cmd, "474") == 0 || strcmp(cmd, "475") == 0) {
        if (narg > 0) appendf(reply_window(s), "* error: %s", arg[narg - 1]);
        return;
    }

    if (strcmp(cmd, "001") == 0) {
        int first_welcome = !s->connected;
        s->connected = 1;
        dirty |= DRAW_TREE;
        appendf(sw, "%s", narg > 0 ? arg[narg - 1] : cmd);
        if (first_welcome && s->autocommand) {
            s->next_autocommand = s->autocommand;
            run_autocommand(s);
        }
        return;
    }

    if (strcmp(cmd, "433") == 0) {
        appendf(sw, "* nickname %s is in use, trying another", s->nick);
        size_t len = strlen(s->nick);
        if (len + 1 < sizeof s->nick) {
            s->nick[len] = '_';
            s->nick[len + 1] = 0;
            if (curwin && curwin->srv == s) dirty |= DRAW_STATUS;
            sendf(s, "NICK %s", s->nick);
        }
        return;
    }

    if (strcasecmp(cmd, "ERROR") == 0) {
        appendf(sw, "* %s", narg > 0 ? arg[0] : "error from server");
        return;
    }

    /* Everything else (welcome numerics, MOTD, unknown commands). */
    if (narg > 0) appendf(sw, "%s", arg[narg - 1]);
    else appendf(sw, "%s", cmd);
}

static void read_server(Server *s)
{
    char buf[INBUF];
    for (;;) {
        ssize_t n = net_read(s, buf, sizeof buf);
        if (n > 0) {
            for (ssize_t i = 0; i < n; i++) {
                char c = buf[i];
                if (c == '\n') {
                    while (s->inlen && s->inbuf[s->inlen - 1] == '\r') s->inlen--;
                    s->inbuf[s->inlen] = 0;
                    if (s->inlen) handle_line(s, s->inbuf);
                    s->inlen = 0;
                    if (s->fd < 0 || quit_flag) return;
                } else if (s->inlen < sizeof s->inbuf - 1) {
                    s->inbuf[s->inlen++] = c;
                } else {
                    s->inlen = 0; /* give up on an absurdly long line */
                }
            }
            continue;
        }
#ifdef USE_OPENSSL
        if (s->ssl) {
            int err = SSL_get_error(s->ssl, (int)n);
            if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) return;
        }
#endif
        if (n == 0) { disconnect_server(s); return; }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return;
        disconnect_server(s);
        return;
    }
}

/* ------------------------------------------------------------------ */
/* input line and commands                                             */

/* A colon prefix always introduces a command, never a chat message. */
static int is_option_command(const char *line)
{
    return *line == ':';
}

static int known_option_command(const char *name)
{
    static const char *const names[] = {
        "help", "version", "colored", "nocolored", "silent", "nosilent",
        "history", "nohistory", "color", "nocolor", "scrollback", "noscrollback", "jump", "fun"
    };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (strcmp(names[i], name) == 0) return 1;
    return 0;
}

static void history_add(const char *s)
{
    if (*s != '/' && !is_option_command(s)) return;
    if (hist_n == MAXHIST) {
        for (int i = 1; i < MAXHIST; i++)
            memcpy(history[i - 1], history[i], sizeof history[i]);
        hist_n--;
    }
    snprintf(history[hist_n++], MAXINPUT, "%s", s);
    hist_cur = -1;
}

static int ensure_user_dir(const char *path)
{
    if (mkdir(path, 0700) == 0) return 0;
    if (errno == EEXIST) {
        struct stat st;
        if (stat(path, &st) == 0) {
            if (S_ISDIR(st.st_mode)) return 0;
            errno = ENOTDIR;
        }
    }
    fprintf(stderr, "irc9: cannot create %s: %s\n", path, strerror(errno));
    return -1;
}

static void init_conversation_cache(void)
{
    const char *home = getenv("HOME");
    char lock_path[PATH_MAX];
    if (!home || !*home ||
        snprintf(cache_dir, sizeof cache_dir, "%s/.irc9/cache", home) >= (int)sizeof cache_dir ||
        snprintf(lock_path, sizeof lock_path, "%s/.lock", cache_dir) >= (int)sizeof lock_path) {
        fprintf(stderr, "irc9: cannot locate ~/.irc9/cache\n");
        return;
    }
    if (ensure_user_dir(cache_dir) < 0) return;
    cache_lock = open(lock_path, O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
    if (cache_lock < 0) {
        fprintf(stderr, "irc9: cannot open %s: %s\n", lock_path, strerror(errno));
        return;
    }
    cache_lines = xalloc_array(log_limit, sizeof *cache_lines);
}

static void create_user_dirs(void)
{
    const char *home = getenv("HOME");
    char dir[PATH_MAX], scripts[PATH_MAX];
    if (!home || !*home) return;
    if (snprintf(dir, sizeof dir, "%s/.irc9", home) >= (int)sizeof dir) {
        fprintf(stderr, "irc9: cannot locate ~/.irc9\n");
        return;
    }
    if (ensure_user_dir(dir) < 0) return;
    if (snprintf(scripts, sizeof scripts, "%s/scripts", dir) >= (int)sizeof scripts) {
        fprintf(stderr, "irc9: cannot locate ~/.irc9/scripts\n");
        return;
    }
    ensure_user_dir(scripts);
}

static int user_file_path(char *path, size_t size, const char *name,
                          const char *legacy_name)
{
    const char *home = getenv("HOME");
    char dir[PATH_MAX], legacy[PATH_MAX];
    if (!home || !*home ||
        snprintf(dir, sizeof dir, "%s/.irc9", home) >= (int)sizeof dir ||
        snprintf(path, size, "%s/%s", dir, name) >= (int)size ||
        snprintf(legacy, sizeof legacy, "%s/%s", home, legacy_name) >= (int)sizeof legacy) {
        fprintf(stderr, "irc9: cannot locate ~/.irc9/%s\n", name);
        return -1;
    }

    if (ensure_user_dir(dir) < 0) return -1;

    /* Publish the new name without replacing an existing file. */
    if (link(legacy, path) == 0) {
        if (unlink(legacy) < 0 && errno != ENOENT)
            fprintf(stderr, "irc9: cannot remove %s: %s\n", legacy, strerror(errno));
    } else if (errno != EEXIST && errno != ENOENT) {
        fprintf(stderr, "irc9: cannot move %s to %s: %s\n",
                legacy, path, strerror(errno));
        return -1;
    }
    return 0;
}

static void history_load(void)
{
    static int loaded;
    if (loaded) return;

    if (user_file_path(history_path, sizeof history_path, "history", ".irc9_history") < 0) {
        history_path[0] = 0;
        return;
    }

    loaded = 1;
    FILE *file = fopen(history_path, "r");
    if (!file) {
        if (errno != ENOENT)
            fprintf(stderr, "irc9: cannot read %s: %s\n", history_path, strerror(errno));
        return;
    }

    char *line = NULL;
    size_t capacity = 0;
    ssize_t length;
    while ((length = getline(&line, &capacity, file)) >= 0) {
        if (length && line[length - 1] == '\n') line[--length] = 0;
        if (length < MAXINPUT && !memchr(line, 0, (size_t)length)) history_add(line);
    }
    if (!feof(file))
        fprintf(stderr, "irc9: cannot read %s: %s\n", history_path, strerror(errno));
    free(line);
    fclose(file);
}

static void history_record(const char *line)
{
    if (hist_n && strcmp(history[hist_n - 1], line) == 0) return;
    history_add(line);
    if (!*history_path) return;

    int fd = open(history_path, O_WRONLY | O_CREAT | O_APPEND, 0600);
    int error = 0;
    if (fd < 0) {
        error = errno;
    } else {
        char entry[MAXINPUT + 1];
        int length = snprintf(entry, sizeof entry, "%s\n", line);
        ssize_t written;
        do {
            written = write(fd, entry, (size_t)length);
        } while (written < 0 && errno == EINTR);
        if (written != length) error = written < 0 ? errno : EIO;
        if (close(fd) < 0 && !error) error = errno;
    }
    if (error && curwin)
        appendf(curwin, "* cannot write %s: %s", history_path, strerror(error));
}

static void history_browse(int dir)
{
    if (!history_enabled || (dir > 0 && hist_cur < 0)) return;
    if (hist_n == 0) return;
    if (hist_cur < 0) {
        /* dir < 0: start at the most recent entry. */
        hist_cur = hist_n - 1;
    } else {
        hist_cur += dir;
        if (hist_cur < 0) hist_cur = 0;
        if (hist_cur >= hist_n) hist_cur = -1;
    }
    if (hist_cur < 0) input[0] = 0;
    else snprintf(input, MAXINPUT, "%s", history[hist_cur]);
    input_len = input_pos = (int)strlen(input);
}

static const char *const command_names[] = {
    "admin", "away", "ban", "clear", "close", "ctcp", "deop", "devoice",
#ifdef WITH_FUN
    "fun",
#endif
    "help", "info", "invite", "join", "kick", "links", "list", "lusers",
    "me", "mode", "motd", "msg", "n", "names", "nick", "notice", "op",
    "leave", "part", "ping", "query", "quit", "raw", "reconnect", "stats", "time",
    "topic", "unban", "version", "voice", "wc", "who", "whois"
};

/* Most recently tab-completed nick goes first (MRU). */
static void remember_nick(const char *nick)
{
    for (int i = 0; i < nrecent; i++) {
        if (strcasecmp(recent_nicks[i], nick) == 0) {
            char tmp[NICKLEN];
            snprintf(tmp, sizeof tmp, "%s", recent_nicks[i]);
            memmove(recent_nicks + 1, recent_nicks,
                    (size_t)i * sizeof *recent_nicks);
            snprintf(recent_nicks[0], NICKLEN, "%s", tmp);
            return;
        }
    }
    if (nrecent < MAXRECENT) nrecent++;
    memmove(recent_nicks + 1, recent_nicks,
            (size_t)(MAXRECENT - 1) * sizeof *recent_nicks);
    snprintf(recent_nicks[0], NICKLEN, "%s", nick);
}

/* Matching nicks from the current window, recently completed ones first. */
static int nick_candidates(char out[][NICKLEN], int cap, const char *prefix)
{
    int n = 0;
    size_t plen = strlen(prefix);
    if (!curwin) return 0;

    if (curwin->type == W_QUERY) {
        if (strncasecmp(curwin->name, prefix, plen) == 0 && n < cap)
            snprintf(out[n++], NICKLEN, "%.*s", NICKLEN - 1, curwin->name);
        return n;
    }
    if (curwin->type != W_CHANNEL) return 0;

    for (int i = 0; i < nrecent && n < cap; i++) {
        if (strncasecmp(recent_nicks[i], prefix, plen) == 0 &&
            member_find(curwin, recent_nicks[i]))
            snprintf(out[n++], NICKLEN, "%.*s", NICKLEN - 1, recent_nicks[i]);
    }
    for (Member *m = curwin->members; m && n < cap; m = m->next) {
        if (strncasecmp(m->nick, prefix, plen) != 0) continue;
        int dup = 0;
        for (int j = 0; j < n; j++)
            if (strcasecmp(out[j], m->nick) == 0) { dup = 1; break; }
        if (!dup) snprintf(out[n++], NICKLEN, "%s", m->nick);
    }
    return n;
}

/* Start or advance the cycle when a tab was pressed for the same word. */
static int completion_slot(const char *word, int *restart)
{
    if (comp_active && strcmp(word, comp_last) == 0) {
        *restart = 0;
        return comp_index;
    }
    snprintf(comp_prefix, sizeof comp_prefix, "%s", word);
    *restart = 1;
    return 0;
}

static void replace_completion(int start, int tail_at, const char *chosen,
                               const char *sep)
{
    char buf[MAXINPUT];
    snprintf(buf, sizeof buf, "%.*s%s%s%s", start, input, chosen, sep,
             input + tail_at);
    snprintf(input, sizeof input, "%s", buf);
    input_len = input_pos = (int)strlen(input);
    comp_start = start;
    comp_end = start + (int)strlen(chosen) + (int)strlen(sep);
    input_dirty = 1;
}

/* Complete the command word after '/'; repeated tabs cycle the matches. */
static void complete_command(const char *word, int start, int tail_at)
{
    int restart;
    int slot = completion_slot(word, &restart);
    (void)restart;

    size_t ncmd = sizeof command_names / sizeof *command_names;
    size_t plen = strlen(comp_prefix);
    int count = 0;
    for (size_t i = 0; i < ncmd; i++)
        if (strncmp(command_names[i], comp_prefix, plen) == 0) count++;
    if (count == 0) { comp_active = 0; return; }

    int want = slot % count;
    const char *chosen = NULL;
    int seen = 0;
    for (size_t i = 0; i < ncmd; i++) {
        if (strncmp(command_names[i], comp_prefix, plen) == 0) {
            if (seen++ == want) { chosen = command_names[i]; break; }
        }
    }
    if (!chosen) { comp_active = 0; return; }

    comp_index = (want + 1) % count;
    snprintf(comp_last, sizeof comp_last, "%s", chosen);
    comp_active = 1;
    replace_completion(start, tail_at, chosen, " ");
}

/* Complete the word at the cursor against nicks in the current window. */
static void complete_nick(const char *word, int start, int tail_at)
{
    int restart;
    int slot = completion_slot(word, &restart);
    if (restart) comp_count = nick_candidates(comp_cands, MAXCAND, comp_prefix);
    if (comp_count == 0) { comp_active = 0; return; }

    int want = slot % comp_count;
    const char *chosen = comp_cands[want];
    comp_index = (want + 1) % comp_count;
    snprintf(comp_last, sizeof comp_last, "%s", chosen);
    comp_active = 1;
    remember_nick(chosen);
    replace_completion(start, tail_at, chosen, start == 0 ? ": " : " ");
}

static void complete_input(void)
{
    if (input_len < 1) return;
    int pos = input_pos > input_len ? input_len : input_pos;
    int start = pos;
    while (start > 0 && input[start - 1] != ' ') start--;
    if (input[0] == '/' && start <= 1) start = 1; /* skip the slash for commands */

    char word[MAXINPUT];
    snprintf(word, sizeof word, "%.*s", pos - start, input + start);

    /* After a completion the cursor sits past its separator: keep cycling. */
    if (!*word && comp_active) {
        snprintf(word, sizeof word, "%s", comp_last);
        start = comp_start;
        pos = comp_end;
    }

    if (input[0] == '/' && start <= 1) complete_command(word, start, pos);
    else complete_nick(word, start, pos);
}

static char *next_word(char **p)
{
    char *s = *p;
    while (*s == ' ' || *s == '\t') s++;
    if (!*s) { *p = s; return NULL; }
    char *e = s;
    while (*e && *e != ' ' && *e != '\t') e++;
    if (*e) *e++ = 0;
    *p = e;
    return s;
}

static Window *input_target(Window *window)
{
    if (!window || window->type == W_SERVER) return NULL;
    return window;
}

static void send_message(Window *target, const char *text)
{
    sendf(target->srv, "PRIVMSG %s :%s", target->name, text);
    append_nickf(target, "<", target->srv->nick, "> ", "%s", text);
}

#ifdef WITH_FUN
static const char *scripts_dir;

static int fun_runtime_error(VM *vm)
{
    vm->exit_code = 1;
    return 0;
}

static void fun_output(Window *window, const Value *value)
{
    Value message;
    if (map_get_copy(value, "irc9_say", &message)) {
        Window *target = input_target(window);
        if (message.type != VAL_STRING || !*message.s ||
            strpbrk(message.s, "\r\n") ||
            (target && strlen(message.s) + strlen(target->name) + 12 > MAXLINE)) {
            appendf(window, "* :fun: invalid irc9_say message");
        } else if (!target) {
            appendf(window, "* :fun: no message target in this window");
        } else {
            send_message(target, message.s);
        }
        free_value(message);
        return;
    }

    char *text = value_to_string_alloc(value);
    if (text) {
        char *colored = expand_fun_colors(text);
        for (char *p = colored; *p; p++)
            if (((unsigned char)*p < ' ' && *p != '\003' && *p != '\002' && *p != '\004' &&
                 *p != '\x1f' && *p != '\x0f' && *p != '\x16' && *p != '\x1d') ||
                *p == 127)
                *p = ' ';
        win_append_raw(window, colored, 1, 0);
        free(colored);
        free(text);
    }
}

/* Serialize channel nicknames with the same status suffix as /names.
 * When colored is non-zero, prefix each nick with a mIRC color code so the
 * Fun script can preserve the channel-tree colors in its output. */
static char *fun_channel_names(Window *window, int colored)
{
    size_t size = 1;
    for (Member *m = window->members; m; m = m->next) {
        size = size_add(size, strlen(m->nick) + 1 + (m->status != 0));
        if (colored) size = size_add(size, 4); /* \003NN */
    }

    char *names = xmalloc(size);
    char *end = names;
    for (Member *m = window->members; m; m = m->next) {
        if (end != names) *end++ = ' ';
        if (colored) {
            int color = nick_color(window->srv, m->nick, strlen(m->nick));
            end += sprintf(end, "\003%02d", color);
        }
        size_t len = strlen(m->nick);
        memcpy(end, m->nick, len);
        end += len;
        if (m->status) *end++ = '*';
    }
    *end = '\0';
    return names;
}

static int fun_wants_colored_names(const char *args)
{
    if (!args) return 0;
    for (const char *p = args; *p; p++) {
        if (*p != '-' || p[1] != 'c') continue;
        char before = p == args ? ' ' : p[-1];
        char after = p[2];
        if ((before == ' ' || before == '\t') && (after == 0 || after == ' ' || after == '\t'))
            return 1;
    }
    return 0;
}

static void run_fun(Window *window, char *args)
{
    if (!window) return;
    char *name = next_word(&args);
    if (!name || strchr(name, '/') || strcmp(name, ".") == 0 ||
        strcmp(name, "..") == 0 || strcmp(name, ".fun") == 0) {
        appendf(window, "* usage: :fun script [args]");
        return;
    }
    args += strspn(args, " \t");

    char path[PATH_MAX];
    const char *home = getenv("HOME");
    if (!scripts_dir && (!home || !*home)) {
        appendf(window, "* :fun: cannot locate ~/.irc9/scripts");
        return;
    }
    size_t len = strlen(name);
    const char *ext = len >= 4 && strcmp(name + len - 4, ".fun") == 0 ? "" : ".fun";
    if (snprintf(path, sizeof path, "%s%s/%s%s", scripts_dir ? scripts_dir : home,
                 scripts_dir ? "" : "/.irc9/scripts", name, ext) >= (int)sizeof path) {
        appendf(window, "* :fun: script path is too long");
        return;
    }

    struct stat st;
    if (stat(path, &st) < 0 || !S_ISREG(st.st_mode)) {
        appendf(window, "* :fun: cannot open script %s", path);
        return;
    }

    Bytecode *script = parse_file_to_bytecode(path);
    if (!script) {
        char error[MAXLINE];
        int line;
        if (parser_last_error(error, sizeof error, &line, NULL))
            appendf(window, "* :fun: %s:%d: %s", name, line, error);
        else
            appendf(window, "* :fun: cannot compile %s", path);
        return;
    }

    VM *vm = xmalloc(sizeof *vm);
    vm_init(vm);
    vm->capture_output = 1;
    vm->repl_on_error = 1;
    vm->on_error_repl = fun_runtime_error;

    Window *target = input_target(window);
    int colored_names = fun_wants_colored_names(args);
    char *names = window->type == W_CHANNEL ? fun_channel_names(window, colored_names) : NULL;
    struct {
        const char *key;
        const char *value;
        char *saved;
    } context[] = {
        {"FUN_ARGS", args, NULL},
        {"IRC9_NICK", window->srv->nick, NULL},
        {"IRC9_SERVER", window->srv->host, NULL},
        {"IRC9_TARGET", target ? target->name : "", NULL},
        {"IRC9_NAMES", names ? names : "", NULL}
    };

    size_t published = 0;
    while (published < sizeof context / sizeof *context) {
        const char *previous = getenv(context[published].key);
        if (previous) context[published].saved = dupstr(previous);
        if (setenv(context[published].key, context[published].value, 1) < 0) {
            free(context[published].saved);
            break;
        }
        published++;
    }

    if (published == sizeof context / sizeof *context) {
        vm_run(vm, script);
        if (vm->exit_code)
            appendf(window, "* :fun: %s exited with status %d", name, vm->exit_code);
        else
            for (int i = 0; i < vm->output_count; i++)
                fun_output(window, &vm->output[i]);
    } else {
        appendf(window, "* :fun: cannot set script context: %s", strerror(errno));
    }

    while (published) {
        published--;
        const char *key = context[published].key;
        char *saved = context[published].saved;
        if (saved ? setenv(key, saved, 1) < 0 : unsetenv(key) < 0)
            appendf(window, "* :fun: cannot restore %s: %s", key, strerror(errno));
        free(saved);
    }

    free(names);
    vm_free(vm);
    free(vm);
    bytecode_free(script);
}
#endif

static void jump_to_chat(Window *from, const char *name)
{
    if (!from) return;
    if (!name) {
        appendf(from, "* usage: :jump <#channel|nick>");
        return;
    }

    Wintype type = is_channel(name) ? W_CHANNEL : W_QUERY;
    Window *match = NULL;
    for (Server *s = servers; s; s = s->next) {
        for (Window *w = s->windows; w; w = w->next) {
            if (w->type != type || strcasecmp(w->name, name) != 0) continue;
            if (s == from->srv) {
                focus_window(w);
                return;
            }
            if (!match) match = w;
        }
    }
    if (match) focus_window(match);
    else appendf(from, "* no such chat: %s", name);
}

static void do_command(Window *window, char *line)
{
    char *p = line + 1;
    while (*p == ' ' || *p == '\t') p++;
    char *cmd = next_word(&p);
    if (!cmd) return;
    char rest[MAXINPUT];
    snprintf(rest, sizeof rest, "%s", p);
    char *q = rest;

    if (strcasecmp(cmd, "join") == 0 || strcasecmp(cmd, "j") == 0) {
        char *chan = next_word(&q);
        char chanbuf[CHANLEN];
        if (!chan || !window) return;
        if (!is_channel(chan)) {
            snprintf(chanbuf, sizeof chanbuf, "#%s", chan);
            chan = chanbuf;
        }
        Window *w = window_get(window->srv, chan, W_CHANNEL);
        w->syncing = 1;
        clock_gettime(CLOCK_MONOTONIC, &w->join_ts);
        focus_window(w);
        sendf(window->srv, "JOIN %s", chan);
    } else if (strcasecmp(cmd, "n") == 0 || strcasecmp(cmd, "names") == 0) {
        Window *t = window;
        char *name = next_word(&q);
        if (name && window) {
            t = window_find(window->srv, name);
            if (!t) appendf(window, "* no such window: %s", name);
        }
        if (t) show_names(t);
    } else if (strcasecmp(cmd, "part") == 0 || strcasecmp(cmd, "leave") == 0) {
        Window *t = input_target(window);
        char *chan = next_word(&q);
        if (!t || !t->srv) return;
        if (!chan && t->type == W_CHANNEL) chan = t->name;
        if (!chan) return;
        if (*q) sendf(t->srv, "PART %s :%s", chan, q);
        else sendf(t->srv, "PART %s", chan);
    } else if (strcasecmp(cmd, "nick") == 0) {
        char *newnick = next_word(&q);
        if (!newnick || !window) return;
        sendf(window->srv, "NICK %s", newnick);
        appendf(serverwin(window->srv), "* changing nick to %s", newnick);
    } else if (strcasecmp(cmd, "msg") == 0) {
        char *target = next_word(&q);
        if (!target || !window || !*q) return;
        sendf(window->srv, "PRIVMSG %s :%s", target, q);
        Window *w = window_get(window->srv, target,
                               is_channel(target) ? W_CHANNEL : W_QUERY);
        append_nickf(w, "<", window->srv->nick, "> ", "%s", q);
    } else if (strcasecmp(cmd, "whois") == 0) {
        char *nick = next_word(&q);
        if (!window) return;
        if (!nick) { appendf(window, "* usage: /whois nick"); return; }
        window->srv->reply_win = window;
        sendf(window->srv, "WHOIS %s", nick);
        appendf(window, "* whois %s", nick);
    } else if (strcasecmp(cmd, "me") == 0) {
        Window *t = input_target(window);
        if (!t || !*q) return;
        sendf(t->srv, "PRIVMSG %s :\001ACTION %s\001", t->name, q);
        append_nickf(t, "* ", t->srv->nick, " ", "%s", q);
    } else if (strcasecmp(cmd, "away") == 0) {
        if (!window) return;
        sendf(window->srv, "AWAY :%s", *q ? q : "");
        if (*q) appendf(window, "* away: %s", q);
        else appendf(window, "* not away");
    } else if (strcasecmp(cmd, "topic") == 0) {
        Window *t = input_target(window);
        if (!t || t->type != W_CHANNEL) {
            if (window) appendf(window, "* no channel here");
            return;
        }
        t->srv->reply_win = t;
        if (*q) sendf(t->srv, "TOPIC %s :%s", t->name, q);
        else sendf(t->srv, "TOPIC %s", t->name);
    } else if (strcasecmp(cmd, "invite") == 0) {
        char *nick = next_word(&q);
        if (!nick || !window) return;
        char *chan = next_word(&q);
        if (!chan && window->type == W_CHANNEL) chan = window->name;
        if (!chan) { appendf(window, "* usage: /invite nick [#chan]"); return; }
        window->srv->reply_win = window;
        sendf(window->srv, "INVITE %s %s", nick, chan);
        appendf(window, "* inviting %s to %s", nick, chan);
    } else if (strcasecmp(cmd, "kick") == 0) {
        Window *t = input_target(window);
        char *nick = next_word(&q);
        if (!t || t->type != W_CHANNEL || !nick) {
            if (window) appendf(window, "* usage: /kick nick [reason] in a channel");
            return;
        }
        if (*q) sendf(t->srv, "KICK %s %s :%s", t->name, nick, q);
        else sendf(t->srv, "KICK %s %s", t->name, nick);
    } else if (strcasecmp(cmd, "mode") == 0) {
        char *target = next_word(&q);
        if (!target && window && window->type != W_SERVER) target = window->name;
        if (!target || !window) return;
        window->srv->reply_win = window;
        if (*q) sendf(window->srv, "MODE %s %s", target, q);
        else sendf(window->srv, "MODE %s", target);
    } else if (strcasecmp(cmd, "op") == 0 || strcasecmp(cmd, "deop") == 0 ||
               strcasecmp(cmd, "voice") == 0 || strcasecmp(cmd, "devoice") == 0 ||
               strcasecmp(cmd, "ban") == 0 || strcasecmp(cmd, "unban") == 0) {
        Window *t = input_target(window);
        char *who = next_word(&q);
        if (!t || t->type != W_CHANNEL || !who) {
            if (window) appendf(window, "* usage: /%s nick|mask in a channel", cmd);
            return;
        }
        const char *flag = !strcasecmp(cmd, "op") ? "+o" :
                           !strcasecmp(cmd, "deop") ? "-o" :
                           !strcasecmp(cmd, "voice") ? "+v" :
                           !strcasecmp(cmd, "devoice") ? "-v" :
                           !strcasecmp(cmd, "ban") ? "+b" : "-b";
        sendf(t->srv, "MODE %s %s %s", t->name, flag, who);
        appendf(t, "* mode %s %s %s", t->name, flag, who);
    } else if (strcasecmp(cmd, "notice") == 0) {
        char *target = next_word(&q);
        if (!target || !window || !*q) return;
        sendf(window->srv, "NOTICE %s :%s", target, q);
        Window *w = window_get(window->srv, target,
                               is_channel(target) ? W_CHANNEL : W_QUERY);
        append_nickf(w, "-", window->srv->nick, "- ", "%s", q);
    } else if (strcasecmp(cmd, "query") == 0) {
        char *nick = next_word(&q);
        if (!window) return;
        if (nick) focus_window(window_get(window->srv, nick, W_QUERY));
        else if (window->type == W_QUERY) window_close(window->srv, window);
    } else if (strcasecmp(cmd, "who") == 0) {
        if (!window) return;
        window->srv->reply_win = window;
        sendf(window->srv, "WHO%s%s", *q ? " " : "", q);
    } else if (strcasecmp(cmd, "list") == 0) {
        if (!window) return;
        window->srv->reply_win = window;
        sendf(window->srv, "LIST%s%s", *q ? " " : "", q);
    } else if (strcasecmp(cmd, "motd") == 0 || strcasecmp(cmd, "time") == 0 ||
               strcasecmp(cmd, "version") == 0 || strcasecmp(cmd, "admin") == 0 ||
               strcasecmp(cmd, "info") == 0 || strcasecmp(cmd, "links") == 0 ||
               strcasecmp(cmd, "lusers") == 0 || strcasecmp(cmd, "stats") == 0) {
        if (!window) return;
        window->srv->reply_win = window;
        sendf(window->srv, "%s%s%s", cmd, *q ? " " : "", q);
        appendf(window, "* %s", cmd);
    } else if (strcasecmp(cmd, "ping") == 0) {
        char *nick = next_word(&q);
        if (!nick || !window) return;
        sendf(window->srv, "PING %s", nick);
        appendf(window, "* pinging %s", nick);
    } else if (strcasecmp(cmd, "ctcp") == 0) {
        char *nick = next_word(&q);
        if (!nick || !window || !*q) return;
        sendf(window->srv, "PRIVMSG %s :\001%s\001", nick, q);
        appendf(window, "* ctcp %s %s", nick, q);
    } else if (strcasecmp(cmd, "raw") == 0) {
        if (!window || !*q) return;
        sendf(window->srv, "%s", q);
        appendf(window, "* -> %s", q);
    } else if (strcasecmp(cmd, "close") == 0 || strcasecmp(cmd, "wc") == 0) {
        if (!window) return;
        if (window == window->srv->windows) {
            appendf(window, "* cannot close the server window");
            return;
        }
        window_close(window->srv, window);
    } else if (strcasecmp(cmd, "clear") == 0) {
        window_clear(window);
    } else if (strcasecmp(cmd, "reconnect") == 0) {
        if (!window) return;
        Server *s = window->srv;
        appendf(serverwin(s), "* reconnecting to %s:%d", s->host, s->port);
        disconnect_server(s);
        s->retry_at = 0;
        connect_server(s);
    } else if (strcasecmp(cmd, "quit") == 0) {
        for (Server *s = servers; s; s = s->next)
            sendf(s, "QUIT :%s", *q ? q : "irc9");
        quit_flag = 1;
    } else if (strcasecmp(cmd, "help") == 0) {
        Window *t = window ? window : server_window_owner()->windows;
        appendf(t, "commands: /join /part /leave /nick /msg /me /whois /n /names");
        appendf(t, "          /away /topic /invite /kick /mode /notice /query");
        appendf(t, "          /who /list /motd /time /version /admin /info");
        appendf(t, "          /links /lusers /stats /ping /ctcp /op /deop");
        appendf(t, "          /voice /devoice /ban /unban /raw /close /wc /clear");
        appendf(t, "          /reconnect /quit /help");
        appendf(t, "keys: ctrl-n / ctrl-p switch windows, pgup/pgdn scroll, ctrl-l clear screen");
        appendf(t, "      ctrl-up / ctrl-down scroll the channel tree");
        appendf(t, "      ctrl-s save scrollback, ctrl-t toggle copy view");
        appendf(t, "      ctrl-y hide or show the channel tree and topic");
    } else {
        if (window) appendf(window, "* unknown command: /%s", cmd);
    }
}

static int valid_accent_color(const char *value)
{
    return value && strspn(value, "0123456789abcdefABCDEF") == 6 && value[6] == 0;
}

static int parse_scrollback_limit(const char *value)
{
    if (!value || !*value || value[strspn(value, "0123456789")]) return 0;
    errno = 0;
    long limit = strtol(value, NULL, 10);
    if (errno == ERANGE || limit < 1 || limit > INT_MAX / MAXWRAPROWS) return 0;
    return (int)limit;
}

static void resize_scrollback(int limit)
{
    if (limit == scrollback_limit) return;
    for (Server *s = servers; s; s = s->next) {
        for (Window *w = s->windows; w; w = w->next) {
            int discard = w->nlines > limit ? w->nlines - limit : 0;
            ScrollLine *lines = xalloc_array(limit, sizeof *lines);
            for (int i = 0; i < discard; i++) free(w->lines[i].text);
            w->nlines -= discard;
            memcpy(lines, w->lines + discard, (size_t)w->nlines * sizeof *lines);
            free(w->lines);
            w->lines = lines;
            if (w->scroll > limit * MAXWRAPROWS) w->scroll = limit * MAXWRAPROWS;
        }
    }
    scrollback_limit = limit;
}

static void do_option_command(Window *w, char *command)
{
    char *name = next_word(&command);
    if (!w || !name) return;
    if (!known_option_command(name)) {
        appendf(w, "* unknown command: :%s (see :help)", name);
        return;
    }
    if (strcmp(name, "fun") == 0) {
#ifdef WITH_FUN
        run_fun(w, command);
#else
        appendf(w, "* :fun requires a build with Fun support");
#endif
        return;
    }
    char *value = next_word(&command);
    if (next_word(&command) ||
        (value && strcmp(name, "color") != 0 && strcmp(name, "scrollback") != 0 &&
         strcmp(name, "jump") != 0)) {
        appendf(w, "* unexpected arguments for :%s", name);
        return;
    }

    if (strcmp(name, "help") == 0 || strcmp(name, "version") == 0) {
        appendf(w, "irc9 " IRC9_VERSION);
        if (strcmp(name, "help") == 0) {
            appendf(w, ":colored / :nocolored, :silent / :nosilent");
            appendf(w, ":color RRGGBB / :nocolor, :history / :nohistory");
            appendf(w, ":scrollback LINES / :noscrollback, :jump TARGET, :version, :help");
#ifdef WITH_FUN
            appendf(w, ":fun script [args]");
#endif
            appendf(w, "Use /help for IRC commands.");
        }
    } else if (strcmp(name, "jump") == 0) {
        jump_to_chat(w, value);
    } else if (strcmp(name, "colored") == 0 || strcmp(name, "nocolored") == 0) {
        colored_nicks = name[0] != 'n';
    } else if (strcmp(name, "silent") == 0 || strcmp(name, "nosilent") == 0) {
        silent = name[0] != 'n';
    } else if (strcmp(name, "history") == 0 || strcmp(name, "nohistory") == 0) {
        history_enabled = name[0] != 'n';
        if (history_enabled) history_load();
    } else if (strcmp(name, "color") == 0) {
        dirty |= DRAW_LAYOUT;
        if (valid_accent_color(value)) accent_color = strtol(value, NULL, 16);
        else appendf(w, "* :color requires a six-digit hexadecimal color (RRGGBB)");
    } else if (strcmp(name, "nocolor") == 0) {
        dirty |= DRAW_LAYOUT;
        accent_color = -1;
    } else if (strcmp(name, "scrollback") == 0) {
        int limit = parse_scrollback_limit(value);
        if (limit) resize_scrollback(limit);
        else appendf(w, "* :scrollback requires a line count from 1 to %d", INT_MAX / MAXWRAPROWS);
    } else if (strcmp(name, "noscrollback") == 0) {
        resize_scrollback(MAXSCROLL);
    } else {
        appendf(w, "* unknown setting: :%s (see :help)", name);
    }
}

static void submit_input(void)
{
    char line[MAXINPUT];
    snprintf(line, sizeof line, "%s", input);
    hist_cur = -1;

    size_t name_len = strcspn(line, " \t");
    CommandAlias *alias = (*line == '/' || *line == ':')
        ? find_command_alias(line, name_len) : NULL;
    if (alias || *line == '/' || is_option_command(line)) {
        if (history_enabled) history_record(line);
        char expanded[MAXINPUT];
        char *command = line;
        if (alias) {
            int len = snprintf(expanded, sizeof expanded, "%s%s",
                               alias->command, line + name_len);
            command = expanded;
            if (len < 0 || (size_t)len >= sizeof expanded) {
                command = NULL;
                if (curwin) appendf(curwin, "* alias expansion is too long");
            }
        }
        if (command) {
            if (*command == '/')
                do_command(curwin, command);
            else
                do_option_command(curwin, command + 1);
        }
    } else if (*line) {
        Window *t = input_target(curwin);
        if (!t) {
            if (curwin) appendf(curwin, "* no target here; use /join or /msg");
        } else {
            send_message(t, line);
        }
    }

    input[0] = 0;
    input_len = input_pos = 0;
    if (curwin) { curwin->scroll = 0; curwin->unread = 0; }
    dirty |= DRAW_TREE | DRAW_CHAT;
    input_dirty = 1;
}

static void save_scrollback(Window *w, const char *path)
{
    FILE *file = fopen(path, "wx");
    if (!file) {
        appendf(w, "* cannot save %s: %s", path, strerror(errno));
        return;
    }

    int error = 0;
    for (int i = 0; i < w->nlines && !error; i++) {
        char *line = strip_ircfmt(w->lines[i].text);
        for (char *p = line; *p; p++)
            if (((unsigned char)*p < 32 && *p != '\t') || *p == 127) *p = '?';
        if (fprintf(file, "%s\n", line) < 0) error = errno;
        free(line);
    }
    if (fclose(file) == EOF && !error) error = errno;
    if (error) appendf(w, "* cannot finish saving %s: %s", path, strerror(error));
    else appendf(w, "* saved scrollback to %s", path);
}

static size_t terminal_character(const char *s, size_t available, int *width);

static void edit_line(int c, char text[MAXINPUT], int *len, int *pos)
{
    if (c == 127 || c == 8) {
        if (*pos > 0) {
            memmove(text + *pos - 1, text + *pos,
                    (size_t)(*len - *pos) + 1);
            --*pos;
            --*len;
        }
        input_dirty = 1;
        return;
    }
    if (c == KEY_DELETE) {
        if (*pos < *len) {
            int width;
            size_t remaining = (size_t)(*len - *pos);
            size_t bytes = terminal_character(text + *pos, remaining, &width);
            if (!bytes) bytes = 1;
            memmove(text + *pos, text + *pos + bytes, remaining - bytes + 1);
            *len -= (int)bytes;
            input_dirty = 1;
        }
        return;
    }
    if (c == KEY_LEFT)  { if (*pos > 0) (*pos)--; input_dirty = 1; return; }
    if (c == KEY_RIGHT) { if (*pos < *len) (*pos)++; input_dirty = 1; return; }
    if (c == KEY_WORD_LEFT) {
        while (*pos > 0 && isspace((unsigned char)text[*pos - 1])) --*pos;
        while (*pos > 0 && !isspace((unsigned char)text[*pos - 1])) --*pos;
        input_dirty = 1;
        return;
    }
    if (c == KEY_WORD_RIGHT) {
        while (*pos < *len && !isspace((unsigned char)text[*pos])) ++*pos;
        while (*pos < *len && isspace((unsigned char)text[*pos])) ++*pos;
        input_dirty = 1;
        return;
    }
    if (c == KEY_HOME)  { *pos = 0; input_dirty = 1; return; }
    if (c == KEY_END)   { *pos = *len; input_dirty = 1; return; }
    if (((c >= 32 && c < 127) || (c >= 0x80 && c < 0x100)) &&
        *len < MAXINPUT - 1) {
        memmove(text + *pos + 1, text + *pos,
                (size_t)(*len - *pos) + 1);
        text[(*pos)++] = (char)c;
        ++*len;
        input_dirty = 1;
    }
}

static int layout_topic(int draw);
static void layout(void);

static void handle_key(int c)
{
    if (saving) {
        if (c == 0x07 || c == 27 || c == '\n' || c == '\r') {
            saving = 0;
            dirty |= DRAW_STATUS;
            input_dirty = 1;
            if ((c == '\n' || c == '\r') && save_len)
                save_scrollback(curwin, save_path);
        } else {
            edit_line(c, save_path, &save_len, &save_pos);
        }
        return;
    }
    if (c == 0x13 && curwin) { /* ctrl-s */
        saving = 1;
        save_path[0] = 0;
        save_len = save_pos = 0;
        dirty |= DRAW_STATUS;
        input_dirty = 1;
        return;
    }
    if (c != '\t') comp_active = 0;
    if (c == '\t') { complete_input(); return; }
    if (c == 0x0f) { /* ctrl-o */
        hide_read_windows = !hide_read_windows;
        position_tree(0, 1);
        dirty |= DRAW_TREE;
        return;
    }
    if (c == 0x0e) { switch_window(1); return; }       /* ctrl-n */
    if (c == 0x10) { switch_window(-1); return; }      /* ctrl-p */
    if (c == 0x14) {                                   /* ctrl-t */
        copy_view = !copy_view;
        layout();
        dirty |= DRAW_LAYOUT;
        return;
    }
    if (c == 0x19) {                                   /* ctrl-y */
        tree_hidden = !tree_hidden;
        layout();
        dirty |= DRAW_LAYOUT;
        return;
    }
    if (c == 0x0c) {                                       /* ctrl-l */
        if (curwin) { curwin->scroll = -(mainh - layout_topic(0)); dirty = 1; }
        return;
    }


    if (c == '\n' || c == '\r') {
        if (!*input && curwin) {
            if (curwin->type == W_SERVER)
                curwin->srv->tree_folded = !curwin->srv->tree_folded;
            else
                curwin->sticky = !curwin->sticky;
            hist_cur = -1;
            position_tree(0, 1);
            dirty |= DRAW_TREE;
        } else {
            submit_input();
        }
        return;
    }

    if (c == KEY_UP)    { history_browse(-1); input_dirty = 1; return; }
    if (c == KEY_DOWN)  { history_browse(1); input_dirty = 1; return; }
    if (c == KEY_TREE_UP || c == KEY_TREE_DOWN) {
        if (treew >= 2 && lines >= 6) {
            position_tree(c == KEY_TREE_UP ? -1 : 1, 0);
            dirty |= DRAW_TREE;
        }
        return;
    }
    if (c == KEY_PPAGE) {
        if (curwin) {
            int height = mainh - layout_topic(0);
            int step = height > 1 ? height - 1 : 1;
            if (curwin->scroll < 0) curwin->scroll = 0;
            int limit = scrollback_limit * MAXWRAPROWS;
            if (curwin->scroll > limit - step)
                curwin->scroll = limit;
            else
                curwin->scroll += step;
            dirty |= DRAW_CHAT;
        }
        return;
    }
    if (c == KEY_NPAGE) {
        if (curwin) {
            int height = mainh - layout_topic(0);
            curwin->scroll -= height > 1 ? height - 1 : 1;
            if (curwin->scroll < 0) curwin->scroll = 0;
            dirty |= DRAW_CHAT;
        }
        return;
    }
    edit_line(c, input, &input_len, &input_pos);
}

/* ------------------------------------------------------------------ */
/* drawing                                                             */

static void layout(void)
{
    treew = cols >= 60 ? TREEW : (cols >= 30 ? 16 : 8);
    if (copy_view || tree_hidden || lines < 6) treew = 0;
    else if (treew > cols / 2) treew = cols / 2;
    chat_top = lines >= 7 ? 2 : 1;
    mainh = lines >= 5 ? lines - 3 - chat_top : 0;
}

static void terminal_move(int row, int col)
{
    move(row, col);
}

static void erase_columns(int row, int col, int width)
{
    if (width <= 0) return;
    terminal_move(row, col);
    hline(' ', width);
}

static void terminal_repeat(int c, int count)
{
    hline(c, count);
}

/* Consume complete printable characters without forwarding terminal controls. */
static size_t terminal_character(const char *s, size_t available, int *width)
{
    mbstate_t state = {0};
    wchar_t wc;
    size_t len = mbrtowc(&wc, s, available, &state);
    *width = 1;
    if (len == 0 || len > available) return 0;
    if (iswcntrl(wc)) return 0;
    *width = wcwidth(wc);
    if (*width < 0) {
        *width = 1;
        return 0;
    }
    return len;
}

static void terminal_text(const char *s, int columns)
{
    size_t remaining = strlen(s);
    while (remaining && columns >= 0) {
        int width;
        size_t len = terminal_character(s, remaining, &width);
        if (width > columns) break;
        if (len) addnstr(s, len);
        else { addch('?'); len = 1; }
        columns -= width;
        remaining -= len;
        s += len;
    }
}

static int ircfmt_vislen(const char *s)
{
    int n = 0;
    size_t length = strlen(s);
    for (size_t i = 0; s[i]; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == 0x02 || c == 0x1d || c == 0x1f || c == 0x16 || c == 0x0f) continue;
        if (c == 0x04) {
            size_t j = i + 1;
            while (s[j] && isdigit((unsigned char)s[j])) j++;
            if (s[j] == ';') i = j;
            continue;
        }
        if (c == 0x03) {
            i++;
            if (s[i] && isdigit((unsigned char)s[i])) {
                i++;
                if (s[i] && isdigit((unsigned char)s[i])) i++;
                if (s[i] == ',' && s[i + 1] && isdigit((unsigned char)s[i + 1])) {
                    i += 2;
                    if (s[i] && isdigit((unsigned char)s[i])) i++;
                }
            }
            i--;
            continue;
        }
        int width;
        size_t len = terminal_character(s + i, length - i, &width);
        if (len) i += len - 1;
        n += width;
    }
    return n;
}

static size_t ircfmt_bytes_for_vis(const char *s, int vis, int *used)
{
    int n = 0;
    size_t length = strlen(s);
    size_t i = 0;
    for (; s[i]; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == 0x02 || c == 0x1d || c == 0x1f || c == 0x16 || c == 0x0f) continue;
        if (c == 0x04) {
            size_t j = i + 1;
            while (s[j] && isdigit((unsigned char)s[j])) j++;
            if (s[j] == ';') i = j;
            continue;
        }
        if (c == 0x03) {
            size_t j = i + 1;
            if (s[j] && isdigit((unsigned char)s[j])) {
                j++;
                if (s[j] && isdigit((unsigned char)s[j])) j++;
                if (s[j] == ',' && s[j + 1] && isdigit((unsigned char)s[j + 1])) {
                    j += 2;
                    if (s[j] && isdigit((unsigned char)s[j])) j++;
                }
            }
            i = j - 1;
            continue;
        }
        int width;
        size_t len = terminal_character(s + i, length - i, &width);
        if (n && width > vis - n) break;
        if (len) i += len - 1;
        n += width;
    }
    *used = n;
    return i;
}

static void push_wrapped(char **rows, int *nr, int maxrows, const char *s, int width)
{
    if (width < 1) width = 1;
    if (width > MAXLINE * 2 - 1) width = MAXLINE * 2 - 1;
    if (*nr >= maxrows) return;

    char *copy = dupstr(s);
    char *segs[MAXWRAPROWS];
    /* Tokens plus the single spaces we reinsert never exceed the source line. */
    char *cur = xmalloc(size_add(strlen(s), 2));
    size_t clen = 0;
    int nseg = 0;
    int curvis = 0;
    cur[0] = 0;

    char *save = NULL;
    for (char *tok = strtok_r(copy, " \t", &save); tok;
         tok = strtok_r(NULL, " \t", &save)) {
        int tlvis = ircfmt_vislen(tok);
        size_t tlbytes = strlen(tok);
        if (curvis == 0) {
            while (tlvis > width) {
                int used;
                size_t b = ircfmt_bytes_for_vis(tok, width, &used);
                if (nseg < MAXWRAPROWS) segs[nseg++] = dupnstr(tok, b);
                tok += b; tlvis -= used; tlbytes -= b;
            }
            memcpy(cur, tok, tlbytes); cur[tlbytes] = 0; clen = tlbytes; curvis = tlvis;
        } else if (curvis + 1 + tlvis <= width) {
            cur[clen++] = ' ';
            memcpy(cur + clen, tok, tlbytes);
            clen += tlbytes;
            cur[clen] = 0;
            curvis += 1 + tlvis;
        } else {
            if (nseg < MAXWRAPROWS) segs[nseg++] = dupstr(cur);
            while (tlvis > width) {
                int used;
                size_t b = ircfmt_bytes_for_vis(tok, width, &used);
                if (nseg < MAXWRAPROWS) segs[nseg++] = dupnstr(tok, b);
                tok += b; tlvis -= used; tlbytes -= b;
            }
            memcpy(cur, tok, tlbytes); cur[tlbytes] = 0; clen = tlbytes; curvis = tlvis;
        }
    }
    if (clen || nseg == 0) {
        if (nseg < MAXWRAPROWS) segs[nseg++] = dupstr(cur);
    }
    for (int i = nseg - 1; i >= 0; i--) {
        if (*nr < maxrows) rows[(*nr)++] = segs[i];
        else free(segs[i]);
    }
    free(cur);
    free(copy);
}

/* Direct-color terminfo entries interpret indices above 7 as RGB. */
#ifdef NCURSES_EXT_COLORS
static int direct_color(int index)
{
    static const int bright[] = {
        0x808080, 0xff0000, 0x00ff00, 0xffff00,
        0x0000ff, 0xff00ff, 0x00ffff, 0xffffff
    };
    static const int cube[] = {0, 95, 135, 175, 215, 255};
    if (index < 8) return index;
    if (index < 16) return bright[index - 8];
    int n = index - 16;
    return (cube[n / 36] << 16) | (cube[n / 6 % 6] << 8) | cube[n % 6];
}
#endif

/* Pair 1 belongs to the user-configurable border. */
static void update_accent(void)
{
    static long previous = -2;
    if (!terminal_color || previous == accent_color) return;
    previous = accent_color;
#ifdef NCURSES_EXT_COLORS
    if (COLORS >= 0x1000000 && accent_color >= 0) {
        /* Index zero is black. Indices 1–7 select ANSI colors, so keep
         * near-black blues in the RGB range by adding one green level. */
        int rgb = accent_color;
        if (rgb > 0 && rgb < 8) rgb |= 0x100;
        init_extended_pair(1, rgb, -1);
        return;
    }
#endif
    int color = COLOR_CYAN;
    if (accent_color >= 0 && COLORS >= 256) {
        int r = accent_color >> 16, g = (accent_color >> 8) & 255, b = accent_color & 255;
        color = 16 + 36 * ((r + 25) / 51) + 6 * ((g + 25) / 51) + (b + 25) / 51;
    }
    init_pair(1, color, -1);
}

/* Never recycle a pair while its cells may still be on screen. */
static short terminal_pair(int fg, int bg)
{
    static short pairs[257][257];
    static int next = 2;
    if (!terminal_color || (fg < 0 && bg < 0)) return 0;

    /* Direct 24-bit RGB color (internal \004RRGGBB encoding). */
    if (fg >= 0x1000000 || bg >= 0x1000000) {
        if (next >= COLOR_PAIRS || next > SHRT_MAX) return 0;
        short pair = next;
#ifdef NCURSES_EXT_COLORS
        if (init_extended_pair(next, fg >= 0x1000000 ? fg : direct_color(fg),
                               bg >= 0x1000000 ? bg : (bg < 0 ? bg : direct_color(bg))) == OK)
            next++;
#else
        if (init_pair(next, fg >= 0x1000000 ? (int)(fg - 0x1000000) : fg,
                      bg >= 0x1000000 ? (int)(bg - 0x1000000) : bg) == OK)
            next++;
#endif
        return pair;
    }

    short *pair = &pairs[fg + 1][bg + 1];
    if (*pair || next >= COLOR_PAIRS || next > SHRT_MAX) return *pair;
#ifdef NCURSES_EXT_COLORS
    if (COLORS >= 0x1000000) {
        fg = direct_color(fg);
        bg = direct_color(bg);
    }
    if (init_extended_pair(next, fg, bg) == OK) *pair = next++;
#else
    if (init_pair(next, fg, bg) == OK) *pair = next++;
#endif
    return *pair;
}

static void terminal_accent(void)
{
    if (terminal_color) color_set(1, NULL);
}

/* Chromatic colors 28–87 from the extended IRC palette, in xterm indices. */
static int irc_color(int color)
{
    static const int extended[] = {
         88, 130, 142,  64,  28,  35,  30,  25,  18,  91,  90, 125,
        124, 166, 184, 106,  34,  41,  36,  31,  19, 129, 127, 161,
        196, 208, 226, 154,  46,  48,  51,  45,  21,  93, 201, 198,
        203, 215, 227, 191,  83,  86,  87,  81,  75, 171, 207, 205,
        217, 223, 229, 193, 157, 122, 123, 117, 111, 183, 219, 212
    };
    if (terminal_256_colors && color >= 28 && color <= 87)
        return extended[color - 28];
    static const int map[] = {7, 0, 4, 2, 9, 1, 5, 3, 11, 10, 6, 14, 12, 13, 0, 7};
    if (color < 0 || color >= 16) return -1;
    return COLORS >= 16 ? map[color] : map[color] % 8;
}

static long long server_unread_messages(const Server *s)
{
    if (s->autojoin) return 0;
    for (const AutojoinChannel *channel = s->pending_autojoin; channel; channel = channel->next)
        if (!channel->joined) return 0;
    long long unread = 0;
    for (const Window *w = s->windows; w; w = w->next)
        unread += w->unread;
    return unread;
}

static void draw_horizontal_border(int row, int left, int width,
                                   const char *opening, const char *closing)
{
    terminal_move(row, left);
    terminal_accent();
    if (width > 1) {
        addstr(opening);
        for (int i = 0; i < width - 2; i++) addstr("─");
        addstr(closing);
    } else if (width == 1) {
        addstr("─");
    }
    attrset(A_NORMAL);
}

static void draw_tree(void)
{
    int bottom = lines - 3;
    if (treew < 2 || lines < 6) return;
    for (int row = 2; row < bottom; row++)
        erase_columns(row, 1, treew - 2);
    draw_horizontal_border(1, 0, treew, "┌", "┐");
    terminal_accent();
    for (int row = 2; row < bottom; row++) {
        terminal_move(row, 0);
        addstr("│");
        terminal_move(row, treew - 1);
        addstr("│");
    }
    attrset(A_NORMAL);
    draw_horizontal_border(bottom, 0, treew, "└", "┘");
    position_tree(0, 0);
    int index = 0;
    for (Server *s = servers; s; s = s->next) {
        for (Window *w = s->windows; w; w = next_visible_window(w), index++) {
            if (index < tree_offset) continue;
            int y = 2 + index - tree_offset;
            if (y >= bottom) return;
            if (w == s->windows) {
                if (treew > 3) {
                    terminal_move(y, 1);
                    attrset(w == curwin ? (terminal_color ? A_BOLD | A_UNDERLINE : A_REVERSE) : A_BOLD);
                    char marker = s->connected ? '*' : ' ';
                    addch(s->tree_folded ? '+' : marker);
                    long long unread = server_unread_messages(s);
                    int columns = treew - 3;
                    int spin = s->startup_spinner && columns >= 3;
                    if (spin) columns -= 2;
                    char count[32] = "";
                    int count_width = unread ? snprintf(count, sizeof count, "(%lld)", unread) : 0;
                    if (count_width > columns) count_width = 0;
                    terminal_text(s->name ? s->name : s->host, columns - count_width);
                    if (count_width) addstr(count);
                    if (spin) {
                        addch(' ');
                        addch(s->startup_spinner);
                    }
                    attrset(A_NORMAL);
                }
                continue;
            }
            if (treew > 5) {
                terminal_move(y, 2);
                terminal_accent();
                addstr(next_visible_window(w) ? "|-" : "\\-");
                attrset(A_NORMAL);
                if (w == curwin) attrset(terminal_color ? A_BOLD | A_UNDERLINE : A_REVERSE);
                if (colored_nicks && terminal_color) {
                    int color = w->type == W_QUERY
                        ? nick_color(s, w->name, strlen(w->name)) : w->channel_color;
                    if (color) color_set(terminal_pair(irc_color(color), -1), NULL);
                }
                int columns = treew - 6;
                char suffix[32] = "";
                if (w->unread) snprintf(suffix, sizeof suffix, "%s(%d)", w->sticky ? "*" : "", w->unread);
                else if (w->sticky) strcpy(suffix, "*");
                int suffix_width = (int)strlen(suffix);
                if (suffix_width > columns) suffix_width = w->sticky && columns > 0 ? 1 : 0;
                terminal_text(w->name, columns - suffix_width);
                if (suffix_width) addnstr(suffix, (size_t)suffix_width);
                attrset(A_NORMAL);
            }
        }
    }
}

static void draw_irc_text(int y, int x, const char *s, int maxvis)
{
    int vis = 0;
    int bold = 0, ul = 0, rev = 0;
    int fg = -1, bg = -1;
    terminal_move(y, x);
    size_t length = strlen(s);
    int style_dirty = 1;
    for (size_t i = 0; s[i]; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == 0x02) { bold = !bold; style_dirty = 1; continue; }
        if (c == 0x1f) { ul = !ul; style_dirty = 1; continue; }
        if (c == 0x16) { rev = !rev; style_dirty = 1; continue; }
        if (c == 0x1d) { continue; }
        if (c == 0x0f) { bold = ul = rev = 0; fg = bg = -1; style_dirty = 1; continue; }
        if (c == 0x04) {
            long color = 0;
            size_t j = i + 1;
            int saw = 0;
            while (s[j] && isdigit((unsigned char)s[j])) {
                saw = 1;
                color = color * 10 + (s[j] - '0');
                j++;
            }
            if (s[j] == ';') {
                if (saw) { fg = (int)color; bg = -1; }
                else { fg = -1; bg = -1; }
                i = j;
            } else {
                /* malformed escape: reset */
                fg = -1; bg = -1;
            }
            style_dirty = 1;
            continue;
        }
        if (c == 0x03) {
            int nfg = -1, nbg = -1, saw = 0;
            i++;
            if (s[i] && isdigit((unsigned char)s[i])) {
                saw = 1; nfg = s[i] - '0'; i++;
                if (s[i] && isdigit((unsigned char)s[i])) { nfg = nfg * 10 + (s[i] - '0'); i++; }
                if (s[i] == ',' && s[i + 1] && isdigit((unsigned char)s[i + 1])) {
                    i++; nbg = s[i] - '0'; i++;
                    if (s[i] && isdigit((unsigned char)s[i])) { nbg = nbg * 10 + (s[i] - '0'); i++; }
                }
            }
            i--;
            if (saw) { fg = nfg; bg = nbg; }
            else { fg = bg = -1; }
            style_dirty = 1;
            continue;
        }
        if (style_dirty) {
            int draw_fg = -1;
            int draw_bg = -1;
            if (fg >= 0x2000000) draw_fg = fg - 0x2000000;
            else if (fg >= 0x1000000 || fg >= 16) draw_fg = fg;
            else if (fg >= 0) draw_fg = irc_color(fg);
            if (bg >= 0x2000000) draw_bg = bg - 0x2000000;
            else if (bg >= 0x1000000 || bg >= 16) draw_bg = bg;
            else if (bg >= 0) draw_bg = irc_color(bg);
            attr_set((bold ? A_BOLD : 0) | (ul ? A_UNDERLINE : 0) |
                     (rev ? A_REVERSE : 0), terminal_pair(draw_fg, draw_bg), NULL);
            style_dirty = 0;
        }
        int width;
        size_t len = terminal_character(s + i, length - i, &width);
        if (width > maxvis - vis) {
            if (vis == 0 && maxvis == 1) addch('?');
            break;
        }
        if (len) {
            addnstr(s + i, len);
            i += len - 1;
        } else {
            addch('?');
        }
        vis += width;
    }
    attrset(A_NORMAL);
}

static void draw_title(void)
{
    attrset(terminal_color ? A_BOLD : A_REVERSE);
    terminal_move(0, 0);
    terminal_repeat(' ', cols);
    if (curwin) {
        int margin = cols > 24;
        terminal_move(0, margin);
        char head[MAXLINE];
        if (curwin->type == W_SERVER)
            snprintf(head, sizeof head, "[irc9] (status) %s%s", curwin->srv->host,
                     curwin->scroll > 0 ? "  [scroll]" : "");
        else if (curwin->type == W_QUERY && curwin->hostmask[0])
            snprintf(head, sizeof head, "[irc9] %s / %s (%s)%s", curwin->srv->host, curwin->name,
                     curwin->hostmask, curwin->scroll > 0 ? "  [scroll]" : "");
        else
            snprintf(head, sizeof head, "[irc9] %s / %s%s", curwin->srv->host, curwin->name,
                     curwin->scroll > 0 ? "  [scroll]" : "");
        terminal_text(head, cols - margin);
    }
    attrset(A_NORMAL);
}

static void draw_pane_divider(int row, const char *opening, const char *closing)
{
    int left = treew >= 2 ? treew : 0;
    draw_horizontal_border(row, left, cols - left, opening, closing);
}

static void draw_pane_sides(void)
{
    if (copy_view || cols - treew < 2 || mainh < 1) return;
    terminal_accent();
    for (int row = chat_top; row < chat_top + mainh; row++) {
        terminal_move(row, treew);
        addstr("│");
        terminal_move(row, cols - 1);
        addstr("│");
    }
    attrset(A_NORMAL);
}

/* Include the topic divider when calculating the chat pane height. */
static int layout_topic(int draw)
{
    int width = cols - treew - (copy_view ? 0 : 2);
    if (tree_hidden || !curwin || curwin->type != W_CHANNEL || mainh < 1 || width < 1)
        return 0;

    const char *topic = curwin->topic[0] ? curwin->topic : "(no topic)";
    char *rows[MAXWRAPROWS];
    int count = 0;
    push_wrapped(rows, &count, MAXWRAPROWS, topic, width);

    int divider = mainh >= 3;
    int limit = mainh > 1 ? mainh - 1 - divider : 1;
    int left = treew + (copy_view ? 0 : 1);
    int height = count < limit ? count : limit;
    for (int row = 0; row < count; row++) {
        char *text = rows[count - 1 - row];
        if (draw && row < height) draw_irc_text(chat_top + row, left, text, width);
        free(text);
    }
    if (draw && divider) draw_pane_divider(chat_top + height, copy_view ? "─" : "├", copy_view ? "─" : "┤");
    return height + divider;
}

static void draw_main(void)
{
    int ww = cols - treew - (copy_view ? 0 : 2);
    int left = treew + (copy_view ? 0 : 1);

    if (curwin && mainh > 0 && ww > 0) {
        int header = layout_topic(1);
        int h = mainh - header;
        if (h == 0) return;
        long long need_ll = (long long)h + curwin->scroll;
        if (need_ll < 0) need_ll = 0;
        size_t need = (size_t)need_ll;
        size_t cap = size_add(need,
                              size_add(size_mul((size_t)curwin->nlines, 8), 64));
        char **rows = xalloc_array(cap, sizeof *rows);
        int nr = 0;
        int maxrows = need > INT_MAX ? INT_MAX : (int)need;
        for (int i = curwin->nlines - 1; i >= 0 && nr < maxrows; i--) {
            const ScrollLine *line = &curwin->lines[i];
            const char *text = line->text + (copy_view ? line->body_offset : 0);
            push_wrapped(rows, &nr, maxrows, text, ww);
        }
        if ((size_t)nr < need) {
            int maxscroll = nr - h;
            if (maxscroll < 0) maxscroll = 0;
            if (curwin->scroll > maxscroll) curwin->scroll = maxscroll;
        }
        for (int r = 0; r < h; r++) {
            long long idx = (long long)curwin->scroll + h - 1 - r;
            if (idx >= 0 && idx < nr && rows[idx])
                draw_irc_text(chat_top + header + r, left, rows[idx], ww);
        }
        for (int i = 0; i < nr; i++) free(rows[i]);
        free(rows);
    }
}

static void draw_status(void)
{
    status_minute = time(NULL) / 60;
    if (lines < 4) return;
    attrset(terminal_color ? A_BOLD : A_REVERSE);
    terminal_move(lines - 2, 0);
    terminal_repeat(' ', cols);
    if (saving && cols > 2) {
        terminal_move(lines - 2, 1);
        terminal_text("Save scrollback to file (Enter to save, Esc to cancel)", cols - 2);
    } else if (curwin) {
        char now[16], status[MAXLINE], umode[40];
        fmttime(now, sizeof now, "%H:%M");
        if (curwin->srv->umode[0])
            snprintf(umode, sizeof umode, "[%s]", curwin->srv->umode);
        else
            umode[0] = 0;
        int color_nick = colored_nicks && terminal_color;
        snprintf(status, sizeof status, "%s[%s] (%s%s%s@%s:%d%s)%s%s",
                 color_nick ? "\002" : "", now, color_nick ? "\00303" : "",
                 curwin->srv->nick, color_nick ? "\003" : "",
                 curwin->srv->host, curwin->srv->port,
                 curwin->srv->tls ? " [TLS]" : "",
                 umode[0] ? " " : "", umode);
        if (cols > 2) {
            if (color_nick) draw_irc_text(lines - 2, 1, status, cols - 2);
            else {
                terminal_move(lines - 2, 1);
                terminal_text(status, cols - 2);
            }
        }
    }
    attrset(A_NORMAL);
}

static void draw_input(void)
{
    if (lines < 4) return;
    terminal_move(lines - 1, 0);
    if (cols > 1) addstr("> ");
    const char *text = saving ? save_path : input;
    int pos = saving ? save_pos : input_pos;
    int start = 0;
    int x = 2;
    for (int i = 0; i < pos; ) {
        int width;
        size_t len = terminal_character(text + i, (size_t)(pos - i), &width);
        x += width;
        i += len ? (int)len : 1;
    }
    while (x >= cols && start < pos) {
        int width;
        size_t len = terminal_character(text + start, (size_t)(pos - start), &width);
        start += len ? (int)len : 1;
        x -= width;
    }
    terminal_text(text + start, cols - 3);
    clrtoeol();
    if (x >= cols) x = cols - 1;
    input_column = x;
}

static void update_startup_spinners(void)
{
    static const char frames[] = "|/-\\";
    char frame = 0;
    for (Server *s = servers; s; s = s->next) {
        int pending = s->connected
            ? s->next_autocommand || s->autojoin || s->pending_autojoin
            : (s->connecting || s->fd >= 0) && (s->autocommand || s->autojoin);
        if (pending && !frame) {
            struct timespec now;
            clock_gettime(CLOCK_MONOTONIC, &now);
            frame = frames[(now.tv_nsec / 125000000) % 4];
        }
        char next = pending ? frame : 0;
        if (s->startup_spinner != next) {
            s->startup_spinner = next;
            if (!tree_hidden && !copy_view) dirty |= DRAW_TREE;
        }
    }
}

static void redraw(void)
{
    update_startup_spinners();
    if (!dirty && !input_dirty) return;

    int full = dirty & DRAW_LAYOUT;
    if (full) {
        update_accent();
        erase();
        dirty |= DRAW_CONTENT;
        input_dirty = 1;
    }
    if (dirty & DRAW_TREE) draw_tree();
    if (dirty & DRAW_CHAT) {
        for (int row = chat_top; row < chat_top + mainh; row++)
            erase_columns(row, treew, cols - treew);
        if (full && chat_top > 1) draw_pane_divider(1, "┌", "┐");
        draw_pane_sides();
        draw_main();
        if (full && lines >= 4) draw_pane_divider(lines - 3, "└", "┘");
        draw_title();
    }
    if (dirty & DRAW_STATUS) draw_status();
    if (input_dirty) draw_input();
    if (lines >= 4) terminal_move(lines - 1, input_column);
    refresh();
    dirty = 0;
    input_dirty = 0;
}

static void check_resize(void)
{
    struct winsize size;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 &&
        size.ws_row && size.ws_col &&
        (lines != size.ws_row || cols != size.ws_col)) {
        if (resizeterm(size.ws_row, size.ws_col) == ERR) return;
        lines = size.ws_row;
        cols = size.ws_col;
        layout();
        dirty |= DRAW_LAYOUT;
    }
}

static void terminal_start(void)
{
    const char *term = getenv("TERM");
    if (!isatty(STDOUT_FILENO) || tcgetattr(STDIN_FILENO, &saved_terminal) < 0)
        fatal("a terminal is required");

#ifdef NCURSES_EXT_COLORS
    /* Use the original 38;2;R;G;B syntax. Some terminals misinterpret
     * the colon-separated RGB sequences emitted by xterm-direct. */
    if (term && (strncmp(term, "xterm", 5) == 0 || strstr(term, "256color") ||
                 strstr(term, "-direct"))) {
        screen = newterm("alacritty-direct", stdout, stdin);
        if (!screen) screen = newterm("xterm-direct", stdout, stdin);
    }
#endif
    if (!screen) screen = newterm(term, stdout, stdin);
    if (!screen) fatal("cannot initialize ncurses");
    terminal_active = 1;
    keypad(stdscr, TRUE);
    noecho();
    getmaxyx(stdscr, lines, cols);

    /* Keep the nonblocking byte decoder and existing control bindings. */
    struct termios mode = saved_terminal;
    mode.c_lflag &= ~(ICANON | ECHO | IEXTEN);
    mode.c_iflag &= ~(ICRNL | INLCR | IGNCR | ISTRIP | IXON | IXOFF);
#ifdef VDSUSP
    /* Allow Ctrl+Y to reach the key handler on terminals with delayed suspend. */
    mode.c_cc[VDSUSP] = _POSIX_VDISABLE;
#endif
    mode.c_cc[VMIN] = 0;
    mode.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSANOW, &mode) < 0)
        fatal("cannot configure terminal");
    terminal_color = term && strncmp(term, "vt", 2) != 0 &&
        has_colors() && start_color() == OK && use_default_colors() == OK;
    terminal_256_colors = terminal_color && COLORS >= 256 &&
        (strncmp(term, "xterm", 5) == 0 || strstr(term, "256color"));
    check_resize();
    layout();
}

/* Decode both normal and application cursor keys, including split reads. */
static void terminal_read_keys(void)
{
    static int state, number, parameters, modifier;
    static struct timespec last_escape;
    struct timespec now = {0};
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (state && (now.tv_sec - last_escape.tv_sec) * 1000LL +
                 (now.tv_nsec - last_escape.tv_nsec) / 1000000 >= 1000) {
        if (state == 1 && saving) handle_key(27);
        state = 0;
    }

    unsigned char bytes[256];
    ssize_t count = read(STDIN_FILENO, bytes, sizeof bytes);
    for (ssize_t i = 0; i < count && !quit_flag; i++) {
        int c = bytes[i];
        if (c == 27) {
            state = 1;
            last_escape = now;
            continue;
        }
        if (state == 1) {
            if (c == '[' || c == 'O') {
                state = c;
                number = parameters = 0;
                modifier = -1;
                continue;
            }
            state = 0;
        } else if (state) {
            if (c >= '0' && c <= '9') {
                if (!parameters && number < 100) number = number * 10 + c - '0';
                else if (modifier >= 0 && modifier < 100)
                    modifier = modifier * 10 + c - '0';
                continue;
            }
            if (c >= 0x20 && c <= 0x3f) {
                modifier = (!parameters && c == ';') ? 0 : -1;
                parameters = 1;
                continue;
            }
            int sequence = state;
            state = 0;
            if (sequence == 'O' && c == 'M') {
                handle_key('\n');
                continue;
            }
            if (sequence == '[' && c == '[') {
                state = -1; /* Linux console function-key prefix */
                continue;
            }
            if (sequence == -1) continue;
            int ctrl = sequence == '[' && modifier == 5;
            int ctrl_arrow = ctrl && number == 1;
            switch (c) {
            case 'A': c = ctrl_arrow ? 0x10 : KEY_UP; break;
            case 'B': c = ctrl_arrow ? 0x0e : KEY_DOWN; break;
            case 'C': c = ctrl_arrow ? KEY_WORD_RIGHT : KEY_RIGHT; break;
            case 'D': c = ctrl_arrow ? KEY_WORD_LEFT : KEY_LEFT; break;
            case 'H': c = KEY_HOME; break;
            case 'F': c = KEY_END; break;
            case '~':
                switch (number) {
                case 1: case 7: c = KEY_HOME; break;
                case 3: c = KEY_DELETE; break;
                case 4: case 8: c = KEY_END; break;
                case 5: c = ctrl ? KEY_TREE_UP : KEY_PPAGE; break;
                case 6: c = ctrl ? KEY_TREE_DOWN : KEY_NPAGE; break;
                default: continue;
                }
                break;
            default: continue;
            }
        }
        handle_key(c);
    }
}

/* ------------------------------------------------------------------ */
/* main                                                                */

static void on_signal(int sig)
{
    if (sig == SIGTERM) quit_flag = 1;
}

static void print_usage(FILE *out, const char *program)
{
    fprintf(out, "usage: %s [-h|--help] [-v|--version] [-s|--silent] "
                 "[-C|--colored] [-c|--color RRGGBB] [--scrollback LINES] [--history] [--log N]"
#ifdef WITH_FUN
                 " [--scripts DIR]"
#endif
                 " [config]\n", program);
}

int main(int argc, char **argv)
{
    const char *path = NULL;
    int options = 1;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (options && strcmp(arg, "--") == 0) {
            options = 0;
        } else if (options && (strcmp(arg, "-v") == 0 || strcmp(arg, "--version") == 0)) {
            puts("irc9 " IRC9_VERSION);
            return 0;
        } else if (options && (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0)) {
            puts("irc9 " IRC9_VERSION);
            print_usage(stdout, argv[0]);
            return 0;
        } else if (options && (strcmp(arg, "-s") == 0 || strcmp(arg, "--silent") == 0)) {
            silent = 1;
        } else if (options && (strcmp(arg, "-C") == 0 || strcmp(arg, "--colored") == 0)) {
            colored_nicks = 1;
        } else if (options && (strcmp(arg, "-c") == 0 || strcmp(arg, "--color") == 0)) {
            if (++i == argc || !valid_accent_color(argv[i])) {
                fprintf(stderr, "irc9: %s requires a six-digit hexadecimal color (RRGGBB)\n", arg);
                return 1;
            }
            accent_color = strtol(argv[i], NULL, 16);
        } else if (options && strcmp(arg, "--history") == 0) {
            history_enabled = 1;
#ifdef WITH_FUN
        } else if (options && strcmp(arg, "--scripts") == 0) {
            if (++i == argc || !*argv[i] || strcmp(argv[i], "--") == 0) {
                fprintf(stderr, "irc9: --scripts requires a directory path\n");
                return 1;
            }
            scripts_dir = argv[i];
#endif
        } else if (options && (strcmp(arg, "--scrollback") == 0 || strcmp(arg, "--log") == 0)) {
            int limit = parse_scrollback_limit(++i < argc ? argv[i] : NULL);
            if (!limit) {
                fprintf(stderr, "irc9: %s requires a line count from 1 to %d\n",
                        arg, INT_MAX / MAXWRAPROWS);
                return 1;
            }
            if (strcmp(arg, "--log") == 0) log_limit = limit;
            else scrollback_limit = limit;
        } else if (!path && (!options || arg[0] != '-' || arg[1] == 0)) {
            path = arg;
        } else {
            print_usage(stderr, argv[0]);
            return 1;
        }
    }
    char default_config[PATH_MAX];
    if (!path) {
        if (user_file_path(default_config, sizeof default_config, "config", ".irc9rc") < 0)
            return 1;
        path = default_config;
    }

    create_user_dirs();
    if (log_limit) init_conversation_cache();
    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    setlocale(LC_ALL, "");

    load_config(path);
    if (history_enabled) history_load();

#ifdef USE_OPENSSL
    tls_ctx = SSL_CTX_new(TLS_client_method());
    if (tls_ctx) {
        static const char *const cas[] = {
            "/etc/ssl/cert.pem",
            "/etc/ssl/certs/ca-certificates.crt",
            "/etc/pki/tls/certs/ca-bundle.crt",
            NULL
        };
        const char *ca = NULL;
        for (int i = 0; cas[i]; i++)
            if (access(cas[i], R_OK) == 0) { ca = cas[i]; break; }
        if (ca && SSL_CTX_load_verify_locations(tls_ctx, ca, NULL) == 1) {
            SSL_CTX_set_verify(tls_ctx, SSL_VERIFY_PEER, NULL);
            tls_verify = 1;
        } else {
            SSL_CTX_set_verify(tls_ctx, SSL_VERIFY_NONE, NULL);
        }
    } else {
        fprintf(stderr, "irc9: TLS unavailable (OpenSSL init failed)\n");
    }
#endif

    if (pipe(connect_pipe) != 0) {
        fprintf(stderr, "irc9: cannot create connection pipe: %s\n", strerror(errno));
        return 1;
    }
    int fl = fcntl(connect_pipe[0], F_GETFL, 0);
    fcntl(connect_pipe[0], F_SETFL, fl | O_NONBLOCK);

    terminal_start();
    curwin = servers->windows;
    redraw();

    while (!quit_flag) {
        check_day_change(time(NULL));
        terminal_read_keys();
        if (quit_flag) break;

        handle_connect_results();
        check_resize();

        time_t now = time(NULL);
        for (Server *s = servers; s; s = s->next) {
            if (s->fd < 0 && !s->connecting && now >= s->retry_at)
                connect_server(s);
            run_pending_autocommands(s);
            if (quit_flag) break;
            send_autojoin(s);
            run_pending_autojoin_commands(s);
            apply_startup_sticky(s);
        }

        if (quit_flag) break;

        struct pollfd fds[64];
        Server *owner[64];
        int nf = 0;
        for (Server *s = servers; s && nf < 64; s = s->next) {
            if (s->fd < 0) continue;
            fds[nf].fd = s->fd;
            fds[nf].events = POLLIN;
            fds[nf].revents = 0;
            owner[nf] = s;
            nf++;
        }
        poll(fds, (nfds_t)nf, 50);
        check_day_change(time(NULL));

        for (int i = 0; i < nf; i++)
            if (fds[i].revents & (POLLIN | POLLHUP | POLLERR))
                read_server(owner[i]);

        if (!saving && now / 60 != status_minute) dirty |= DRAW_STATUS;
        redraw();
    }

    terminal_finish();

#ifdef USE_OPENSSL
    /* A worker may still be using the SSL_CTX; leave it to process exit. */
    int pending = 0;
    for (Server *s = servers; s; s = s->next)
        if (s->connecting) pending = 1;
#endif

    if (cache_lock >= 0) close(cache_lock);
    free(cache_lines);

    for (Server *s = servers; s; ) {
        Server *sn = s->next;
        for (Window *w = s->windows; w; ) {
            Window *wn = w->next;
            for (int i = 0; i < w->nlines; i++) free(w->lines[i].text);
            free(w->lines);
            for (Member *m = w->members; m; ) {
                Member *mn = m->next; free(m); m = mn;
            }
            free(w);
            w = wn;
        }
#ifdef USE_OPENSSL
        if (s->ssl) SSL_free(s->ssl);
#endif
        if (s->fd >= 0) close(s->fd);
        free_autojoin(&s->autojoin);
        free_autojoin(&s->pending_autojoin);
        free(s->name);
        free(s->autocommand);
        free(s->startup_sticky);
        while (s->blacklist) {
            BlacklistedNick *entry = s->blacklist;
            s->blacklist = entry->next;
            free(entry);
        }
        while (s->active_nicks) {
            ActiveNick *entry = s->active_nicks;
            s->active_nicks = entry->next;
            free(entry);
        }
        free(s);
        s = sn;
    }
#ifdef USE_OPENSSL
    if (tls_ctx && !pending) SSL_CTX_free(tls_ctx);
#endif
    while (command_aliases) {
        CommandAlias *alias = command_aliases;
        command_aliases = alias->next;
        free(alias->name);
        free(alias->command);
        free(alias);
    }
    close(connect_pipe[0]);
    close(connect_pipe[1]);
    return 0;
}
