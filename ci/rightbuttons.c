#define _GNU_SOURCE
#include <dlfcn.h>
#include <link.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>

typedef struct { double x, y, w, h; } RectF;
typedef struct { int x, y, w, h; } Rect;

static int g_debug;

static void dbg(const char *msg)
{
    if (g_debug)
        fprintf(stderr, "[rightbuttons] %s\n", msg);
}

/* ---------- toolkit WindowHeader::layout interposition ---------- */

static void *(*p_theme_current)(void);
static void (*p_setGeometry)(void *, const RectF *);
static void (*p_orig_layout)(void *);
static int g_layout_checked;
static int g_layout_supported = 1;

void rightbuttons_window_header_layout(void *self) __asm__("_ZN8cutefish2ui12WindowHeader6layoutEv");

static double rd_double(const void *base, size_t off)
{
    double v;
    memcpy(&v, (const char *)base + off, sizeof(v));
    return v;
}
static void wr_double(void *base, size_t off, double v)
{
    memcpy((char *)base + off, &v, sizeof(v));
}
static void *rd_ptr(const void *base, size_t off)
{
    void *v;
    memcpy(&v, (const char *)base + off, sizeof(v));
    return v;
}
static void wr_ptr(void *base, size_t off, void *v)
{
    memcpy((char *)base + off, &v, sizeof(v));
}
static unsigned char rd_bool(const void *base, size_t off)
{
    return *(const unsigned char *)((const char *)base + off);
}
static void wr_bool(void *base, size_t off, unsigned char v)
{
    *(unsigned char *)((char *)base + off) = v;
}

static int resolve_toolkit(void)
{
    if (!p_theme_current)
        p_theme_current = (void *(*)(void))dlsym(RTLD_DEFAULT, "_ZN8cutefish2ui5Theme7currentEv");
    if (!p_setGeometry)
        p_setGeometry = (void (*)(void *, const RectF *))dlsym(RTLD_DEFAULT, "_ZN8cutefish2ui4View11setGeometryERKNS0_5RectFE");
    if (!p_theme_current || !p_setGeometry)
        return 0;

    if (!g_layout_checked) {
        g_layout_checked = 1;
        p_orig_layout = (void (*)(void *))dlsym(RTLD_NEXT, "_ZN8cutefish2ui12WindowHeader6layoutEv");
        /* The field offsets below belong to the installed b7f50cf build. If a
         * toolkit update changes layout(), leave its own layout alone. */
        static const unsigned char expect[] = {
            0xf3,0x0f,0x1e,0xfa,0x41,0x55,0x41,0x54,0x55,0x53,0x48,0x83,0xec,0x78,0x64,0x48
        };
        if (p_orig_layout && p_orig_layout != rightbuttons_window_header_layout)
            g_layout_supported = memcmp((const void *)p_orig_layout, expect, sizeof(expect)) == 0;
        else
            p_orig_layout = 0;
        if (g_debug) {
            char buf[160];
            snprintf(buf, sizeof(buf), "toolkit layout original=%p supported=%d",
                     (void *)p_orig_layout, g_layout_supported);
            dbg(buf);
        }
    }
    return 1;
}

/* Offsets from libcutefish-toolkit.so.1.0 (installed b7f50cf build). */
#define WH_GEOM_WIDTH   0x98
#define WH_GEOM_HEIGHT  0xa0
#define WH_VISIBLE      0x128
#define WH_BUTTON_MARGIN 0x198
#define WH_CENTERED     0x1a0
#define WH_BUTTON_SIZE  0x1a8
#define WH_UNDER_BUTTONS 0x1b0
#define WH_CLOSE_ONLY   0x1b1
#define WH_LEADING_INSET 0x1b8
#define WH_CONTENT      0x1c0
#define WH_ZONE         0x1c8
#define WH_CLOSE        0x1d0
#define WH_MINIMIZE     0x1d8
#define WH_MAXIMIZE     0x1e0
#define THEME_COLORED   0xc9

#define K_BUTTON 22.0
#define K_SPACING 6.0
#define K_COLORED_SPACING 1.0
#define K_SLOT 32.0
#define K_DIALOG_CLOSE_INSET 10.0


