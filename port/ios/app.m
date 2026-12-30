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
@end
@implementation Screen { Metal *metal; Typing *typing; Controls *controls; UILabel *text; CADisplayLink *beat; BOOL wrote; CGFloat board, low; int w, h; }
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
    if (!was) { const int hz = (int)self.view.window.windowScene.screen.maximumFramesPerSecond; const int wide = w, high = h; [NSThread detachNewThreadWithBlock:^{ [self start:l width:wide height:high hz:hz]; }]; }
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
static void ended(void) { _exit(0); }                     // called when the game ends by itself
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
- (void)start:(CAMetalLayer *)layer width:(int)wide height:(int)high hz:(int)hz
{
    NSString *here = docs(), *app = NSBundle.mainBundle.bundlePath; char line[4096];
    if (chdir(here.fileSystemRepresentation)) { [self fail:@"No folder for the game."]; return; }
    if (!getenv("SM64_STDERR") && freopen("last-game.log", "w", stderr)) setvbuf(stderr, NULL, _IOLBF, 0);
    const BOOL inside = !access([app stringByAppendingPathComponent:@"Frameworks/game.dylib"].fileSystemRepresentation, F_OK);
    void *const l = inside ? dlopen("@rpath/game.dylib", RTLD_NOW) : setup_game(self);
    NSString *const from = inside ? app : setup_home(), *const game = [from stringByAppendingPathComponent:@"game"];
    if (!l) {
        fprintf(stderr, "[app] %s\n", dlerror());
        [self fail:!inside ? @"This app was built without what makes the game." : @"The game in this app does not fit it. Make both anew on your computer, with the same version."];
        return;
    }
    const struct { const char *name; void *to; } want[] = {{"host_pad", &g_game.pad}, {"host_press", &g_game.press}, {"host_letter", &g_game.letter}, {"screen_mouse", &g_game.mouse}, {"host_mouse_by", &g_game.by}, {"host_away", &g_game.away}, {"host_quit", &g_game.quit},
        {"host_pasted", &g_game.pasted}, {"pic_surface", &g_game.surface}, {"pic_rest", &g_game.rest}, {"host_wheel", &g_game.wheel}, {"host_state", &g_game.state}, {"host_variable", &g_game.variable}};
    for (size_t i = 0; i < sizeof want / sizeof *want; ++i) if (!(*(void **)want[i].to = dlsym(l, want[i].name))) { fprintf(stderr, "[app] no %s\n", want[i].name); [self fail:@"The game in this app does not fit it. Make both anew on your computer, with the same version."]; return; }
    int (*const run)(int, char **) = (int (*)(int, char **))dlsym(l, "main");
    void (**const left)(void) = dlsym(l, "host_leave"); void (**const ask)(const char *, const char *) = dlsym(l, "host_ask");
    if (!run || !left || !ask) { [self fail:@"The game in this app is not whole."]; return; }
    if (!link_kit([from stringByAppendingPathComponent:@"kit"], here)) { [self fail:@"The game's files could not be laid out. Is there enough free space?"]; return; }
    *left = ended; *ask = order;
#if TARGET_OS_SIMULATOR
    setenv("MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS", "0", 0);       // the simulator's Metal ends the app over them
#endif
    NSString *z = [@"Z:" stringByAppendingString:here];
    setenv("SM64DS_ASSET_ROOT", z.UTF8String, 1); setenv("SM64DS_SHOT_DIR", [z stringByAppendingString:@"/screenshots"].UTF8String, 1); setenv("X86_DIR", game.UTF8String, 1); setenv("HOME", NSHomeDirectory().UTF8String, 1);
    setenv("SM64DS_SCREEN_HZ", [NSString stringWithFormat:@"%d", hz].UTF8String, 1);
    setenv("SM64DS_ASPECT", [NSString stringWithFormat:@"%.4f", (double)wide / high].UTF8String, 1);              // the whole screen: more of the world, nothing stretched
    if (NSProcessInfo.processInfo.activeProcessorCount < 3) setenv("SM64DS_RENDER_SCALE", "2", 1);               // iPhone 6s, 7, SE: the processor puts the menus together, 20 a second at 3
    FILE *const f = fopen("env.txt", "r");
    while (f && fgets(line, sizeof line, f)) { line[strcspn(line, "\r\n")] = 0; char *v = strchr(line, '='); if (v) { *v = 0; setenv(line, v + 1, 1); } }
    if (f) fclose(f);
    online_start();
    g_game.surface((__bridge void *)layer, wide, high);
    dispatch_sync(dispatch_get_main_queue(), ^{
        g_on = YES; self->controls.hidden = NO; [self->controls setNeedsDisplay];
        if (self->w != wide || self->h != high) g_game.surface(NULL, self->w, self->h);
        keys_pads(self->controls);
#if TARGET_OS_SIMULATOR
        [self->controls script];
#endif
        self->beat = [CADisplayLink displayLinkWithTarget:self selector:@selector(step)];
        self->beat.preferredFrameRateRange = CAFrameRateRangeMake(30, hz, hz);        // the screen follows it: the game's own pictures come as fast
        [self->beat addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
        if (UIApplication.sharedApplication.applicationState == UIApplicationStateBackground) [self away:YES];
    });
    char *argv[] = {"walk_window", strdup(game.fileSystemRepresentation), strdup(here.fileSystemRepresentation), NULL};
    exit(run(3, argv));
}
- (void)step
{
    const int s = g_game.state();
    [controls step:s];
    if ((s & 4) != 0 != wrote) { wrote = !wrote; if (wrote) [typing becomeFirstResponder]; else [typing resignFirstResponder]; }
    // the picture goes up, for the keyboard not to hide what is written: where the finger last was, in a level the chat at the bottom
    const CGFloat high = self.view.bounds.size.height;
    low = s & 4 ? (s & 3) == 1 ? high : controls.lastTouch + 40 : 0;
    const CGFloat up = MAX(0, MIN(board, low - (high - board)));
    if (-metal.transform.ty != up) metal.transform = controls.transform = CGAffineTransformMakeTranslation(0, -up);
}
- (void)board:(NSNotification *)n { const CGRect r = [self.view convertRect:[n.userInfo[UIKeyboardFrameEndUserInfoKey] CGRectValue] fromView:nil]; board = MAX(0, self.view.bounds.size.height - r.origin.y); }
// not in front: the game is told so. Not to be seen at all: nothing may be drawn either
- (void)away:(BOOL)on { if (!g_on) return; if (on) { [controls letGo]; keys_away(); } g_game.away(on); }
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
