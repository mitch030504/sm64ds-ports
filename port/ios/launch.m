// port/ios/launch.m -- Tango's launcher in the app: made ready and compiled on this iPhone, run by Mono (Frameworks/libmonosgen-2.0.dylib), beside the game in the same process, for iOS lets an app start no other.
// The app has dev/net (launcher/net.sh): bcl/ (.NET's own files), l/ (Avalonia and ours), w/ (names of Windows' files it asks for), names (what of it is compiled, in Frameworks/net.dylib). The launcher itself is in
// Library/Application Support/sm64ds/launcher, with launcher.dylib (phone/launcher.py). As on Android it draws into the file screen and
// reads from there what is touched (android/native/link.h); while the game runs nobody looks, and it sleeps.
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/mman.h>
#include <unistd.h>
#import "shell.h"
#include "link.h"

static Link *g_link; static UIViewController *g_on_screen; static NSString *g_kit;
static NSString *folder(void) { return [setup_home() stringByAppendingPathComponent:@"launcher"]; }
static NSString *net(void) { return [NSBundle.mainBundle.bundlePath stringByAppendingPathComponent:@"dev/net"]; }
static NSString *in_app(NSString *n) { return [[NSBundle.mainBundle.bundlePath stringByAppendingPathComponent:@"Frameworks"] stringByAppendingPathComponent:n]; }
BOOL launch_there(void)
{
    return !access([folder() stringByAppendingPathComponent:@"launcher.dylib"].fileSystemRepresentation, F_OK) && !access([net() stringByAppendingPathComponent:@"names"].fileSystemRepresentation, F_OK);
}

