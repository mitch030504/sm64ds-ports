// port/ios/setup.m -- the first start: the player chooses their .nds, the app gets Tango's release and makes the game out of both, here on the iPhone (phone/start.py), and signs it with the player's own certificate, which SideStore has.
// Everything stands in Library/Application Support/sm64ds: kit/ and game/. Without a window over it once the game is there.
#import <Python/Python.h>
#import <Security/Security.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <dlfcn.h>
#include <mach/mach.h>
#include <os/proc.h>
#include <pthread.h>
#include <sys/stat.h>
#import "shell.h"
int sign_library(const char *path, const char *p12, const char *password, const char *prov, char *said, int room);      // phone/sign.cpp

static NSString *in_app(NSString *n) { return [NSBundle.mainBundle.bundlePath stringByAppendingPathComponent:n]; }
NSString *setup_home(void)
{
    NSString *d = [NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES)[0] stringByAppendingPathComponent:@"sm64ds"];
    [NSFileManager.defaultManager createDirectoryAtPath:d withIntermediateDirectories:YES attributes:nil error:nil];
    [[NSURL fileURLWithPath:d] setResourceValue:@YES forKey:NSURLIsExcludedFromBackupKey error:nil];                     // it can all be made again. The saves are in Documents
    return d;
}
static NSString *text_of(NSString *p) { return [NSString stringWithContentsOfFile:p encoding:NSUTF8StringEncoding error:nil] ?: @""; }
static NSString *bare(NSString *s) { return [s stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]; }
static BOOL is_there(NSString *p) { return !access(p.fileSystemRepresentation, F_OK); }
static NSString *own(NSString *home) { return [home stringByAppendingPathComponent:@"launcher/launcher.dylib"]; }
static BOOL with_launcher(void) { return is_there(in_app(@"dev/net/id")); }
// as translate.py and launcher.py say it: nothing to do, as nearly always
static BOOL made(NSString *home)
{
    struct stat s;
    if (with_launcher()) {
        if (stat([home stringByAppendingPathComponent:@"kit/SM64DSLauncher.exe"].fileSystemRepresentation, &s) || !is_there(own(home)) || !is_there([home stringByAppendingPathComponent:@"launcher/SM64DSLauncher.Ava.dll"])) return NO;
        if (![text_of([home stringByAppendingPathComponent:@"launcher/made"]) isEqual:[NSString stringWithFormat:@"%@ %lld %lld %lld", bare(text_of(in_app(@"dev/net/id"))), (long long)s.st_size, s.st_mtimespec.tv_sec * 1000000000ll + s.st_mtimespec.tv_nsec, s.st_ctimespec.tv_sec * 1000000000ll + s.st_ctimespec.tv_nsec]]) return NO;
    }
    if (stat([home stringByAppendingPathComponent:@"kit/walk_window.exe"].fileSystemRepresentation, &s)) return NO;
    struct stat symbols;
    if (stat([home stringByAppendingPathComponent:@"kit/walk_window.symtab"].fileSystemRepresentation, &symbols) || !is_there([home stringByAppendingPathComponent:@"game/game.dylib"]) || !is_there([home stringByAppendingPathComponent:@"game/image.bin"])) return NO;
    NSString *want = [NSString stringWithFormat:@"%@ %lld %lld %lld %lld %lld %lld\n%@", bare(text_of(in_app(@"dev/base.id"))), (long long)s.st_size, s.st_mtimespec.tv_sec * 1000000000ll + s.st_mtimespec.tv_nsec, s.st_ctimespec.tv_sec * 1000000000ll + s.st_ctimespec.tv_nsec,
        (long long)symbols.st_size, symbols.st_mtimespec.tv_sec * 1000000000ll + symbols.st_mtimespec.tv_nsec, symbols.st_ctimespec.tv_sec * 1000000000ll + symbols.st_ctimespec.tv_nsec, bare(text_of(in_app(@"dev/game.id")))];
    return !is_there([home stringByAppendingPathComponent:@"game/benchmark-both"]) && [text_of([home stringByAppendingPathComponent:@"game/made"]) isEqual:want];
}
static BOOL has_rom(NSString *home)
{
    if (is_there([home stringByAppendingPathComponent:@"kit/extracted/dsd"])) return YES;
    for (NSString *n in [NSFileManager.defaultManager contentsOfDirectoryAtPath:[home stringByAppendingPathComponent:@"kit/PLACE YOUR ROM HERE"] error:nil]) if ([n.lowercaseString hasSuffix:@".nds"]) return YES;
    return NO;
}
static int footprint(void)
{
    task_vm_info_data_t v; mach_msg_type_number_t n = TASK_VM_INFO_COUNT;
    return task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&v, &n) ? 0 : (int)(v.phys_footprint >> 20);
}

