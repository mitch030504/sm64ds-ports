/* port/ios/test/own.c -- a small Windows program of our own that takes the game's place in tests, where the game may not go: translated by the same x86c.py, on the same win*.c, host.c and picture.c.
   It checks itself, writes save/own.txt ("ok" or what was wrong), then shows what is pressed and plays a tone. Built by own.sh. No C library. */
#include <windows.h>
#include <mmsystem.h>
#include <xinput.h>

static char g_say[4096]; static int g_said, g_bad;
static void add(const char *s) { while (*s && g_said < (int)sizeof g_say - 1) g_say[g_said++] = *s++; }
static void number(int n) { char b[12]; int k = 11; b[k] = 0; if (n < 0) { add("-"); n = -n; } do b[--k] = (char)('0' + n % 10); while (n /= 10); add(b + k); }
static void check(const char *what, int got, int want) { add(what); if (got == want) add(": ok\r\n"); else { ++g_bad; add(": WRONG, "); number(got); add(" and not "); number(want); add("\r\n"); } }
static void keep(const char *name)
{
    DWORD n; const HANDLE f = CreateFileA(name, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(f, g_say, (DWORD)g_said, &n, NULL); CloseHandle(f);
}

/* ---- threads: a lock, an event, a semaphore, a counter without a lock */
static CRITICAL_SECTION g_cs; static HANDLE g_go, g_sem; static int g_sum; static volatile LONG g_free;
static DWORD WINAPI adder(void *x)
{
    WaitForSingleObject(g_go, INFINITE);
    for (int i = 0; i < 20000; ++i) { EnterCriticalSection(&g_cs); g_sum += (int)(INT_PTR)x; LeaveCriticalSection(&g_cs); InterlockedIncrement(&g_free); }
    ReleaseSemaphore(g_sem, 1, NULL);
    return (DWORD)(INT_PTR)x;
}
static void threads(void)
{
    HANDLE t[4]; DWORD code = 0, all = 0;
    InitializeCriticalSection(&g_cs); g_go = CreateEventA(NULL, TRUE, FALSE, NULL); g_sem = CreateSemaphoreA(NULL, 0, 4, NULL);
    for (int i = 0; i < 4; ++i) t[i] = CreateThread(NULL, 0, adder, (void *)(INT_PTR)(i + 1), 0, NULL);
    check("nobody through a closed gate", (int)WaitForSingleObject(g_sem, 30), WAIT_TIMEOUT);
    SetEvent(g_go);
    for (int i = 0; i < 4; ++i) check("a thread's sign", (int)WaitForSingleObject(g_sem, 20000), WAIT_OBJECT_0);
    check("all threads ended", (int)WaitForMultipleObjects(4, t, TRUE, 20000), WAIT_OBJECT_0);
    for (int i = 0; i < 4; ++i) { GetExitCodeThread(t[i], &code); all += code; CloseHandle(t[i]); }
    check("what they returned", (int)all, 10); check("sum with a lock", g_sum, 200000); check("sum without", (int)g_free, 80000);
}
/* ---- fibers, as the game has one for every one of the DS's threads */
static void *g_main, *g_fiber[8]; static int g_turns; static double g_part[8];
static void WINAPI turn(void *x) { const int k = (int)(INT_PTR)x; double v = k + .5; for (;;) { v = v * 1.5 + 1; g_part[k] = v; ++g_turns; SwitchToFiber(g_main); } }
static void fibers(void)
{
    g_main = ConvertThreadToFiber(NULL);
    for (int k = 0; k < 8; ++k) g_fiber[k] = CreateFiber(65536, turn, (void *)(INT_PTR)k);
    double here = 1; int bad = 0;
    for (int i = 0; i < 1000; ++i) { for (int k = 0; k < 8; ++k) SwitchToFiber(g_fiber[k]); here = here * .5 + 1; if (i == 9) for (int k = 0; k < 8; ++k) { double v = k + .5; for (int j = 0; j < 10; ++j) v = v * 1.5 + 1; bad += v != g_part[k]; } if (i == 9) for (int k = 0; k < 8; ++k) DeleteFiber(g_fiber[k]), g_fiber[k] = CreateFiber(65536, turn, (void *)(INT_PTR)k); }
    check("turns of 8 fibers", g_turns, 8000); check("their numbers", bad, 0); check("mine meanwhile", (int)(here * 1000), 2000);
}
/* ---- pages: a change of a neighbour's protection, what was given back is zero, what was written to is known */
static void pages(void)
{
    unsigned char *const m = VirtualAlloc(NULL, 1 << 20, MEM_RESERVE, PAGE_READWRITE); DWORD was; int bad = 0;
    for (int k = 0; k < 256; k += 3) { VirtualAlloc(m + 4096 * k, 4096, MEM_COMMIT, PAGE_READWRITE); m[4096 * k + 5] = (unsigned char)k; }
    for (int k = 0; k < 256; k += 6) VirtualProtect(m + 4096 * k, 4096, PAGE_READONLY, &was);
    for (int k = 3; k < 256; k += 6) VirtualFree(m + 4096 * k, 4096, MEM_DECOMMIT);
    for (int k = 3; k < 256; k += 6) { VirtualAlloc(m + 4096 * k, 4096, MEM_COMMIT, PAGE_READWRITE); bad += m[4096 * k + 5]; m[4096 * k] = 1; }
    for (int k = 0; k < 256; k += 6) bad += m[4096 * k + 5] != k;
    check("pages of 4 KB", bad, 0);
    unsigned char *const w = VirtualAlloc(NULL, 1 << 20, MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE); void *at[256]; ULONG_PTR n = 256; DWORD size;
    GetWriteWatch(1, w, 1 << 20, at, &n, &size); w[4096 * 17] = 1; w[4096 * 200 + 9] = 1; n = 256; GetWriteWatch(1, w, 1 << 20, at, &n, &size);
    for (int k = 0; k < (int)n; ++k) bad += at[k] == w + 4096 * 17 || at[k] == w + 4096 * 200;
    check("both writes known", bad, 2); check("and few others", n <= 8, 1);
    n = 256; GetWriteWatch(1, w, 1 << 20, at, &n, &size); check("only once", (int)n, 0);
}
static void files(void)
{
    char b[16] = {0}; DWORD n = 0; WIN32_FIND_DATAA d; int found = 0;
    CreateDirectoryA("save", NULL);
    HANDLE f = CreateFileA("save\\a.tmp", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); WriteFile(f, "0123456789", 10, &n, NULL); CloseHandle(f); check("written", (int)n, 10);
    MoveFileExA("save\\a.tmp", "save\\b.tmp", MOVEFILE_REPLACE_EXISTING);
    f = CreateFileA("SAVE/B.TMP", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL); SetFilePointer(f, 4, NULL, FILE_BEGIN); ReadFile(f, b, 8, &n, NULL); check("read, by a name in capitals", (int)n, 6); check("the right place", b[0], '4'); CloseHandle(f);
    f = FindFirstFileA("save\\*.tmp", &d); if (f != INVALID_HANDLE_VALUE) { do ++found; while (FindNextFileA(f, &d)); FindClose(f); } check("in the folder", found, 1);
    DeleteFileA("save\\b.tmp"); check("gone", (int)GetFileAttributesA("save\\b.tmp"), -1);
}
/* ---- the picture: 256 x 192. Left the stick, in the middle a square that turns red where the mouse is held, at the bottom 16 buttons; at the top a line that moves */
enum { WIDE = 256, HIGH = 192 };
static unsigned g_px[WIDE * HIGH];
static void box(int x, int y, int w, int h, unsigned c) { for (int j = y < 0 ? 0 : y; j < y + h && j < HIGH; ++j) for (int i = x < 0 ? 0 : x; i < x + w && i < WIDE; ++i) g_px[j * WIDE + i] = c; }
static int g_x, g_y, g_held, g_right, g_keys, g_letter, g_wheel, g_quit;
/* what our layer asks the game (win_ui.c, PeekMessageA), under the names hooks.txt has: own.sh. The keys L, M, K and B change the answers: a level, a menu, something is to be written, the page for stick and A; N others play along, then T opens the chat, Escape and Return close it, and the d-pad's left opens and closes a panel */
int at_players[4], at_menu_on;
static int g_typing, g_page, g_others, g_score;
int at_lobby_open(void) { return 0; }
int at_online_why(void) { return g_others; }
int at_pause_on(void) { return at_menu_on; }
int at_score_open(void) { return g_score; }
int at_scene_id(void) { return g_page ? 4 : 0; }
int at_chat_typing(void) { return g_typing; }
int at_lobby_typing(void) { return 0; }
__attribute__((noinline)) void at_scene_tick(void) { __asm__ volatile(""); }       /* a step of a menu: the first-launch benchmark counts them */
static LRESULT CALLBACK window(HWND w, UINT m, WPARAM a, LPARAM b)
{
    if (m == WM_MOUSEMOVE || m == WM_LBUTTONDOWN || m == WM_LBUTTONUP) { g_x = (short)LOWORD(b); g_y = (short)HIWORD(b); if (m != WM_MOUSEMOVE) g_held = m == WM_LBUTTONDOWN; }
    if (m == WM_RBUTTONDOWN || m == WM_RBUTTONUP) g_right = m == WM_RBUTTONDOWN;
    if (m == WM_KEYDOWN) { ++g_keys; at_players[0] ^= a == 'L'; at_menu_on ^= a == 'M'; g_typing ^= a == 'K'; g_page ^= a == 'B'; g_others ^= a == 'N'; if (a == 'T') g_typing = 1; if (a == VK_ESCAPE || a == VK_RETURN) g_typing = 0; }
    if (m == WM_MOUSEWHEEL) g_wheel += (short)HIWORD(a) / 120;
    if (m == WM_CHAR) g_letter = (int)a;
    if (m == WM_DESTROY || m == WM_CLOSE) g_quit = 1;
    return DefWindowProcA(w, m, a, b);
}
static short g_tone[4][1600]; static WAVEHDR g_wave[4]; static int g_played;
void WINAPI start(void)
{
    CreateDirectoryA("save", NULL);
    threads(); fibers(); pages(); files();
    WNDCLASSA c = {0}; c.lpfnWndProc = window; c.lpszClassName = "own"; RegisterClassA(&c);
    const HWND w = CreateWindowExA(0, "own", "own", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 1280, 720, NULL, NULL, NULL, NULL); check("a window", w != NULL, 1);
    HWAVEOUT out = NULL; WAVEFORMATEX form = {WAVE_FORMAT_PCM, 1, 32000, 64000, 2, 16, 0};
    if (!waveOutOpen(&out, WAVE_MAPPER, &form, 0, 0, CALLBACK_NULL)) for (int k = 0; k < 4; ++k) {
        for (int i = 0; i < 1600; ++i) g_tone[k][i] = (short)(i % 80 < 40 ? 600 : -600);
        g_wave[k].lpData = (char *)g_tone[k]; g_wave[k].dwBufferLength = sizeof g_tone[k]; waveOutPrepareHeader(out, &g_wave[k], sizeof g_wave[k]); waveOutWrite(out, &g_wave[k], sizeof g_wave[k]);
    }
    add(g_bad ? "own: WRONG\r\n" : "own: ok\r\n"); keep("save\\own.txt");
    const HDC dc = GetDC(w); BITMAPINFO bi = {{sizeof bi.bmiHeader, WIDE, -HIGH, 1, 32, BI_RGB, 0, 0, 0, 0, 0}, {{0}}};
    for (int t = 0; !g_quit; ++t) {
        MSG m; XINPUT_STATE s; RECT r;
        while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) { if (m.message == WM_QUIT) g_quit = 1; TranslateMessage(&m); DispatchMessageA(&m); }
        const int pad = !XInputGetState(0, &s); GetClientRect(w, &r);
        { static int left; const int is = pad && s.Gamepad.wButtons & XINPUT_GAMEPAD_DPAD_LEFT; g_score ^= is && !left && g_others; left = is; }
        at_scene_tick();
        for (int i = 0; i < WIDE * HIGH; ++i) g_px[i] = 0x305080;
        box(t % WIDE, 0, 4, 8, 0xFFFFFF);
        box(20, 60, 60, 60, 0x203050); if (pad) box(46 + s.Gamepad.sThumbLX / 1200, 86 - s.Gamepad.sThumbLY / 1200, 8, 8, 0x80FF80);
        for (int k = 0; k < 16; ++k) box(8 + 15 * k, 170, 12, 12, pad && s.Gamepad.wButtons >> k & 1 ? 0xFFE040 : 0x203050);
        if (r.right && r.bottom) box(g_x * WIDE / r.right - 5, g_y * HIGH / r.bottom - 5, 10, 10, g_held ? 0xFF4040 : 0xC0C0C0);
        StretchDIBits(dc, 0, 0, r.right, r.bottom, 0, 0, WIDE, HIGH, g_px, &bi, DIB_RGB_COLORS, SRCCOPY);
        for (int k = 0; k < 4; ++k) if (out && g_wave[k].dwFlags & WHDR_DONE) { waveOutWrite(out, &g_wave[k], sizeof g_wave[k]); ++g_played; }
        {                                                    /* save/log.txt: a line whenever something is heard. The test of the app reads it */
            static int was[15]; static char all[60000]; static int n; int more = 0;
            const int now[15] = {pad ? s.Gamepad.wButtons : -1, pad ? s.Gamepad.bLeftTrigger : 0, pad ? s.Gamepad.bRightTrigger : 0, pad ? s.Gamepad.sThumbLX : 0, pad ? s.Gamepad.sThumbLY : 0, g_x, g_y, g_held, g_right, g_keys, g_letter, at_players[0], g_wheel, g_typing, g_score};
            for (int k = 0; k < 15; ++k) { more |= now[k] != was[k]; was[k] = now[k]; }
            if (more && n < 59000) {
                static const char *const name[15] = {"pad ", " lt ", " rt ", " lx ", " ly ", " x ", " y ", " held ", " right ", " keys ", " letter ", " level ", " wheel ", " typing ", " panel "};
                g_said = 0; for (int k = 0; k < 15; ++k) { add(name[k]); number(now[k]); } add("\r\n");
                for (int k = 0; k < g_said; ++k) all[n++] = g_say[k];
                DWORD wrote; const HANDLE f = CreateFileA("save\\log.txt", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); WriteFile(f, all, (DWORD)n, &wrote, NULL); CloseHandle(f);
            }
        }
        if (t % 60 == 59) {
            g_said = 0; add("pictures "); number(t + 1); add(" sounds "); number(g_played); add(" size "); number(r.right); add(" "); number(r.bottom); add("\r\n"); keep("save\\now.txt");
        }
        Sleep(15);
    }
    ExitProcess(0);
}