// ---- its picture, the fingers, the keyboard
static void event(uint32_t message, uint32_t w, uint32_t l)      // from the main thread only
{
    const uint32_t n = atomic_load(&g_link->in);
    if (n - atomic_load(&g_link->out) >= LINK_EVENTS) return;     // it hangs: what is touched now is not meant for later
    g_link->event[n % LINK_EVENTS].message = message; g_link->event[n % LINK_EVENTS].w = w; g_link->event[n % LINK_EVENTS].l = l;
    atomic_store(&g_link->in, n + 1);
}
@interface Panel : UIView <UIKeyInput>
@end
@implementation Panel { CADisplayLink *beat; id<MTLCommandQueue> queue; uint32_t seen, *turned; BOOL again, was, closed; NSMutableArray *fingers; CGFloat board; }
@synthesize autocorrectionType, spellCheckingType, autocapitalizationType, keyboardAppearance;
+ (Class)layerClass { return CAMetalLayer.class; }
- (instancetype)initWithFrame:(CGRect)r
{
    if (!(self = [super initWithFrame:r])) return nil;
    CAMetalLayer *const l = (CAMetalLayer *)self.layer; l.device = MTLCreateSystemDefaultDevice(); l.pixelFormat = MTLPixelFormatBGRA8Unorm; l.framebufferOnly = NO; l.opaque = YES; l.drawableSize = CGSizeMake(LINK_W, LINK_H); l.contentsGravity = kCAGravityResizeAspect;
    queue = [l.device newCommandQueue]; turned = malloc(LINK_W * LINK_H * 4); fingers = [NSMutableArray new]; again = YES;
    self.backgroundColor = UIColor.blackColor; self.multipleTouchEnabled = YES; self.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    autocorrectionType = UITextAutocorrectionTypeNo; spellCheckingType = UITextSpellCheckingTypeNo; autocapitalizationType = UITextAutocapitalizationTypeNone; keyboardAppearance = UIKeyboardAppearanceDark;
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(board:) name:UIKeyboardWillChangeFrameNotification object:nil];
    beat = [CADisplayLink displayLinkWithTarget:self selector:@selector(step)]; [beat addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
    return self;
}
- (void)rest:(BOOL)on { beat.paused = self.hidden = on; again = YES; was = NO; if (on) [self resignFirstResponder]; }
- (void)away:(BOOL)on { beat.paused = on; }
- (void)step
{
    atomic_fetch_add(&g_link->looks, 1);
    const uint32_t text = atomic_load(&g_link->text);
    if (!text) { closed = NO; if (self.isFirstResponder) [self resignFirstResponder]; }
    else if (was && !self.isFirstResponder) closed = YES;           // by the player: it stays away until the same field is tapped once more
    else if (!closed && !self.isFirstResponder) [self becomeFirstResponder];
    was = self.isFirstResponder;
    // the picture goes up, for the keyboard not to hide what is written
    const CGRect p = self.place; const CGFloat up = text ? MAX(0, MIN(board, p.origin.y + (text + 60.) * p.size.height / LINK_H - (self.bounds.size.height - board))) : 0;
    if (-self.transform.ty != up) self.transform = CGAffineTransformMakeTranslation(0, -up);
    const uint32_t n = atomic_load(&g_link->serial);
    if (!n || (n == seen && !again)) return;
    id<CAMetalDrawable> d = [(CAMetalLayer *)self.layer nextDrawable]; if (!d) return;
    const uint32_t *const s = (const uint32_t *)((const char *)g_link + LINK_PICTURES + (size_t)(atomic_load(&g_link->front) & 1) * LINK_W * LINK_H * 4);
    for (int i = 0; i < LINK_W * LINK_H; ++i) turned[i] = (s[i] & 0xFF00FF00u) | (s[i] >> 16 & 0xFF) | (s[i] & 0xFF) << 16;                  // red and blue change places
    atomic_store(&g_link->taken, seen = n); again = NO;
    [d.texture replaceRegion:MTLRegionMake2D(0, 0, LINK_W, LINK_H) mipmapLevel:0 withBytes:turned bytesPerRow:LINK_W * 4];
    id<MTLCommandBuffer> c = [queue commandBuffer]; [c presentDrawable:d]; [c commit];
}
- (CGRect)place { const CGSize z = self.bounds.size; const CGFloat k = MIN(z.width / LINK_W, z.height / LINK_H); return CGRectMake((z.width - LINK_W * k) / 2, (z.height - LINK_H * k) / 2, LINK_W * k, LINK_H * k); }
- (void)send:(NSSet<UITouch *> *)all what:(uint32_t)what
{
    const CGRect p = self.place;
    for (UITouch *t in all) {
        NSUInteger i = [fingers indexOfObject:t];
        if (i == NSNotFound) { if (what) continue; i = [fingers indexOfObject:NSNull.null]; if (i == NSNotFound) { i = fingers.count; [fingers addObject:t]; } else fingers[i] = t; }
        const CGPoint at = [t locationInView:self]; const CGFloat x = (at.x - p.origin.x) * LINK_W / p.size.width, y = (at.y - p.origin.y) * LINK_H / p.size.height;
        event(LINK_TOUCH, (uint32_t)i | what << 8, (uint32_t)MAX(0, MIN(LINK_W - 1, x)) | (uint32_t)MAX(0, MIN(LINK_H - 1, y)) << 16);
        if (what >= 2) fingers[i] = NSNull.null;
        if (what == 2 && fabs(y - atomic_load(&g_link->text)) < 40) closed = NO;
    }
}
- (void)touchesBegan:(NSSet<UITouch *> *)t withEvent:(UIEvent *)e { [self send:t what:0]; }
- (void)touchesMoved:(NSSet<UITouch *> *)t withEvent:(UIEvent *)e { [self send:t what:1]; }
- (void)touchesEnded:(NSSet<UITouch *> *)t withEvent:(UIEvent *)e { [self send:t what:2]; }
- (void)touchesCancelled:(NSSet<UITouch *> *)t withEvent:(UIEvent *)e { [self send:t what:3]; }
- (BOOL)canBecomeFirstResponder { return YES; }
- (BOOL)hasText { return YES; }
static void key(uint32_t vk) { event(0x100, vk, 0); event(0x101, vk, 0); }
- (void)insertText:(NSString *)t
{
    NSData *d = [t dataUsingEncoding:NSUTF32LittleEndianStringEncoding]; const uint32_t *c = d.bytes;
    for (NSUInteger i = 0; i < d.length / 4; ++i) if (c[i] == '\n') key(0x0D); else event(LINK_LETTER, c[i], 0);
}
- (void)deleteBackward { key(0x08); }
- (void)board:(NSNotification *)n { const CGRect r = [self.superview convertRect:[n.userInfo[UIKeyboardFrameEndUserInfoKey] CGRectValue] fromView:nil]; board = MAX(0, self.superview.bounds.size.height - r.origin.y); }
@end
static Panel *g_panel;

