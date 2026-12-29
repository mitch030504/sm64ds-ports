/* port/x86/title.h -- included by two.h: the title on two screens is Tango's own, as on one: his page, 4:3, on the lower screen, his logo on his wall on the first.
   Everything else keeps the DS's two screens: his setting OneScreenMenus is on in the title only. What is needed for it is looked up by name while it runs, not in hooks.txt: a line more there
   and every player's device translates the whole game anew. Something missing: the title is the DS's own. */
static struct { u32 one, menus, scene, shape, layout, art; int is, on, w, h; u32 at; i32 room, pw, ph, made; } g_title;

static u32 loads_from(u32 f, u32 k) { return f && L8(f + k) == 0xA1 ? L32(f + k + 1) : 0; }      /* mov eax, [address] */
void two_start(void)                                        /* before the program's first instruction: how it opens its window hangs on the setting */
{
    const char *e = getenv("SM64DS_ONE_SCREEN_MENUS");
    if (!e || strcmp(e, "0")) return;                       /* Game.java: there are two screens */
    g_title.one = loads_from(x86_named("_host_setting_one_screen_menus"), 0);             /* what the two functions remember of the setting */
    g_title.menus = loads_from(x86_named("?menu_enable@?A0xe42feece@@YAHH@Z"), 0x2B);
    g_title.scene = x86_named("_port_scene_live_id"); g_title.shape = x86_named("?configure_aspect@ntr@@YAXNH@Z"); g_title.art = x86_named("_menu_hostimg_scaled");
    g_title.layout = x86_named("?port_crossing_scene_layout@@YAXH@Z");
    if (!g_title.one || !g_title.menus || !g_title.scene || !g_title.shape || !g_title.layout || !g_title.art) { fprintf(stderr, "[title] not the release this is made for: the DS's own title\n"); return; }
    g_title.is = 1; S32(g_title.one, 1); S32(g_title.menus, 1);
}
static void title_shape(Cpu *c, double wide)
{
    u32 a[3]; memcpy(a, &wide, 8); a[2] = L32(AT_wide + 4) / 192;                        /* rows: 192 times the program's own scale */
    x86_call(c, g_title.shape, 3, a);
}
static int title_tick(Cpu *c)                               /* 1: this picture is the title, and there is a second screen for its page */
{
    if (!g_title.is) return 0;
    const i32 scene = (i32)CALL(c, g_title.scene); const int title = scene == 1, new = title != (int)L32(g_title.one);
    S32(g_title.one, title); S32(g_title.menus, title);
    const int on = title && second_there(), w = (i32)L32(AT_wide), h = (i32)L32(AT_wide + 4), narrow = w * 3 == h * 4;
    if (h < 192) return 0;
    /* shortcut: 4:3 picked in the title's own settings looks like ours and counts from the next start; read the setting itself if anybody misses it */
    if (on && !narrow) { g_title.w = w; g_title.h = h; title_shape(c, 4.0 / 3); }
    if (!on && g_title.on && narrow && g_title.w) title_shape(c, (double)g_title.w / g_title.h);
    if (!on) g_title.w = 0;
    if (new && scene >= 0) CALL(c, g_title.layout, (u32)scene);                          /* back from the Rec Room or a level: it was decided before the setting was back */
    return g_title.on = on;
}
static u32 title_over(u32 to, u32 px, u32 most)                   /* 0xAARRGGBB over a point, at most so strong (256) */
{
    const u32 a = (px >> 24) * most / 255, b = 256 - a;
    return 0xFF000000u | (((px & 0xFF00FF) * a + (to & 0xFF00FF) * b) >> 8 & 0xFF00FF) | (((px & 0xFF00) * a + (to & 0xFF00) * b) >> 8 & 0xFF00);
}
static void title_wall(Cpu *c, i32 w, i32 h)                /* as in the title's opening, where the logo is alone on it; the numbers are measured there */
{
    enum { LOGO = 1, PATTERN = 7 };
    if (g_title.made && g_title.pw == w && g_title.ph == h) return;
    if (g_title.room < w * h * 8) { g_title.at = win_alloc(0, (u32)(w * h * 8), 0x3000, 4); g_title.room = g_title.at ? w * h * 8 : 0; }          /* shortcut: the smaller one stays; screens change seldom */
    if (!g_title.at) return;                                /* the wall, and after it as much black */
    if (g_title.pw != w || g_title.ph != h) memset(AT(g_title.at + (u32)(w * h * 4)), 0, 4 * (size_t)w * (size_t)h);
    g_title.pw = w; g_title.ph = h;
    u32 *const to = (u32 *)(void *)AT(g_title.at);
    const i32 tw = h / 3, th = tw * 730 / 410, lw = low(h * 9 / 8, w * 9 / 10), lh = lw * 508 / 1000, x0 = (w - lw) / 2, y0 = h * 45 / 100 - lh / 2;
    const u32 tile = CALL(c, g_title.art, PATTERN, (u32)tw, (u32)th);
    for (i32 y = 0; y < h; ++y) {
        const u32 wall = (u32)(98 + 66 * y / h) << 16 | (u32)(122 + 106 * y / h) << 8 | 255;
        for (i32 x = 0; x < w; ++x) to[y * w + x] = tile ? title_over(wall, L32(tile + 4 * (u32)((y + th / 10) % th * tw + (x + tw / 11) % tw)), 222) : wall;
    }
    const u32 logo = CALL(c, g_title.art, LOGO, (u32)lw, (u32)lh);                       /* after the tile: his function may give the first one's place away */
    for (i32 y = 0; logo && y < lh; ++y) for (i32 x = 0; x < lw; ++x) { u32 *const p = to + (y0 + y) * w + x0 + x; *p = title_over(*p, L32(logo + 4 * (u32)(y * lw + x)), 256); }
    g_title.made = tile && logo;                            /* he reads his pictures in the background: again until both are there */
}
static int title_shown(Cpu *c, u32 px, i32 stride, i32 w, i32 h, const i32 dst[4])      /* the finished page: 1, both screens have their picture */
{
    static const float all[6] = {0, 1, 0, 1, 0, 1}; static const int none[4] = {-2, -2, 1, 1};
    if (!g_title.on || w * 3 != h * 4) return 0;
    second_cut(dst, none, all);                             /* the lower screen is the whole page, the first one has nothing to touch */
    second_show((const u32 *)(const void *)AT(px), stride, w, h);
    int sw, sh; pic_window(&sw, &sh);
    if (sw < 1 || sh < 1) return 0;
    const i32 ph = low(sh, 720), pw = sw * ph / sh; const int full[4] = {0, 0, sw, sh};
    title_wall(c, pw, ph);
    if (!g_title.at) return 0;
    u32 light = 0;                                          /* black before the start and between pages: so is the wall */
    for (i32 k = 0; k < 16; ++k) light |= L32(px + 4 * (u32)((k / 4 * 2 + 1) * h / 8 * stride + (k % 4 * 2 + 1) * w / 8)) & 0xF0F0F0;
    host_show(light ? g_title.at : g_title.at + (u32)(pw * ph * 4), (u32)pw, (u32)ph, pw * 4, full);
    return 1;
}
