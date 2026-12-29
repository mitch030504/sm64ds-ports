// port/ios/main.m -- a trial: what would the game get on this iPhone? Its 4 GB of addresses, its own renderer through MoltenVK, a library that was not made with Apple's tools, the player's .nds file.
// The answers are on the screen and in Documents/result.txt. SM64_TRIAL=pick opens the choice of a file at once.
#import <QuartzCore/CAMetalLayer.h>
#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <dlfcn.h>
#include <sys/mman.h>
#include <sys/sysctl.h>
#include "ios.h"
#include "picture.h"
#include "scene.h"
#include "host.h"

static volatile BOOL g_running = YES;     // Metal must rest while the app is in the background
int ios_app(int x) { return 2 * x + 1; }

@interface Metal : UIView
@end
@implementation Metal
+ (Class)layerClass { return CAMetalLayer.class; }
@end

@interface Trial : UIResponder <UIApplicationDelegate, UIWindowSceneDelegate, UIDocumentPickerDelegate>
@property(nonatomic, strong) UIWindow *window;
@end
@implementation Trial { Metal *view; UITextView *text; NSMutableString *all; int w, h; }

- (void)say:(NSString *)line
{
    fprintf(stderr, "[trial] %s\n", line.UTF8String);
    dispatch_async(dispatch_get_main_queue(), ^{
        [self->all appendFormat:@"%@\n", line]; self->text.text = self->all;
        [self->all writeToFile:[self at:@"result.txt"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
    });
}
- (NSString *)at:(NSString *)name { return [NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES)[0] stringByAppendingPathComponent:name]; }

// ---- the game's memory: as much in one piece as it can have
- (uint8_t *)memory
{
    uint8_t *mem = NULL;
    for (int gb = 4; gb >= 1; --gb) {
        void *p = mmap(NULL, (size_t)gb << 30, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
        [self say:[NSString stringWithFormat:@"%d GB of addresses in one piece: %@", gb, p == MAP_FAILED ? @(strerror(errno)) : [NSString stringWithFormat:@"yes, at %p", p]]];
        if (p == MAP_FAILED) continue;
        mem = p;
        const size_t top = ((size_t)gb << 30) - 4096;
        for (size_t a = 0; a <= top; a += top / 64) mem[a] = (uint8_t)(a >> 20);      // really there, from end to end
        if (gb < 4) mem = NULL;                              // the renderer's checks count on all 4
        break;
    }
    return mem;
}

- (void)rom:(NSURL *)from
{
    const BOOL open = [from startAccessingSecurityScopedResource];
    NSFileHandle *f = [NSFileHandle fileHandleForReadingFromURL:from error:nil];
    NSData *d = [f readDataUpToLength:0x160 error:nil];
    [f closeFile];
    if (open) [from stopAccessingSecurityScopedResource];
    const uint8_t *b = d.bytes;
    uint16_t crc = 0xFFFF;
    if (d.length == 0x160) for (int i = 0; i < 0x15E; ++i) { crc ^= b[i]; for (int k = 0; k < 8; ++k) crc = (uint16_t)(crc & 1 ? crc >> 1 ^ 0xA001 : crc >> 1); }
    const BOOL ds = d.length == 0x160 && crc == (b[0x15E] | b[0x15F] << 8), game = ds && !memcmp(b + 12, "ASM", 3);
    [self say:[NSString stringWithFormat:@"%@: %@", from.lastPathComponent, !ds ? @"not a DS game" : !game ? @"another DS game" : b[15] == 'P' ? @"the European game: right" : @"the game, but not the European one"]];
}
- (void)pick
{
    UIDocumentPickerViewController *p = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[UTTypeData]];
    p.delegate = self;
    [self.window.rootViewController presentViewController:p animated:YES completion:nil];
}
- (void)documentPicker:(UIDocumentPickerViewController *)p didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls { [self rom:urls[0]]; }

- (void)work
{
    char s[256] = ""; size_t n = sizeof s;
    sysctlbyname("hw.machine", s, &n, NULL, 0);
    [self say:[NSString stringWithFormat:@"%s, iOS %@, %.1f GB", getenv("SIMULATOR_MODEL_IDENTIFIER") ?: s, UIDevice.currentDevice.systemVersion, NSProcessInfo.processInfo.physicalMemory / 1073741824.0]];
#if TARGET_OS_SIMULATOR
    setenv("MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS", "0", 0);         // the simulator's Metal ends the app over them
#endif
    uint8_t *mem = [self memory];
    if (mem) {
        void *l = dlopen("@rpath/game.dylib", RTLD_NOW);
        int (*go)(uint8_t *, char *, int) = l ? (int (*)(uint8_t *, char *, int))dlsym(l, "ios_lib") : NULL;
        if (!go) [self say:[NSString stringWithFormat:@"library made on Linux: %s", dlerror()]];
        else { const int bad = go(mem, s, sizeof s); [self say:[NSString stringWithFormat:@"library made on Linux: %@ (%s)", bad ? @"WRONG" : @"works", s]]; }
        if (!scene_start(mem)) [self say:@"renderer: no Vulkan"];
        else {
            const uint64_t t1 = host_clock_ns(0); const int drew = scene_save([self at:@"scene.ppm"].fileSystemRepresentation);
            [self say:[NSString stringWithFormat:@"renderer: %@ after %.1f s", drew ? @"drew the test picture" : @"NO PICTURE", (double)(host_clock_ns(0) - t1) / 1e9]];
            for (NSString *f in [NSFileManager.defaultManager contentsOfDirectoryAtPath:[self at:@""] error:nil]) if ([f.pathExtension.lowercaseString isEqual:@"nds"]) [self rom:[NSURL fileURLWithPath:[self at:f]]];
            __block CALayer *layer;
            dispatch_sync(dispatch_get_main_queue(), ^{ layer = self->view.layer; });
            pic_surface((__bridge void *)layer, w, h);
            for (int k = 0, cubes = 12; k < 3; ++k, cubes *= 10) {
                const uint64_t t0 = host_clock_ns(0); uint64_t t = t0; const uint32_t was = pic_shown();
                while (t - t0 < 4000000000ull) { scene_show((float)(t - t0) / 1e9f, cubes); t = host_clock_ns(0); }
                [self say:[NSString stringWithFormat:@"%d triangles, %dx%d: %.1f pictures a second (60 at most)", cubes * 12, w, h, (pic_shown() - was) * 1e9 / (double)(t - t0)]];
            }
        }
    }
    [self say:@"done"];
    for (const uint64_t t0 = host_clock_ns(0); mem && g_running;) scene_show((float)(host_clock_ns(0) - t0) / 1e9f, 12);
}
- (void)sceneDidEnterBackground:(UIScene *)s { g_running = NO; }

- (void)scene:(UIScene *)scene willConnectToSession:(UISceneSession *)session options:(UISceneConnectionOptions *)o
{
    self.window = [[UIWindow alloc] initWithWindowScene:(UIWindowScene *)scene];
    UIViewController *c = [UIViewController new];
    c.view = view = [Metal new];
    self.window.rootViewController = c;
    [self.window makeKeyAndVisible];
    all = [NSMutableString new];
    text = [UITextView new]; text.editable = NO; text.backgroundColor = [UIColor colorWithWhite:0 alpha:0.6]; text.textColor = UIColor.whiteColor; text.font = [UIFont monospacedSystemFontOfSize:12 weight:UIFontWeightRegular];
    __weak Trial *me = self;
    UIButton *b = [UIButton buttonWithConfiguration:[UIButtonConfiguration filledButtonConfiguration] primaryAction:[UIAction actionWithTitle:@"Choose your .nds file" image:nil identifier:nil handler:^(UIAction *a) { [me pick]; }]];
    text.translatesAutoresizingMaskIntoConstraints = b.translatesAutoresizingMaskIntoConstraints = NO;
    [view addSubview:text]; [view addSubview:b];
    UILayoutGuide *g = view.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[[text.leadingAnchor constraintEqualToAnchor:g.leadingAnchor], [text.topAnchor constraintEqualToAnchor:g.topAnchor constant:8], [text.widthAnchor constraintEqualToAnchor:g.widthAnchor multiplier:0.6],
        [text.heightAnchor constraintEqualToConstant:190], [b.trailingAnchor constraintEqualToAnchor:g.trailingAnchor constant:-8], [b.bottomAnchor constraintEqualToAnchor:g.bottomAnchor constant:-8]]];
    [view layoutIfNeeded];
    const CGFloat k = self.window.windowScene.screen.nativeScale;
    CAMetalLayer *l = (CAMetalLayer *)view.layer;
    l.contentsScale = k; w = (int)(view.bounds.size.width * k); h = (int)(view.bounds.size.height * k); l.drawableSize = CGSizeMake(w, h);
    [NSThread detachNewThreadWithBlock:^{ [me work]; }];
    if (!strcmp(getenv("SM64_TRIAL") ?: "", "pick")) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{ [me pick]; });
}
@end

int main(int n, char **a) { @autoreleasepool { return UIApplicationMain(n, a, nil, @"Trial"); } }