// ---- the certificate, in the keychain of this device
static NSDictionary *key(void) { return @{(id)kSecClass: (id)kSecClassGenericPassword, (id)kSecAttrService: @"certificate"}; }
static void forget(void) { SecItemDelete((CFDictionaryRef)key()); }
static NSArray *certificate(void)
{
    NSMutableDictionary *q = key().mutableCopy; q[(id)kSecReturnData] = @YES; CFTypeRef r = NULL;
    if (SecItemCopyMatching((CFDictionaryRef)q, &r)) return nil;
    NSArray *a = [NSPropertyListSerialization propertyListWithData:CFBridgingRelease(r) options:0 format:nil error:nil];
    return [a isKindOfClass:NSArray.class] && a.count == 2 ? a : nil;
}

@interface Setup : UIView <UIDocumentPickerDelegate>
- (void *)open:(NSString *)lib;
@end
static __weak Setup *g_setup;
@implementation Setup { UILabel *text; UIProgressView *bar; UIButton *go; dispatch_semaphore_t done; NSString *rom; @public UIViewController *on; }
- (instancetype)initWithFrame:(CGRect)r
{
    if (!(self = [super initWithFrame:r])) return nil;
    done = dispatch_semaphore_create(0); self.backgroundColor = [UIColor colorWithRed:.09 green:.16 blue:.33 alpha:1]; self.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    UILabel *title = [UILabel new]; title.text = @"Super Mario 64 DS"; title.font = [UIFont preferredFontForTextStyle:UIFontTextStyleTitle1]; title.textColor = UIColor.whiteColor;
    text = [UILabel new]; text.font = [UIFont preferredFontForTextStyle:UIFontTextStyleBody]; text.textColor = UIColor.whiteColor; text.numberOfLines = 0; text.textAlignment = NSTextAlignmentCenter; [text setContentCompressionResistancePriority:UILayoutPriorityDefaultLow forAxis:UILayoutConstraintAxisVertical];      // a long error is cut, the button stays
    bar = [[UIProgressView alloc] initWithProgressViewStyle:UIProgressViewStyleDefault];
    UIButtonConfiguration *c = UIButtonConfiguration.filledButtonConfiguration; c.buttonSize = UIButtonConfigurationSizeLarge; go = [UIButton buttonWithConfiguration:c primaryAction:nil]; go.hidden = YES; [go addTarget:self action:@selector(tapped) forControlEvents:UIControlEventTouchUpInside];
    UIStackView *s = [[UIStackView alloc] initWithArrangedSubviews:@[title, text, bar, go]]; s.axis = UILayoutConstraintAxisVertical; s.alignment = UIStackViewAlignmentCenter; s.spacing = 18; s.translatesAutoresizingMaskIntoConstraints = NO; [self addSubview:s];
    [NSLayoutConstraint activateConstraints:@[[s.centerXAnchor constraintEqualToAnchor:self.centerXAnchor], [s.centerYAnchor constraintEqualToAnchor:self.centerYAnchor], [s.heightAnchor constraintLessThanOrEqualToAnchor:self.safeAreaLayoutGuide.heightAnchor constant:-16], [s.widthAnchor constraintLessThanOrEqualToAnchor:self.safeAreaLayoutGuide.widthAnchor constant:-40], [s.widthAnchor constraintLessThanOrEqualToConstant:620], [bar.widthAnchor constraintEqualToConstant:360]]];
    return self;
}
- (void)tapped { dispatch_semaphore_signal(done); }
- (void)fresh { BOOL more = YES; while (more) more = !dispatch_semaphore_wait(done, DISPATCH_TIME_NOW); }      // taps from before do not count
- (void)tell:(NSString *)t button:(NSString *)b part:(float)p
{
    dispatch_async(dispatch_get_main_queue(), ^{
        self->text.text = t; self->go.hidden = !b; self->bar.hidden = b != nil; self->bar.progress = p;
        if (b) { UIButtonConfiguration *c = self->go.configuration; c.title = b; self->go.configuration = c; }
    });
}
// from the game's thread: says it and waits for the button
- (void)ask:(NSString *)t button:(NSString *)b { fprintf(stderr, "[setup] asks: %s\n", t.UTF8String); [self fresh]; [self tell:t button:b part:0]; dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER); }

