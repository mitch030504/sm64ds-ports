// port/ios/app.m -- the iPhone's app around the game. The game itself is not in it: setup.m makes it on the iPhone out of the player's own files. Or, for tests, tools/ipa.py on a computer, which puts it in (game.dylib, game/, kit/).
// Documents, which the Files app shows, is the game's folder: save/ and settings.json are the player's, the rest are links into the app. Also there: last-game.log, and env.txt with NAME=VALUE lines for tests.
#import <AVFAudio/AVFAudio.h>
#import <QuartzCore/CAMetalLayer.h>
#include <dlfcn.h>
#include <sys/stat.h>
#include <unistd.h>
#import "shell.h"

struct Calls g_game; BOOL g_on;
void sound_lost(void);                                    // android/native/sound.c
void app_tap(int vk) { if (g_on) { g_game.press(vk, 1); g_game.press(vk, 0); } }
static BOOL presses(NSSet<UIPress *> *all, int down)
{
    BOOL mine = YES;
    for (UIPress *p in all) { const int vk = p.key ? keys_vk(p.key.keyCode) : 0; if (vk && g_on) g_game.press(vk, down); else mine = NO; }
    return mine;
}

@interface Metal : UIView
@end
@implementation Metal
+ (Class)layerClass { return CAMetalLayer.class; }
@end

// the phone's own keyboard. A real one's keys go to the game as keys, and their letters come of that (host.c)
@interface Typing : UIView <UIKeyInput>
@end
@implementation Typing
@synthesize autocorrectionType, spellCheckingType, autocapitalizationType, keyboardAppearance, returnKeyType;
- (BOOL)canBecomeFirstResponder { return YES; }
- (BOOL)hasText { return YES; }
- (void)insertText:(NSString *)t
{
    NSData *d = [t dataUsingEncoding:NSUTF32LittleEndianStringEncoding]; const uint32_t *c = d.bytes;
    for (NSUInteger i = 0; g_on && i < d.length / 4; ++i) if (c[i] == '\n') app_tap(0x0D); else g_game.letter(c[i]);
}
- (void)deleteBackward { app_tap(0x08); }
- (void)pressesBegan:(NSSet<UIPress *> *)p withEvent:(UIPressesEvent *)e { if (!presses(p, 1)) [super pressesBegan:p withEvent:e]; }
- (void)pressesEnded:(NSSet<UIPress *> *)p withEvent:(UIPressesEvent *)e { if (!presses(p, 0)) [super pressesEnded:p withEvent:e]; }
- (void)pressesCancelled:(NSSet<UIPress *> *)p withEvent:(UIPressesEvent *)e { if (!presses(p, 0)) [super pressesCancelled:p withEvent:e]; }
@end

@interface Screen : UIViewController
- (int)play:(const char *)variables;
- (void)fail:(NSString *)why;
@end
static Screen *shown;
int app_play(const char *v) { return [shown play:v]; }
void app_say(NSString *s) { [shown fail:s]; }
@implementation Screen { Metal *metal; Typing *typing; Controls *controls; UILabel *text; CADisplayLink *beat; enum { NOT, ASKS, THERE, CLOSED } writes; int asks; CGFloat board, low; int w, h, hz; void *game; NSString *here, *made; CAMetalLayer *layer; }
- (BOOL)prefersStatusBarHidden { return YES; }
- (BOOL)prefersHomeIndicatorAutoHidden { return YES; }
- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures { return UIRectEdgeAll; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations { return UIInterfaceOrientationMaskLandscape; }
- (void)pressesBegan:(NSSet<UIPress *> *)p withEvent:(UIPressesEvent *)e { if (!presses(p, 1)) [super pressesBegan:p withEvent:e]; }
- (void)pressesEnded:(NSSet<UIPress *> *)p withEvent:(UIPressesEvent *)e { if (!presses(p, 0)) [super pressesEnded:p withEvent:e]; }
- (void)viewDidLoad
{
    [super viewDidLoad];
    self.view.backgroundColor = UIColor.blackColor;
    metal = [[Metal alloc] initWithFrame:self.view.bounds]; typing = [[Typing alloc] initWithFrame:CGRectMake(0, 0, 1, 1)]; controls = [[Controls alloc] initWithFrame:self.view.bounds];
    typing.autocorrectionType = UITextAutocorrectionTypeNo; typing.spellCheckingType = UITextSpellCheckingTypeNo; typing.autocapitalizationType = UITextAutocapitalizationTypeNone; typing.keyboardAppearance = UIKeyboardAppearanceDark; typing.returnKeyType = UIReturnKeySend;
    metal.autoresizingMask = controls.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight; controls.hidden = YES;
    text = [[UILabel alloc] initWithFrame:CGRectInset(self.view.bounds, 60, 20)]; text.autoresizingMask = metal.autoresizingMask; text.textColor = UIColor.whiteColor; text.textAlignment = NSTextAlignmentCenter; text.numberOfLines = 0;
    for (UIView *v in @[metal, typing, text, controls]) [self.view addSubview:v];
    Typing *t = typing; controls.keyboard = ^{ [t becomeFirstResponder]; };
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(board:) name:UIKeyboardWillChangeFrameNotification object:nil];
    [NSNotificationCenter.defaultCenter addObserverForName:AVAudioSessionInterruptionNotification object:nil queue:nil usingBlock:^(NSNotification *n) { if ([n.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue] == AVAudioSessionInterruptionTypeEnded) sound_lost(); }];
}
- (void)viewDidLayoutSubviews
{
    [super viewDidLayoutSubviews];
    const CGFloat k = self.view.window.windowScene.screen.nativeScale; CAMetalLayer *const l = (CAMetalLayer *)metal.layer; const CGSize z = metal.bounds.size;
    if (k == 0 || z.width < z.height) return;             // not on a screen yet, or on its way from upright
    const int was = w, wasH = h;
    w = (int)(z.width * k); h = (int)(z.height * k); controls.pixels = k; l.contentsScale = k;
    if (w == was && h == wasH) return;
    l.drawableSize = CGSizeMake(w, h);
    if (g_on) g_game.surface(NULL, w, h);
    if (!was) { const int rate = (int)self.view.window.windowScene.screen.maximumFramesPerSecond; const int wide = w, high = h; [NSThread detachNewThreadWithBlock:^{ [self start:l width:wide height:high hz:rate]; }]; }
}