// ---- the managed launcher's file picker (android/launcher/Screen.cs): pick -> picked
static NSString *run_folder(void) { return [NSTemporaryDirectory() stringByAppendingPathComponent:@"run"]; }
static void picker_reply(NSString *token, NSString *path)
{
    NSString *const got = [run_folder() stringByAppendingPathComponent:@"picked"], *const part = [got stringByAppendingString:@".part"];
    NSString *reply = [NSString stringWithFormat:@"%@\n%@", token, path];
    if (![reply writeToFile:part atomically:YES encoding:NSUTF8StringEncoding error:nil]) { fprintf(stderr, "[launcher] could not answer the picker\n"); return; }
    if (rename(part.fileSystemRepresentation, got.fileSystemRepresentation)) fprintf(stderr, "[launcher] could not publish the picker answer\n");
}
@interface LaunchPicker : NSObject <UIDocumentPickerDelegate>
@property(nonatomic, strong) UIDocumentPickerViewController *active;
@property(nonatomic, copy) NSString *token;
@end
static LaunchPicker *g_picker;
@implementation LaunchPicker
- (void)finish:(UIDocumentPickerViewController *)p path:(NSString *)path
{
    if (p != self.active) return;
    p.delegate = nil; self.active = nil; [p dismissViewControllerAnimated:YES completion:nil]; picker_reply(self.token, path);
}
- (void)documentPicker:(UIDocumentPickerViewController *)p didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls
{
    NSURL *const u = urls.firstObject; NSString *path = @"";
    if (u) {
        const BOOL open = [u startAccessingSecurityScopedResource];
        NSString *const dir = [run_folder() stringByAppendingPathComponent:@"chosen"]; NSFileManager *const f = NSFileManager.defaultManager;
        [f createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];
        NSString *const to = [dir stringByAppendingPathComponent:u.lastPathComponent.length ? u.lastPathComponent : @"picked.file"]; NSError *error = nil;
        if ([f copyItemAtURL:u toURL:[NSURL fileURLWithPath:to] error:&error]) path = to;
        else { fprintf(stderr, "[launcher] picker: %s\n", error.localizedDescription.UTF8String ?: ""); [f removeItemAtPath:dir error:nil]; }
        if (open) [u stopAccessingSecurityScopedResource];
    }
    [self finish:p path:path];
}
- (void)documentPickerWasCancelled:(UIDocumentPickerViewController *)p { [self finish:p path:@""]; }
@end
static void pick_file(void)
{
    NSString *const run = run_folder(), *const ask = [run stringByAppendingPathComponent:@"pick"];
    NSString *token = access(ask.fileSystemRepresentation, F_OK) ? nil : [NSString stringWithContentsOfFile:ask encoding:NSUTF8StringEncoding error:nil];
    if ([token isEqualToString:g_picker.token]) return;
    if (g_picker.active) {
        g_picker.active.delegate = nil;
        [g_picker.active dismissViewControllerAnimated:NO completion:nil];
        g_picker.active = nil;
    }
    g_picker.token = token;
    if (!token.length) return;
    [NSFileManager.defaultManager removeItemAtPath:[run stringByAppendingPathComponent:@"chosen"] error:nil];
    UIDocumentPickerViewController *const p = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[UTTypeData] asCopy:YES]; p.delegate = g_picker;
    UIViewController *const on = g_on_screen.presentedViewController ?: g_on_screen;
    if (!on.view.window) { p.delegate = nil; picker_reply(token, @""); return; }
    g_picker.active = p;
    [on presentViewController:p animated:YES completion:nil];
}
static dispatch_source_t g_pick_timer;
static void pick_start(void)
{
    g_picker = [LaunchPicker new]; g_pick_timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
    dispatch_source_set_timer(g_pick_timer, dispatch_time(DISPATCH_TIME_NOW, 200 * NSEC_PER_MSEC), 200 * NSEC_PER_MSEC, 50 * NSEC_PER_MSEC);
    dispatch_source_set_event_handler(g_pick_timer, ^{ pick_file(); }); dispatch_resume(g_pick_timer);
}