- (NSString *)choose
{
    rom = nil; [self fresh];
    dispatch_async(dispatch_get_main_queue(), ^{
        UIDocumentPickerViewController *p = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[UTTypeData] asCopy:YES]; p.delegate = self;
        [self->on presentViewController:p animated:YES completion:nil];
    });
    dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER); return rom;
}
- (void)documentPicker:(UIDocumentPickerViewController *)p didPickDocumentsAtURLs:(NSArray<NSURL *> *)u { rom = u.firstObject.path; dispatch_semaphore_signal(done); }
- (void)documentPickerWasCancelled:(UIDocumentPickerViewController *)p { dispatch_semaphore_signal(done); }

// ---- Python, once in this process
static PyObject *probe(PyObject *self, PyObject *args)
{
    const char *path;
    if (!PyArg_ParseTuple(args, "s", &path)) return NULL;
    void *lib = [g_setup open:@(path)];
    return PyLong_FromVoidPtr(lib);
}
static PyObject *say(PyObject *self, PyObject *args)
{
    const char *what; int n, of; if (!PyArg_ParseTuple(args, "sii", &what, &n, &of)) return NULL;
    static int most; const int now = footprint(); if (now > most + 50) fprintf(stderr, "[setup] %s, %d of %d: %d MB in use, %d MB left\n", what, n, of, most = now, (int)(os_proc_available_memory() >> 20));
    [g_setup tell:[@(what) stringByAppendingString:of ? [NSString stringWithFormat:@"\n%d of %d", n, of] : @""] button:nil part:of ? (float)n / of : 0]; Py_RETURN_NONE;
}
static PyObject *trial_play(PyObject *self, PyObject *bytes)
{
    const char *args = PyBytes_AsString(bytes);
    if (!args) return NULL;
    Py_BEGIN_ALLOW_THREADS
    app_play(args);
    Py_END_ALLOW_THREADS
    Py_RETURN_NONE;
}
static NSString *python(NSString *home, NSString *rom, NSString *kit)
{
    static PyMethodDef def = {"say", say, METH_VARARGS, NULL}; static PyThreadState *kept;
    if (!Py_IsInitialized()) {
        const size_t left = os_proc_available_memory() >> 20; const int cores = (int)NSProcessInfo.processInfo.activeProcessorCount, fit = left ? (int)(left / 420) : 3;      // measured: about 400 MB for each; iOS ends an app that takes too much
        setenv("J", [NSString stringWithFormat:@"%d", MAX(1, MIN(MIN(cores, 4), fit))].UTF8String, 0);
        setenv("MAKER", in_app(@"Frameworks/libmaker.dylib").UTF8String, 1); setenv("MAKER_CLANG", in_app(@"dev/clang").UTF8String, 1); setenv("MAKER_WORK", [home stringByAppendingPathComponent:@"work"].UTF8String, 1);
        setenv("SSL_CERT_FILE", in_app(@"dev/cacert.pem").UTF8String, 1); setenv("LIBCAPSTONE_PATH", in_app(@"Frameworks").UTF8String, 1);
#if TARGET_OS_SIMULATOR
        setenv("IOS", "simulator", 1);
#endif
        fprintf(stderr, "[setup] %d cores, %zu MB left, %s at a time\n", cores, left, getenv("J"));
        PyPreConfig pre; PyPreConfig_InitIsolatedConfig(&pre); pre.utf8_mode = 1;
        PyConfig c; PyConfig_InitIsolatedConfig(&c); PyStatus r = Py_PreInitialize(&pre);
        c.write_bytecode = 0; c.site_import = 0; c.use_system_logger = 0; c.module_search_paths_set = 1;
        if (!PyStatus_Exception(r)) r = PyConfig_SetBytesString(&c, &c.executable, NSBundle.mainBundle.executablePath.fileSystemRepresentation);       // its libraries are looked for beside it
        if (!PyStatus_Exception(r)) r = PyConfig_SetBytesString(&c, &c.home, in_app(@"dev/python").fileSystemRepresentation);
        for (NSString *n in @[@"python", @"python/lib-dynload", @"python/site-packages", @"src/port/android/tools", @"src/port/x86"]) {
            wchar_t *w = Py_DecodeLocale([in_app(@"dev") stringByAppendingPathComponent:n].fileSystemRepresentation, NULL);
            if (!PyStatus_Exception(r)) r = PyWideStringList_Append(&c.module_search_paths, w);
            PyMem_RawFree(w);
        }
        if (!PyStatus_Exception(r)) r = Py_InitializeFromConfig(&c);
        PyConfig_Clear(&c);
        if (PyStatus_Exception(r)) return [NSString stringWithFormat:@"The translator does not start: %s", r.err_msg ?: "?"];
    } else PyEval_RestoreThread(kept);
    if (kit) {
        static PyMethodDef play = {"play", trial_play, METH_O, NULL};
        PyObject *m = PyImport_ImportModule("benchmark"), *f = PyCFunction_New(&play, NULL);
        NSString *game = [home stringByAppendingPathComponent:@"game"];
        PyObject *o = m && f ? PyObject_CallMethod(m, "iphone", "ssO", kit.fileSystemRepresentation, game.fileSystemRepresentation, f) : NULL;
        if (!o) PyErr_Print();
        Py_XDECREF(o); Py_XDECREF(f); Py_XDECREF(m); kept = PyEval_SaveThread(); return nil;
    }
    static PyMethodDef openProbe = {"open_probe", probe, METH_VARARGS, NULL};
    PyObject *callback = PyCFunction_New(&openProbe, NULL);
    if (callback) { PySys_SetObject("open_probe", callback); Py_DECREF(callback); }
    PyObject *m = PyImport_ImportModule("start"), *f = PyCFunction_New(&def, NULL), *o = m && f ? PyObject_CallMethod(m, "make", "sszO", in_app(@"dev").fileSystemRepresentation, home.fileSystemRepresentation, rom.fileSystemRepresentation, f) : NULL;
    NSString *no = o ? @(PyUnicode_AsUTF8(o) ?: "?") : @"The translator broke off.";
    if (!o) PyErr_Print();
    Py_XDECREF(o); Py_XDECREF(f); Py_XDECREF(m); kept = PyEval_SaveThread(); return no;
}
struct Job { void *home, *rom, *no; };
static void *job(void *x) { @autoreleasepool { struct Job *j = x; j->no = (void *)CFBridgingRetain(python((__bridge NSString *)j->home, (__bridge NSString *)j->rom, nil)); } return NULL; }
- (NSString *)make:(NSString *)home rom:(NSString *)r
{
    struct Job j = {(__bridge void *)home, (__bridge void *)r, NULL}; pthread_t t; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 16 << 20);
    if (pthread_create(&t, &a, job, &j)) return @"The translator does not start.";
    pthread_join(t, NULL); fprintf(stderr, "[setup] done: %d MB in use\n", footprint());
    return CFBridgingRelease(j.no);
}