// ---- the game
- (void)fail:(NSString *)why { fprintf(stderr, "[app] %s\n", why.UTF8String); dispatch_async(dispatch_get_main_queue(), ^{ self->text.text = why; }); }
static NSString *docs(void) { return NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES)[0]; }
// the app's part of the game's folder; its place is another one after each installation
static BOOL link_kit(NSString *from, NSString *to)
{
    NSFileManager *f = NSFileManager.defaultManager; struct stat s;
    for (NSString *n in [f contentsOfDirectoryAtPath:to error:nil]) { NSString *p = [to stringByAppendingPathComponent:n]; if (!lstat(p.fileSystemRepresentation, &s) && S_ISLNK(s.st_mode)) unlink(p.fileSystemRepresentation); }
    NSArray *all = [f contentsOfDirectoryAtPath:from error:nil];
    for (NSString *n in all) {
        NSString *a = [from stringByAppendingPathComponent:n], *b = [to stringByAppendingPathComponent:n];
        if (!lstat(b.fileSystemRepresentation, &s)) continue;                      // the player's own
        if ([n isEqual:@"save"] || [n isEqual:@"settings.json"]) { if (![f copyItemAtPath:a toPath:b error:nil]) return NO; }       // from the computer, to begin with
        else if (symlink(a.fileSystemRepresentation, b.fileSystemRepresentation)) return NO;
    }
    return all.count > 0;
}
static void order(const char *what, const char *with)      // touch.h, host_ask
{
    NSString *o = @(what), *t = @(with) ?: @"";
    dispatch_async(dispatch_get_main_queue(), ^{
        Screen *const s = (Screen *)((UIWindowScene *)UIApplication.sharedApplication.connectedScenes.anyObject).windows.firstObject.rootViewController;
        if ([o isEqual:@"copy "]) UIPasteboard.generalPasteboard.string = t;
        else if ([o isEqual:@"paste"]) g_game.pasted(UIPasteboard.generalPasteboard.string.UTF8String ?: "");
        else if ([o isEqual:@"say "]) s->text.text = t;
        else if ([o isEqual:@"tell "]) { UIAlertController *a = [UIAlertController alertControllerWithTitle:nil message:t preferredStyle:UIAlertControllerStyleAlert]; [a addAction:[UIAlertAction actionWithTitle:@"OK" style:UIAlertActionStyleDefault handler:nil]]; [s presentViewController:a animated:YES completion:nil]; }
    });
}
// what the launcher, or the last game, says for the next one: NAME=VALUE, and after a 1 an argument
static void said(const char *all, size_t n, char **argv, int *argc)
{
    extern char **environ; char name[200];
    for (char **e = environ; *e;) {
        const size_t k = strcspn(*e, "=");
        if (k < sizeof name && (!strncmp(*e, "SM64DS_", 7) || !strncmp(*e, "PORT_", 5) || !strncmp(*e, "X86_", 4))) { memcpy(name, *e, k); name[k] = 0; unsetenv(name); e = environ; } else ++e;
    }
    for (const char *s = all; s < all + n && *s; s += strlen(s) + 1) {
        const char *const v = strchr(s, '=');
        if (*s == 1) { if (*argc < 66) argv[(*argc)++] = strdup(s + 1); }
        else if (v && v - s < (long)sizeof name && (!strncmp(s, "SM64", 4) || !strncmp(s, "PORT_", 5) || !strncmp(s, "X86_", 4))) { memcpy(name, s, (size_t)(v - s)); name[v - s] = 0; setenv(name, v + 1, 1); }
    }
}
// once: the game's library, the files it needs
- (void)start:(CAMetalLayer *)layer width:(int)wide height:(int)high hz:(int)rate
{
    here = getenv("SM64DS_KIT") ? @(getenv("SM64DS_KIT")) : docs(); hz = rate; shown = self; NSString *const app = NSBundle.mainBundle.bundlePath;
    if (chdir(here.fileSystemRepresentation)) { [self fail:@"No folder for the game."]; return; }
    if (!getenv("SM64_STDERR") && freopen("last-game.log", "w", stderr)) setvbuf(stderr, NULL, _IOLBF, 0);
    const BOOL inside = !access([app stringByAppendingPathComponent:@"Frameworks/game.dylib"].fileSystemRepresentation, F_OK);
    void *const l = game = inside ? dlopen("@rpath/game.dylib", RTLD_NOW) : (setup_fresh(here), setup_game(self));
    NSString *const from = inside ? app : setup_home(); made = [from stringByAppendingPathComponent:@"game"];
    if (!l) {
        fprintf(stderr, "[app] %s\n", dlerror());
        [self fail:!inside ? @"This app was built without what makes the game." : @"The game in this app does not fit it. Make both anew on your computer, with the same version."];
        return;
    }
    const struct { const char *name; void *to; } want[] = {{"host_pad", &g_game.pad}, {"host_press", &g_game.press}, {"host_letter", &g_game.letter}, {"screen_mouse", &g_game.mouse}, {"host_mouse_by", &g_game.by}, {"host_away", &g_game.away}, {"host_quit", &g_game.quit},
        {"host_pasted", &g_game.pasted}, {"pic_surface", &g_game.surface}, {"pic_rest", &g_game.rest}, {"host_wheel", &g_game.wheel}, {"host_state", &g_game.state}, {"host_variable", &g_game.variable}};
    for (size_t i = 0; i < sizeof want / sizeof *want; ++i) if (!(*(void **)want[i].to = dlsym(l, want[i].name))) { fprintf(stderr, "[app] no %s\n", want[i].name); [self fail:@"The game in this app does not fit it. Make both anew on your computer, with the same version."]; return; }
    if (!dlsym(l, "main") || !dlsym(l, "host_ask") || !dlsym(l, "win_stays") || again_keep(dlsym(l, "main"))) { [self fail:@"The game in this app is not whole."]; return; }
    if (!link_kit([from stringByAppendingPathComponent:@"kit"], here)) { [self fail:@"The game's files could not be laid out. Is there enough free space?"]; return; }
#if TARGET_OS_SIMULATOR
    setenv("MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS", "0", 0);       // the simulator's Metal ends the app over them
#endif
    if (launch_there()) { launch_start(self, here); return; }
    if (!inside) setup_benchmark(here);
    const int r = [self play:inside ? NULL : ""]; fflush(NULL); _exit(r);
}
// the game until it ends, and again when it asks for that, for another world: x86/win_file.c, win_next. One at a time, not on the main thread
- (int)play:(const char *)variables
{
    char line[4096]; NSData *next = nil; size_t n = 0; while (variables && variables[n]) n += strlen(variables + n) + 1;
    NSString *const run = [NSTemporaryDirectory() stringByAppendingPathComponent:@"run"], *const again = [run stringByAppendingPathComponent:@"again"], *const z = [@"Z:" stringByAppendingString:here];
    [NSFileManager.defaultManager createDirectoryAtPath:run withIntermediateDirectories:YES attributes:nil error:nil]; unlink(again.fileSystemRepresentation);
    int *const stays = dlsym(game, "win_stays");
    for (;;) {
        if (*stays < 0) { [self fail:@"Close and reopen the app before playing again."]; return 1; }
        char *argv[70] = {"walk_window", strdup(made.fileSystemRepresentation), strdup(here.fileSystemRepresentation)}; int argc = 3;
        if (next || variables) said(next ? next.bytes : variables, next ? next.length : n, argv, &argc);
        __block int wide, high;
        dispatch_sync(dispatch_get_main_queue(), ^{ again_put(); wide = self->w; high = self->h; });       // there, for this thread calls the game too
        *stays = 1; *(void (**)(const char *, const char *))dlsym(game, "host_ask") = order;
        setenv("SM64DS_ASSET_ROOT", z.UTF8String, 1); setenv("SM64DS_SHOT_DIR", [z stringByAppendingString:@"/screenshots"].UTF8String, 1); setenv("X86_DIR", made.UTF8String, 1); setenv("HOME", NSHomeDirectory().UTF8String, 1); setenv("SM64DS_SCREEN", run.UTF8String, 1);
        setenv("SM64DS_SCREEN_HZ", [NSString stringWithFormat:@"%d", hz].UTF8String, 1);
        setenv("SM64DS_ASPECT", [NSString stringWithFormat:@"%.4f", (double)wide / high].UTF8String, 1);              // the whole screen: more of the world, nothing stretched
        NSString *trial = getenv("SM64DS_BENCH_DIR") ? @(getenv("SM64DS_BENCH_DIR")) : nil;
        __block UIView *cover;
        if (trial) dispatch_sync(dispatch_get_main_queue(), ^{
            cover = [[UIView alloc] initWithFrame:self.view.bounds];
            cover.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
            cover.backgroundColor = UIColor.systemBackgroundColor;
            [self.view addSubview:cover];
            NSString *report = [NSString stringWithContentsOfFile:[trial stringByAppendingPathComponent:@"report"] encoding:NSUTF8StringEncoding error:nil];
            NSString *progress = [NSString stringWithContentsOfFile:[trial stringByAppendingPathComponent:@"progress"] encoding:NSUTF8StringEncoding error:nil];
            UIAlertController *a = [UIAlertController alertControllerWithTitle:report ? @"Performance results" : @"Testing graphics"
                message:report ?: progress preferredStyle:UIAlertControllerStyleAlert];
            void (^button)(NSString *, NSString *) = ^(NSString *label, NSString *action) {
                [a addAction:[UIAlertAction actionWithTitle:label style:UIAlertActionStyleDefault handler:^(UIAlertAction *sender) {
                    [action writeToFile:[trial stringByAppendingPathComponent:report ? @"choice" : @"skip"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
                }]];
            };
            if (report) {
                if ([report containsString:@"Validated at"]) button(@"Apply recommended settings", @"apply");
                button(@"Keep mine", @"keep"); button(@"Run benchmark again", @"again"); button(@"Rebuild and retest", @"both");
            } else button(@"Skip", @"skip");
            [self presentViewController:a animated:NO completion:nil];
        });
        chdir(here.fileSystemRepresentation);
        FILE *const f = trial ? NULL : fopen("env.txt", "r");
        while (f && fgets(line, sizeof line, f)) { line[strcspn(line, "\r\n")] = 0; char *v = strchr(line, '='); if (v) { *v = 0; setenv(line, v + 1, 1); } }
        if (f) fclose(f);
        dispatch_sync(dispatch_get_main_queue(), ^{ self->layer = (CAMetalLayer *)self->metal.layer; });
        g_game.surface((__bridge void *)layer, wide, high);
        dispatch_sync(dispatch_get_main_queue(), ^{
            g_on = YES; self->controls.hidden = trial != nil; [self->controls setNeedsDisplay];
            if (self->w != wide || self->h != high) g_game.surface(NULL, self->w, self->h);
            static BOOL heard; if (!heard) keys_pads(self->controls); else keys_away(); heard = YES;
#if TARGET_OS_SIMULATOR
            [self->controls script];
#endif
            self->beat = [CADisplayLink displayLinkWithTarget:self selector:@selector(step)];
            self->beat.preferredFrameRateRange = CAFrameRateRangeMake(30, self->hz, self->hz);        // the screen follows it: the game's own pictures come as fast
            [self->beat addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
            if (UIApplication.sharedApplication.applicationState == UIApplicationStateBackground) [self away:YES];
        });
        const int r = ((int (*)(int, char **))dlsym(game, "main"))(argc, argv);
        dispatch_sync(dispatch_get_main_queue(), ^{ [self->controls letGo]; g_on = NO; [self->beat invalidate]; self->beat = nil; self->controls.hidden = YES; self->writes = NOT; [self->typing resignFirstResponder]; });
        if (trial) {
            [[NSString stringWithFormat:@"%ld", (long)NSProcessInfo.processInfo.thermalState + 1] writeToFile:[trial stringByAppendingPathComponent:@"thermal"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
            dispatch_sync(dispatch_get_main_queue(), ^{
                [self dismissViewControllerAnimated:NO completion:nil]; [cover removeFromSuperview];
            });
        }
        if (*stays < 0) { [self fail:@"Close and reopen the app before playing again."]; return 1; }
        for (int i = 1; i < argc; ++i) free(argv[i]);
        next = [NSData dataWithContentsOfFile:again]; unlink(again.fileSystemRepresentation);
        fprintf(stderr, "[app] the game ended: %d%s\n", r, next ? ", and starts again" : ""); fflush(stderr);
        if (!next) return r;
    }
}
// the keyboard while the game waits for something to be written. iOS may refuse it at first: asked for again, for some seconds
- (void)write:(BOOL)on level:(BOOL)level
{
    if (!on) { if (writes != NOT) { writes = NOT; [typing resignFirstResponder]; } return; }
    if (writes == NOT) { writes = ASKS; asks = 0; }
    if (typing.isFirstResponder) writes = THERE;
    else if (writes == THERE) {                           // the player closed it: the chat goes too. Later, for a chat just sent closes both. Elsewhere the next tap brings it back
        writes = CLOSED;
        if (level) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 200 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ if (self->writes == CLOSED) app_tap(0x1B); });
    } else if (writes == ASKS && asks < 150 && asks++ % 15 == 0) {
        UIWindow *const o = self.view.window; if (!o.isKeyWindow) [o makeKeyWindow];
        const BOOL got = [typing becomeFirstResponder]; fprintf(stderr, "[app] the keyboard %s, asked %d\n", got ? "comes" : "does not come", asks);
    }
}
- (void)step
{
    const int s = g_game.state();
    [controls step:s];
    [self write:(s & 4) != 0 level:(s & 3) == 1];
    // the picture goes up, for the keyboard not to hide what is written: where the finger last was, in a level the chat at the bottom
    const CGFloat high = self.view.bounds.size.height;
    low = s & 4 ? (s & 3) == 1 ? high : controls.lastTouch + 40 : 0;
    const CGFloat up = MAX(0, MIN(board, low - (high - board)));
    if (-metal.transform.ty != up) metal.transform = controls.transform = CGAffineTransformMakeTranslation(0, -up);
}
- (void)board:(NSNotification *)n
{
    const CGFloat was = board; const CGRect r = [self.view convertRect:[n.userInfo[UIKeyboardFrameEndUserInfoKey] CGRectValue] fromView:nil]; board = MAX(0, self.view.bounds.size.height - r.origin.y);
    if (g_on && was != board) fprintf(stderr, "[app] the keyboard takes %.0f of %.0f\n", board, self.view.bounds.size.height);
}
// not in front: the game is told so. Not to be seen at all: nothing may be drawn either
- (void)away:(BOOL)on { launch_rest(on); if (!g_on) return; if (on) { [controls letGo]; keys_away(); } g_game.away(on); }
- (void)rest:(BOOL)on { if (!g_on) return; beat.paused = on; if (!on) sound_lost(); g_game.rest(on); }
@end

@interface App : UIResponder <UIApplicationDelegate, UIWindowSceneDelegate>
@property(nonatomic, strong) UIWindow *window;
@end
@implementation App
- (void)scene:(UIScene *)scene willConnectToSession:(UISceneSession *)session options:(UISceneConnectionOptions *)o
{
    UIApplication.sharedApplication.idleTimerDisabled = YES;
    for (UIOpenURLContext *c in o.URLContexts) setup_url(c.URL);
    self.window = [[UIWindow alloc] initWithWindowScene:(UIWindowScene *)scene]; self.window.rootViewController = [Screen new]; [self.window makeKeyAndVisible];
}
- (void)scene:(UIScene *)s openURLContexts:(NSSet<UIOpenURLContext *> *)all { for (UIOpenURLContext *c in all) setup_url(c.URL); }
- (void)sceneWillResignActive:(UIScene *)s { [(Screen *)self.window.rootViewController away:YES]; }
- (void)sceneDidBecomeActive:(UIScene *)s { [(Screen *)self.window.rootViewController away:NO]; }
- (void)sceneDidEnterBackground:(UIScene *)s { [(Screen *)self.window.rootViewController rest:YES]; }
- (void)sceneWillEnterForeground:(UIScene *)s { [(Screen *)self.window.rootViewController rest:NO]; }
@end
int main(int n, char **a) { @autoreleasepool { return UIApplicationMain(n, a, nil, @"App"); } }