void rightbuttons_window_header_layout(void *self)
{
    if (!resolve_toolkit())
        return;
    if (!g_layout_supported) {
        if (p_orig_layout)
            p_orig_layout(self);
        return;
    }

    void *theme = p_theme_current();
    int colored = theme && (rd_bool(theme, THEME_COLORED) != 0);
    int closeOnly = rd_bool(self, WH_CLOSE_ONLY) != 0;
    int centered = rd_bool(self, WH_CENTERED) != 0;
    double margin = rd_double(self, WH_BUTTON_MARGIN);
    double buttonSize = rd_double(self, WH_BUTTON_SIZE);
    double width = rd_double(self, WH_GEOM_WIDTH);
    double height = rd_double(self, WH_GEOM_HEIGHT);

    double size = (closeOnly || colored) ? K_BUTTON : buttonSize;
    double slotInset = (K_SLOT - size) / 2.0;
    double top = centered ? floor((height - size) / 2.0) : margin + slotInset;
    double spacing = colored ? K_COLORED_SPACING : K_SPACING;

    void *buttons[3] = {
        rd_ptr(self, WH_CLOSE),
        rd_ptr(self, WH_MINIMIZE),
        rd_ptr(self, WH_MAXIMIZE),
    };
    int visible[3] = {0, 0, 0};
    double row = 0.0;
    for (int i = 0; i < 3; ++i) {
        if (buttons[i] && rd_bool(buttons[i], WH_VISIBLE)) {
            visible[i] = 1;
            row += (row > 0.0 ? spacing : 0.0) + size;
        }
    }

    double marginX = floor(margin + 0.5) + slotInset;
    double rowX;
    double reserved;
    if (closeOnly) {
        rowX = width - K_DIALOG_CLOSE_INSET - row;
        top = K_DIALOG_CLOSE_INSET;
        reserved = K_DIALOG_CLOSE_INSET + row + spacing;
    } else {
        rowX = width - marginX - row;
        reserved = marginX + row + spacing;
    }
    if (rowX < 0.0)
        rowX = 0.0;

    void *zone = rd_ptr(self, WH_ZONE);
    RectF zoneRect = { rowX, top, row, size };
    if (zone)
        p_setGeometry(zone, &zoneRect);

    /* Close sits at the right edge, minimize and maximize to its left. */
    double x = row - size;
    for (int i = 0; i < 3; ++i) {
        if (!visible[i])
            continue;
        RectF buttonRect = { x, 0.0, size, size };
        p_setGeometry(buttons[i], &buttonRect);
        x -= size + spacing;
    }

    wr_double(self, WH_LEADING_INSET, reserved);

    void *content = rd_ptr(self, WH_CONTENT);
    if (!content)
        return;
    /* Keep the right side clear even for headers that normally let their
     * content run under the controls: their right-aligned tools would
     * otherwise sit beneath the moved buttons. */
    double contentWidth = width - reserved;
    if (contentWidth < 0.0)
        contentWidth = 0.0;
    RectF contentRect = { 0.0, 0.0, contentWidth, height };
    p_setGeometry(content, &contentRect);
}

/* ---------- cutefish-services GTK button layout patch ---------- */

static int replace_literal_in_mapping(void *at, const char *perms,
                                      const char *from, const char *to, size_t n)
{
    if (memcmp(at, from, n) != 0)
        return 0;
    long page = sysconf(_SC_PAGESIZE);
    if (page <= 0)
        page = 4096;
    uintptr_t start = (uintptr_t)at & ~((uintptr_t)page - 1);
    uintptr_t end = ((uintptr_t)at + n + (uintptr_t)page - 1) & ~((uintptr_t)page - 1);
    int prot = PROT_READ;
    if (strchr(perms, 'w'))
        prot |= PROT_WRITE;
    if (strchr(perms, 'x'))
        prot |= PROT_EXEC;
    if (mprotect((void *)start, end - start, prot | PROT_WRITE) != 0)
        return 0;
    memcpy(at, to, n);
    __builtin___clear_cache((char *)at, (char *)at + n);
    return mprotect((void *)start, end - start, prot) == 0;
}

/* cutefish-services rewrites ~/.config/gtk-3.0/settings.ini and the
 * org.gnome.desktop.wm.preferences button-layout whenever appearance changes.
 * Both use one hardcoded string, "close,minimize,maximize:" (24 bytes). The
 * right-side layout ":minimize,maximize,close" is the same length, so patch
 * the literal in memory. The shim is already preloaded into that process. */