- (NSString *)sign:(NSString *)lib with:(NSArray *)who
{
    NSString *p = [NSTemporaryDirectory() stringByAppendingPathComponent:@"c.p12"], *new = [lib stringByAppendingString:@".new"]; char said[300] = "";
    unlink(new.fileSystemRepresentation);                 // a file of its own: iOS remembers of the old one that it was not signed
    if (![NSFileManager.defaultManager copyItemAtPath:lib toPath:new error:nil] || ![who[0] writeToFile:p options:NSDataWritingFileProtectionComplete error:nil]) return @"No free space is left on this device.";
    const int no = sign_library(new.fileSystemRepresentation, p.fileSystemRepresentation, [who[1] UTF8String], in_app(@"embedded.mobileprovision").fileSystemRepresentation, said, sizeof said);
    unlink(p.fileSystemRepresentation); if (!no) rename(new.fileSystemRepresentation, lib.fileSystemRepresentation);
    return no ? @(said) : nil;
}
- (void)store
{
    NSString *q = @"://certificate?callback_template=sm64ds-ports%3A%2F%2Fcertificate%3Fcert%3D%24%28BASE64_CERT%29%26password%3D%24%28PASSWORD%29";
    dispatch_async(dispatch_get_main_queue(), ^{
        [UIApplication.sharedApplication openURL:[NSURL URLWithString:[@"sidestore" stringByAppendingString:q]] options:@{} completionHandler:^(BOOL ok) {
            if (!ok) [UIApplication.sharedApplication openURL:[NSURL URLWithString:[@"altstore-classic" stringByAppendingString:q]] options:@{} completionHandler:^(BOOL yes) { if (!yes) [self tell:@"SideStore is not on this device. This app has to be installed with it: sidestore.io" button:@"Try again" part:0]; }];
        }];
    });
}