// ---- what our System.Diagnostics.Process (launcher/Process.cs) asks for, from the launcher's threads
static _Atomic int g_game_number, g_game_ended;
#define ASKED __attribute__((visibility("default"), used))
ASKED int launcher_page(const char *address)
{
    NSURL *const u = [NSURL URLWithString:@(address)]; if (!u) return 0;
    dispatch_async(dispatch_get_main_queue(), ^{
        void (^const show)(void) = ^{ signin_page(u, g_on_screen); };
        if (g_on_screen.presentedViewController) [g_on_screen dismissViewControllerAnimated:NO completion:show]; else show();
    });
    return 1;
}
ASKED int launcher_play(const char *variables)                   // NAME=VALUE, a zero after each, and one more
{
    size_t n = 0; while (variables[n]) n += strlen(variables + n) + 1;
    NSData *const all = [NSData dataWithBytes:variables length:n + 1];
    static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER; pthread_mutex_lock(&one);
    if (g_game_number && g_game_ended == -1) { pthread_mutex_unlock(&one); return 0; }
    g_game_ended = -1; const int mine = ++g_game_number; pthread_mutex_unlock(&one);
    [NSThread detachNewThreadWithBlock:^{
        dispatch_sync(dispatch_get_main_queue(), ^{ [g_panel rest:YES]; });
        const BOOL fresh = setup_fresh(g_kit); int r = 1;
        if (fresh) { setup_benchmark(g_kit); r = app_play(all.bytes); }
        else app_say(@"Tango's update is there. Close the app and open it again: it then makes the game anew.");
        dispatch_sync(dispatch_get_main_queue(), ^{
            [g_panel rest:NO];
            if (!fresh) {
                UIAlertController *const a = [UIAlertController alertControllerWithTitle:nil message:@"Tango's update is there. Close the app and open it again: it then makes the game anew." preferredStyle:UIAlertControllerStyleAlert];
                [a addAction:[UIAlertAction actionWithTitle:@"OK" style:UIAlertActionStyleDefault handler:nil]];
                UIViewController *const on = g_on_screen.presentedViewController ?: g_on_screen; [on presentViewController:a animated:YES completion:nil];
            }
        });
        g_game_ended = r == -1 ? 1 : r;
    }];
    return mine;
}
ASKED int launcher_ended(int game) { return game == g_game_number ? g_game_ended : 0; }       // -1: it runs