static void patch_cutefish_services_if_needed(void)
{
    char exe[1024];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n <= 0)
        return;
    exe[n] = '\0';
    const char *base = strrchr(exe, '/');
    base = base ? base + 1 : exe;
    if (strcmp(base, "cutefish-services") != 0)
        return;

    FILE *maps = fopen("/proc/self/maps", "r");
    if (!maps)
        return;
    static const char from[] = "close,minimize,maximize:";
    static const char to[]   = ":minimize,maximize,close";
    char line[512];
    int patched = 0;
    while (!patched && fgets(line, sizeof(line), maps)) {
        unsigned long lo, hi;
        char perms[8];
        char path[256];
        path[0] = '\0';
        if (sscanf(line, "%lx-%lx %7s %*s %*s %*s %255[^\n]",
                   &lo, &hi, perms, path) < 3)
            continue;
        if (perms[0] != 'r' || !strstr(path, "cutefish-services"))
            continue;
        const unsigned char *p = (const unsigned char *)(uintptr_t)lo;
        size_t len = (size_t)(hi - lo);
        for (size_t i = 0; i + sizeof(from) - 1 <= len; ++i) {
            if (memcmp(p + i, from, sizeof(from) - 1) == 0) {
                if (replace_literal_in_mapping((void *)(p + i), perms, from, to,
                                               sizeof(from) - 1)) {
                    patched = 1;
                    dbg("cutefish-services GTK button layout patched");
                }
                break;
            }
        }
    }
    fclose(maps);
    if (g_debug && !patched)
        dbg("cutefish-services GTK button layout literal not found");
}

/* ---------- compositor Decoration layout patch ---------- */

static uintptr_t g_comp_base;
static int g_comp_patch_layout;
static int g_comp_patch_caption;

#define COMP_TITLEBAR_RECT 0x3a1c20UL
#define COMP_CAPTION_AREA  0x3a1de0UL
#define COMP_LAYOUT        0x3a1e50UL
#define COMP_MENUBAR_UPDATE_GEOMETRY 0x5cab60UL

typedef Rect (*titlebar_fn)(void *);
static titlebar_fn g_orig_titlebar;

static Rect comp_titlebar(void *self)
{
    if (!g_orig_titlebar)
        g_orig_titlebar = (titlebar_fn)(g_comp_base + COMP_TITLEBAR_RECT);
    return g_orig_titlebar(self);
}

static void comp_layout_replacement(void *self)
{
    static int logged;
    if (g_debug && !logged) {
        logged = 1;
        dbg("decoration layout applied");
    }
    Rect tb = comp_titlebar(self);
    void *theme = rd_ptr(self, 0x20);
    if (!theme)
        return;
    int buttonSize;
    int buttonSpacing;
    int buttonsMargin;
    memcpy(&buttonSize, (const char *)theme + 0x14, sizeof(int));
    memcpy(&buttonSpacing, (const char *)theme + 0x18, sizeof(int));
    memcpy(&buttonsMargin, (const char *)theme + 0x1c, sizeof(int));

    int top = tb.y + (tb.h > buttonSize ? (tb.h - buttonSize) / 2 : 0);
    int x = tb.x + tb.w - buttonsMargin - buttonSize;
    unsigned char *begin = (unsigned char *)rd_ptr(self, 0x30);
    unsigned char *end = (unsigned char *)rd_ptr(self, 0x38);
    if (!begin)
        return;
    int n = 0;
    for (unsigned char *p = begin; p < end; p += 0x18) {
        int *rect = (int *)(p + 4);
        rect[0] = x;
        rect[1] = top;
        rect[2] = buttonSize;
        rect[3] = buttonSize;
        if (g_debug && n < 3) {
            char buf[180];
            snprintf(buf, sizeof(buf), "button %d rect=(%d,%d %dx%d) bar=(%d,%d %dx%d)",
                     n, rect[0], rect[1], rect[2], rect[3], tb.x, tb.y, tb.w, tb.h);
            dbg(buf);
        }
        ++n;
        x -= buttonSize + buttonSpacing;
    }
}

static Rect comp_caption_area_replacement(void *self)
{
    static int logged;
    if (g_debug && !logged) {
        logged = 1;
        dbg("decoration caption area applied");
    }
    Rect tb = comp_titlebar(self);
    Rect out = { 0, 0, 0, 0 };
    void *theme = rd_ptr(self, 0x20);
    if (!theme)
        return out;
    int captionMargin;
    memcpy(&captionMargin, (const char *)theme + 0x20, sizeof(int));

    unsigned char *begin = (unsigned char *)rd_ptr(self, 0x30);
    unsigned char *end = (unsigned char *)rd_ptr(self, 0x38);
    int left = tb.x + captionMargin;
    int right;
    if (!begin || begin == end) {
        right = tb.x + tb.w - captionMargin;
    } else {
        int minx = 0x7fffffff;
        for (unsigned char *p = begin; p < end; p += 0x18) {
            int *rect = (int *)(p + 4);
            if (rect[0] < minx)
                minx = rect[0];
        }
        right = minx - captionMargin;
    }
    int w = right - left;
    if (w < 0)
        w = 0;
    out.x = left;
    out.y = tb.y;
    out.w = w;
    out.h = tb.h;
    return out;
}