- (void *)run:(NSString *)home
{
    NSString *why = nil; BOOL asked = NO;
    while (!made(home)) {
        NSString *r = nil;
        if (why) [self ask:why button:@"Try again"];
        if (!has_rom(home)) {
            if (!asked) [self ask:@"Choose your own copy of the game: the European version, a .nds file.\n\nThe app then downloads Tango's PC version and makes the game for this device out of both. That can take 10 to 30 minutes, once." button:@"Choose my .nds file"];
            if (!(r = [self choose])) { asked = NO; continue; }
        }
        asked = YES; why = [self make:home rom:r];
        if (!why.length) why = made(home) ? nil : @"The game was made, but not for this version of the app.";
    }
    void *const game = [self open:[home stringByAppendingPathComponent:@"game/game.dylib"]]; if (with_launcher()) [self open:own(home)];
    return game;
}
- (void *)open:(NSString *)lib                                   // signs it when iOS wants that
{
    for (;;) {
        NSString *why = nil; void *l = dlopen(lib.fileSystemRepresentation, RTLD_NOW);
        if (l) return l;
        fprintf(stderr, "[setup] %s\n", dlerror());
        NSArray *who = certificate(); why = who ? [self sign:lib with:who] : nil;
        if (who && !why && (l = dlopen(lib.fileSystemRepresentation, RTLD_NOW))) return l;
        if (who) { if (!why) { fprintf(stderr, "[setup] signed, and still: %s\n", dlerror()); why = @"iOS does not take the game with this certificate."; } forget(); }
        [self ask:[NSString stringWithFormat:@"%@The game is made. iOS only runs what is signed with your own certificate, and SideStore has that.\n\nTap the button and choose Export. The certificate stays on this device.", why ? [why stringByAppendingString:@"\n\n"] : @""] button:@"Get it from SideStore"];
        while (!certificate()) { [self fresh]; [self store]; dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER); }
    }
}
@end