// ---- .NET
static void said(const char *domain, const char *level, const char *text, int fatal, void *x) { fprintf(stderr, "[launcher] %s: %s\n", level ?: "", text); }
static void *run(void *x)
{
    NSString *const at = folder(), *const from = net(), *const main = [at stringByAppendingPathComponent:@"SM64DSLauncher.Ava.dll"];
    void *const m = dlopen(in_app(@"libmonosgen-2.0.dylib").fileSystemRepresentation, RTLD_NOW | RTLD_GLOBAL), *const code = dlopen(in_app(@"net.dylib").fileSystemRepresentation, RTLD_NOW), *const own = dlopen([at stringByAppendingPathComponent:@"launcher.dylib"].fileSystemRepresentation, RTLD_NOW);
    if (!m || !code || !own) { fprintf(stderr, "[launcher] %s\n", dlerror()); return "The launcher does not fit this app."; }
#define F(r, name, ...) r (*const name)(__VA_ARGS__) = (r (*)(__VA_ARGS__))dlsym(m, #name); if (!name) return "The launcher's .NET is not whole."
    F(int, monovm_initialize, int, const char **, const char **); F(void, mono_jit_set_aot_mode, int); F(void, mono_aot_register_module, void **); F(void *, mono_jit_init, const char *); F(void *, mono_assembly_open, const char *, int *);
    F(int, mono_jit_exec, void *, void *, int, char **); F(void, mono_trace_set_log_handler, void (*)(const char *, const char *, const char *, int, void *), void *);
#undef F
    NSMutableArray<NSString *> *all = [NSMutableArray new];
    for (NSString *d in @[[from stringByAppendingPathComponent:@"bcl"], [from stringByAppendingPathComponent:@"l"], [from stringByAppendingPathComponent:@"w"], at]) for (NSString *n in [NSFileManager.defaultManager contentsOfDirectoryAtPath:d error:nil]) if ([n hasSuffix:@".dll"]) [all addObject:[d stringByAppendingPathComponent:n]];
    const char *const names[] = {"TRUSTED_PLATFORM_ASSEMBLIES", "APP_CONTEXT_BASE_DIRECTORY", "NATIVE_DLL_SEARCH_DIRECTORIES", "APP_PATHS", "RUNTIME_IDENTIFIER", "System.Globalization.Invariant", "STARTUP_HOOKS", "System.Reflection.Metadata.MetadataUpdater.IsSupported"};
    const char *const values[] = {[all componentsJoinedByString:@":"].UTF8String, [at stringByAppendingString:@"/"].UTF8String, in_app(@"/").UTF8String, [NSString stringWithFormat:@"%@/l:%@", from, at].UTF8String, "ios-arm64", "true", [from stringByAppendingString:@"/l/hook.dll"].UTF8String, "false"};
    mono_trace_set_log_handler(said, NULL); mono_jit_set_aot_mode(5);      // MONO_AOT_MODE_INTERP: what was compiled, and its interpreter for the rest
    for (NSString *n in [[@"SM64DSLauncher.Ava\n" stringByAppendingString:[NSString stringWithContentsOfFile:[from stringByAppendingPathComponent:@"names"] encoding:NSUTF8StringEncoding error:nil] ?: @""] componentsSeparatedByCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]) {
        if (!n.length) continue;
        NSString *const s = [NSString stringWithFormat:@"mono_aot_module_%@_info", [[n stringByReplacingOccurrencesOfString:@"." withString:@"_"] stringByReplacingOccurrencesOfString:@"-" withString:@"_"]];
        void **const info = dlsym(code, s.UTF8String) ?: dlsym(own, s.UTF8String); if (info) mono_aot_register_module(*info); else fprintf(stderr, "[launcher] %s is not compiled\n", n.UTF8String);
    }
    int st = monovm_initialize(8, (const char **)names, (const char **)values);
    void *const d = st ? NULL : mono_jit_init("SM64DS"), *const a = d ? mono_assembly_open(main.fileSystemRepresentation, &st) : NULL;
    if (!a) { fprintf(stderr, "[launcher] does not start: %d\n", st); return "The launcher does not start."; }
    char *args[] = {strdup(main.fileSystemRepresentation), "--launcher", NULL};
    st = mono_jit_exec(d, a, 2, args);
    fprintf(stderr, "[launcher] ended: %d\n", st); fflush(NULL);
    if (!st) _exit(0);                                            // closed by the player
    return "The launcher stopped by itself.";
}
static void *start(void *x)
{
    @autoreleasepool { const char *const no = run(x); if (no) app_say(@(no)); }
    return NULL;
}
void launch_start(UIViewController *on, NSString *kit)           // not on the main thread
{
    NSString *const seen = [NSTemporaryDirectory() stringByAppendingPathComponent:@"run"], *const home = [setup_home() stringByAppendingPathComponent:@"home"];
    for (NSString *d in @[seen, home]) [NSFileManager.defaultManager createDirectoryAtPath:d withIntermediateDirectories:YES attributes:@{NSFilePosixPermissions: @0700} error:nil];
    for (NSString *n in @[@"pick", @"pick.part", @"picked", @"picked.part"]) unlink([seen stringByAppendingPathComponent:n].fileSystemRepresentation);
    [NSFileManager.defaultManager removeItemAtPath:[seen stringByAppendingPathComponent:@"chosen"] error:nil];
    const int f = open([seen stringByAppendingPathComponent:@"screen"].fileSystemRepresentation, O_RDWR | O_CREAT | O_TRUNC, 0600);
    void *const m = f >= 0 && !ftruncate(f, LINK_SIZE) ? mmap(NULL, LINK_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, f, 0) : MAP_FAILED; if (f >= 0) close(f);
    if (m == MAP_FAILED) { app_say(@"There is not enough free space."); return; }
    g_link = m; g_on_screen = on; g_kit = kit;
    setenv("SM64DS_SCREEN", seen.fileSystemRepresentation, 1); setenv("SM64DS_KIT", kit.fileSystemRepresentation, 1); setenv("HOME", home.fileSystemRepresentation, 1); setenv("SM64DS_LOG", [seen stringByAppendingPathComponent:@"run.log"].fileSystemRepresentation, 1);
    dispatch_sync(dispatch_get_main_queue(), ^{
        const CGSize z = on.view.window.windowScene.screen.nativeBounds.size; g_link->screen = (uint32_t)MAX(z.width, z.height) | (uint32_t)MIN(z.width, z.height) << 16;
        g_panel = [[Panel alloc] initWithFrame:on.view.bounds]; [on.view addSubview:g_panel];
    });
    pthread_t t; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 16 << 20); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&t, &a, start, NULL)) app_say(@"The launcher does not start."); else pick_start();
}
void launch_rest(BOOL on) { if (g_panel && !g_panel.hidden) [g_panel away:on]; }