/* Keep MenuBarWindow unshown: its ShellWindow keeps an empty geometry, so
 * ShellWindow::show() returns early, and no top exclusive zone is registered. */
static void comp_menubar_update_geometry_noop(void *self)
{
    (void)self;
    static int logged;
    if (g_debug && !logged) {
        logged = 1;
        dbg("menubar updateGeometry suppressed");
    }
}

static int find_main_base(struct dl_phdr_info *info, size_t size, void *data)
{
    (void)size;
    if (info->dlpi_name && info->dlpi_name[0] == '\0') {
        *(uintptr_t *)data = (uintptr_t)info->dlpi_addr;
        return 1;
    }
    return 0;
}

static void patch_jump16(void *at, void *target)
{
    unsigned char *p = (unsigned char *)at;
    /* Keep the endbr64 at entry, then movabs rax,target; jmp rax. */
    p[0] = 0xf3; p[1] = 0x0f; p[2] = 0x1e; p[3] = 0xfa;
    p[4] = 0x48; p[5] = 0xb8;
    uint64_t t = (uint64_t)(uintptr_t)target;
    memcpy(p + 6, &t, 8);
    p[14] = 0xff; p[15] = 0xe0;
}

static int patch_comp_function(uintptr_t address, const unsigned char *expect,
                               size_t expectLen, void *replacement)
{
    unsigned char *at = (unsigned char *)address;
    if (expectLen && memcmp(at, expect, expectLen) != 0)
        return -1;
    long page = sysconf(_SC_PAGESIZE);
    if (page <= 0)
        page = 4096;
    uintptr_t start = address & ~((uintptr_t)page - 1);
    size_t len = 16 + (address - start);
    if (mprotect((void *)start, len, PROT_READ | PROT_WRITE | PROT_EXEC) != 0)
        return -2;
    patch_jump16(at, replacement);
    __builtin___clear_cache((char *)start, (char *)start + len);
    if (mprotect((void *)start, len, PROT_READ | PROT_EXEC) != 0)
        return -3;
    return 0;
}

static void patch_compositor_if_needed(void)
{
    char exe[1024];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n <= 0)
        return;
    exe[n] = '\0';
    const char *base = strrchr(exe, '/');
    base = base ? base + 1 : exe;
    if (strcmp(base, "cutefish-compositor") != 0)
        return;

    uintptr_t baseAddr = 0;
    dl_iterate_phdr(find_main_base, &baseAddr);
    if (!baseAddr)
        return;
    g_comp_base = baseAddr;

    static const unsigned char expectLayout[] = { 0xf3,0x0f,0x1e,0xfa,0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54 };
    static const unsigned char expectCaption[] = { 0xf3,0x0f,0x1e,0xfa,0x41,0x55,0x41,0x54,0x55,0x48,0x89,0xfd };
    static const unsigned char expectMenuBar[] = { 0xf3,0x0f,0x1e,0xfa,0x41,0x54,0x55,0x53,0x48,0x83,0xec,0x40,0x64,0x48,0x8b,0x1c };
    int r1 = patch_comp_function(baseAddr + COMP_LAYOUT, expectLayout, sizeof(expectLayout),
                                 (void *)comp_layout_replacement);
    int r2 = patch_comp_function(baseAddr + COMP_CAPTION_AREA, expectCaption, sizeof(expectCaption),
                                 (void *)comp_caption_area_replacement);
    int r3 = patch_comp_function(baseAddr + COMP_MENUBAR_UPDATE_GEOMETRY, expectMenuBar, sizeof(expectMenuBar),
                                 (void *)comp_menubar_update_geometry_noop);
    g_comp_patch_layout = (r1 == 0);
    g_comp_patch_caption = (r2 == 0);
    if (g_debug) {
        char buf[200];
        snprintf(buf, sizeof(buf), "compositor base=%p layout=%d caption=%d menubar=%d",
                 (void *)baseAddr, r1, r2, r3);
        dbg(buf);
    }
}

__attribute__((constructor)) static void rightbuttons_init(void)
{
    g_debug = getenv("CUTEFISH_RIGHT_BUTTONS_DEBUG") != NULL;
    patch_cutefish_services_if_needed();
    patch_compositor_if_needed();
}