// SideStore's answer: sm64ds-ports://certificate?cert=BASE64&password=...
void setup_url(NSURL *u)
{
    if (![u.scheme isEqual:@"sm64ds-ports"] || ![u.host isEqual:@"certificate"]) return;
    NSString *cert = nil, *word = @"";
    for (NSURLQueryItem *i in [NSURLComponents componentsWithURL:u resolvingAgainstBaseURL:NO].queryItems) if ([i.name isEqual:@"cert"]) cert = i.value; else if ([i.name isEqual:@"password"]) word = i.value ?: @"";
    NSData *d = cert ? [[NSData alloc] initWithBase64EncodedString:cert options:0] : nil; if (!d) return;
    NSMutableDictionary *q = key().mutableCopy; forget();
    q[(id)kSecValueData] = [NSPropertyListSerialization dataWithPropertyList:@[d, word] format:NSPropertyListBinaryFormat_v1_0 options:0 error:nil]; q[(id)kSecAttrAccessible] = (id)kSecAttrAccessibleWhenUnlockedThisDeviceOnly;
    const OSStatus r = SecItemAdd((CFDictionaryRef)q, NULL); if (r) fprintf(stderr, "[setup] the keychain: %d\n", (int)r);
    [g_setup tapped];
}
// Tango's launcher has brought an update into the folder it works in, in place of the links to kit/: into kit/ with it. NO: the game and the launcher have to be made anew
BOOL setup_fresh(NSString *here)
{
    if (!with_launcher()) return YES;
    NSFileManager *const f = NSFileManager.defaultManager; NSString *const home = setup_home(), *const kit = [home stringByAppendingPathComponent:@"kit"]; struct stat s; BOOL news = NO;
    for (NSString *n in @[@"walk_window.exe", @"SM64DSLauncher.exe"]) news |= !lstat([here stringByAppendingPathComponent:n].fileSystemRepresentation, &s) && S_ISREG(s.st_mode);
    for (NSString *n in news ? [f contentsOfDirectoryAtPath:here error:nil] : @[]) {
        NSString *const a = [here stringByAppendingPathComponent:n], *const b = [kit stringByAppendingPathComponent:n];
        if ([n isEqual:@"settings.json"] || lstat(a.fileSystemRepresentation, &s) || !S_ISREG(s.st_mode) || !is_there(b)) continue;
        if (!rename(a.fileSystemRepresentation, b.fileSystemRepresentation)) symlink(b.fileSystemRepresentation, a.fileSystemRepresentation);
    }
    return made(home);
}
void setup_benchmark(NSString *kit)
{
    NSString *home = setup_home();
    if (!is_there(in_app(@"dev/base.id")) || is_there(in_app(@"Frameworks/game.dylib")) ||
        is_there([home stringByAppendingPathComponent:@"game/benchmark.json"]) ||
        is_there([kit stringByAppendingPathComponent:@"env.txt"])) return;
    python(home, nil, kit);
    chdir(kit.fileSystemRepresentation);
}

// From the game's thread. Open it, making it first when needed.
void *setup_game(UIViewController *on)
{
    if (!is_there(in_app(@"dev/base.id"))) return NULL;
    NSString *home = setup_home(); void *l;
    if (made(home) && (l = dlopen([home stringByAppendingPathComponent:@"game/game.dylib"].fileSystemRepresentation, RTLD_NOW)) && (!with_launcher() || dlopen(own(home).fileSystemRepresentation, RTLD_NOW))) return l;
    __block Setup *s; dispatch_sync(dispatch_get_main_queue(), ^{ s = [[Setup alloc] initWithFrame:on.view.bounds]; s->on = on; g_setup = s; [on.view addSubview:s]; });
    l = [s run:home]; dispatch_async(dispatch_get_main_queue(), ^{ [s removeFromSuperview]; }); return l;
}
