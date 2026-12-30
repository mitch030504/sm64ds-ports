// port/ios/signin.m -- the pages the launcher opens. Signing in ends at http://127.0.0.1:PORT/cb?code=..&state=.., where the launcher waits: in this iPhone's browser that works by itself. On another device that address leads nowhere,
// so there it is pasted into a page this app offers on the Wi-Fi (the QR code), and the app hands it to the launcher. We never see a password; the code is of no use without the launcher's own half of it.
#import <CoreImage/CIFilterBuiltins.h>
#import <SafariServices/SafariServices.h>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <stdatomic.h>
#include <sys/socket.h>
#import "shell.h"

static NSString *part(NSURLComponents *c, NSString *n) { for (NSURLQueryItem *i in c.queryItems) if ([i.name isEqual:n]) return i.value; return nil; }
static void safari(NSURL *u, UIViewController *on) { SFSafariViewController *const s = [[SFSafariViewController alloc] initWithURL:u]; s.modalPresentationStyle = UIModalPresentationFullScreen; [on presentViewController:s animated:YES completion:nil]; }
static void tell(NSURL *page, NSString *name, NSString *value, void (^heard)(BOOL))          // the launcher, as a browser on this iPhone would
{
    NSURLComponents *const p = [NSURLComponents componentsWithURL:page resolvingAgainstBaseURL:NO], *const c = [NSURLComponents componentsWithString:@"http://127.0.0.1/cb"];
    c.port = @(part(p, @"port").intValue); c.queryItems = @[[NSURLQueryItem queryItemWithName:name value:value], [NSURLQueryItem queryItemWithName:@"state" value:part(p, @"state")]];
    c.percentEncodedQuery = [c.percentEncodedQuery stringByReplacingOccurrencesOfString:@"+" withString:@"%2B"];         // a plain + would be read as a space
    [[NSURLSession.sharedSession dataTaskWithURL:c.URL completionHandler:^(NSData *d, NSURLResponse *r, NSError *e) {
        if (e) fprintf(stderr, "[signin] %s\n", e.localizedDescription.UTF8String);
        if (heard) heard(!e && ((NSHTTPURLResponse *)r).statusCode == 200);
    }] resume];
}
// what was pasted: the address the other device ended at. nil: not of this signing in
NSString *signin_code(NSString *pasted, NSURL *page)
{
    NSURLComponents *const c = [NSURLComponents componentsWithString:[pasted stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]];
    NSString *const code = part(c, @"code"), *const state = part([NSURLComponents componentsWithURL:page resolvingAgainstBaseURL:NO], @"state");
    return state.length && [part(c, @"state") isEqual:state] && code.length && code.length < 512 ? code : nil;
}
static NSString *wifi(void)
{
    struct ifaddrs *all, *i; NSString *at = nil; char b[INET_ADDRSTRLEN]; if (getifaddrs(&all)) return nil;
    for (i = all; i && !at; i = i->ifa_next) if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && !strcmp(i->ifa_name, "en0") && inet_ntop(AF_INET, &((struct sockaddr_in *)i->ifa_addr)->sin_addr, b, sizeof b)) at = @(b);
    freeifaddrs(all); return at;
}
static NSString *html(NSString *s) { return [[[s stringByReplacingOccurrencesOfString:@"&" withString:@"&amp;"] stringByReplacingOccurrencesOfString:@"\"" withString:@"&quot;"] stringByReplacingOccurrencesOfString:@"<" withString:@"&lt;"]; }
static NSString *asked(NSString *path, NSURL *page, NSString *wrong)
{
    return [NSString stringWithFormat:@"<h1>Sign in for the iPhone</h1>%@<ol><li><a href=\"%@\" target=_blank rel=\"noopener noreferrer\">Open the sign-in page of tangos.dev</a> and sign in.<li>Your browser then says that 127.0.0.1 cannot be reached. That is right.<li>Copy the whole address of that page (http://127.0.0.1...), come back here and paste it.</ol>"
        "<form method=post action=\"%@\"><input name=a aria-label=\"Address\" placeholder=\"http://127.0.0.1...\" autocomplete=off autocapitalize=off required><button>Send to the iPhone</button></form>", wrong, html(page.absoluteString), path];
}

@interface Other : UIViewController
@end
@implementation Other { NSURL *page; NSString *path; int fd; dispatch_source_t in; UILabel *text; UIImageView *qr; atomic_bool done; }
- (instancetype)initWith:(NSURL *)u { if ((self = [super init])) { page = u; fd = -1; self.modalPresentationStyle = UIModalPresentationFullScreen; self.overrideUserInterfaceStyle = UIUserInterfaceStyleDark; } return self; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations { return UIInterfaceOrientationMaskLandscape; }
- (NSString *)open                                              // the address of our page, or nil
{
    NSString *const at = wifi(); struct sockaddr_in a = {.sin_len = sizeof a, .sin_family = AF_INET}; socklen_t l = sizeof a; if (!at) return nil;
    fd = socket(AF_INET, SOCK_STREAM, 0); if (fd < 0 || bind(fd, (struct sockaddr *)&a, l) || listen(fd, 8) || getsockname(fd, (struct sockaddr *)&a, &l)) { if (fd >= 0) close(fd); fd = -1; return nil; }
    path = [@"/" stringByAppendingString:[[NSUUID.UUID.UUIDString stringByReplacingOccurrencesOfString:@"-" withString:@""] substringToIndex:16].lowercaseString];       // only who sees the code gets the page
    const int f = fd; __weak Other *const me = self; in = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ, f, 0, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0));
    dispatch_source_set_event_handler(in, ^{ const int c = accept(f, NULL, NULL); if (c >= 0) dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{ [me one:c]; close(c); }); });
    dispatch_source_set_cancel_handler(in, ^{ close(f); }); dispatch_resume(in);
    return [NSString stringWithFormat:@"http://%@:%d%@", at, ntohs(a.sin_port), path];
}
- (void)one:(int)c                                              // one request of the other device's browser
{
    const struct timeval t = {5, 0}; const int one = 1; setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t); setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &t, sizeof t); setsockopt(c, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
    char b[8192]; size_t n = 0; ssize_t r; char *body = NULL; long want = 0;
    while (n < sizeof b - 1 && (r = recv(c, b + n, sizeof b - 1 - n, 0)) > 0) {
        n += (size_t)r; b[n] = 0; if (!body && (body = strstr(b, "\r\n\r\n"))) { const char *const h = strcasestr(b, "\r\ncontent-length:"); want = h && h < body ? atol(h + 17) : 0; body += 4; }
        if (body && b + n - body >= want) break;
    }
    if (!body) return;
    NSString *const first = [NSString stringWithFormat:@"%.*s", (int)strcspn(b, "\r"), b]; NSString *say, *status = @"200 OK";
    if ([first hasPrefix:[NSString stringWithFormat:@"GET %@ ", path]]) say = asked(path, page, @"");
    else if ([first hasPrefix:[NSString stringWithFormat:@"POST %@ ", path]]) {
        NSString *const sent = [NSString stringWithUTF8String:body] ?: @"", *const a = [sent hasPrefix:@"a="] ? [[sent substringFromIndex:2] stringByReplacingOccurrencesOfString:@"+" withString:@" "].stringByRemovingPercentEncoding : nil, *const code = signin_code(a ?: @"", page);
        if (!code) say = asked(path, page, @"<p class=no>That is not the address of this sign-in. It starts with http://127.0.0.1 and has code= in it. Use the link below, not an older page.</p>");
        else {
            __block BOOL got = NO; dispatch_semaphore_t const s = dispatch_semaphore_create(0); tell(page, @"code", code, ^(BOOL ok) { got = ok; dispatch_semaphore_signal(s); }); dispatch_semaphore_wait(s, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC));
            say = got ? @"<h1>Sent</h1><p>Look at the iPhone. You can close this page.</p>" : @"<h1>Too late</h1><p>The launcher no longer waits for this sign-in. Press Cancel on the iPhone and sign in again.</p>";
            if (got) { atomic_store(&done, true); dispatch_async(dispatch_get_main_queue(), ^{ [self close]; }); }
        }
    } else { status = @"404 Not Found"; say = @"<p>Not found.</p>"; }
    NSData *const d = [[NSString stringWithFormat:@"<!doctype html><html lang=en><meta charset=utf-8><meta name=viewport content=\"width=device-width\"><title>Sign in for the iPhone</title><style>body{font:18px/1.5 system-ui,sans-serif;max-width:34em;margin:2em auto;padding:0 1em}input,button{font:inherit;padding:.5em;width:100%%;box-sizing:border-box;margin:.3em 0}.no{color:#b00020;background:#fff}</style>%@", say] dataUsingEncoding:NSUTF8StringEncoding];
    NSMutableData *const o = [[[NSString stringWithFormat:@"HTTP/1.1 %@\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %lu\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\n\r\n", status, (unsigned long)d.length] dataUsingEncoding:NSUTF8StringEncoding] mutableCopy]; [o appendData:d];
    for (size_t at = 0; at < o.length; at += (size_t)r) if ((r = send(c, (const char *)o.bytes + at, o.length - at, 0)) <= 0) return;
    shutdown(c, SHUT_WR); recv(c, b, sizeof b, 0);
}
- (void)viewDidLoad
{
    [super viewDidLoad]; self.view.backgroundColor = UIColor.systemBackgroundColor; NSString *const at = [self open];
    text = [UILabel new]; text.numberOfLines = 0; text.adjustsFontForContentSizeCategory = YES; text.font = [UIFont preferredFontForTextStyle:UIFontTextStyleBody];
    text.text = at ? [NSString stringWithFormat:@"Scan this with a device on the same Wi-Fi, or open this address there:\n\n%@\n\nIt explains the rest. Keep this open until you are done: the launcher waits 5 minutes.", at] : @"This needs Wi-Fi. Connect the iPhone to the same Wi-Fi as the other device and try again.";
    UIButton *const no = [UIButton buttonWithType:UIButtonTypeSystem]; [no setTitle:@"Cancel" forState:UIControlStateNormal]; no.titleLabel.font = [UIFont preferredFontForTextStyle:UIFontTextStyleHeadline]; [no addTarget:self action:@selector(cancel) forControlEvents:UIControlEventTouchUpInside]; [no.heightAnchor constraintGreaterThanOrEqualToConstant:44].active = YES;
    qr = [UIImageView new]; qr.contentMode = UIViewContentModeScaleAspectFit; qr.hidden = !at; qr.isAccessibilityElement = YES; qr.accessibilityLabel = @"QR code of the address";
    if (at) {
        CIFilter<CIQRCodeGenerator> *const f = CIFilter.QRCodeGenerator; f.message = [at dataUsingEncoding:NSUTF8StringEncoding]; f.correctionLevel = @"M";
        CIImage *const small = f.outputImage, *const big = [small imageByApplyingTransform:CGAffineTransformMakeScale(12, 12)]; CGImageRef const g = [[CIContext context] createCGImage:big fromRect:big.extent]; if (g) { qr.image = [UIImage imageWithCGImage:g]; CGImageRelease(g); }
    }
    UIStackView *const right = [[UIStackView alloc] initWithArrangedSubviews:@[text, no]], *const all = [[UIStackView alloc] initWithArrangedSubviews:@[qr, right]]; right.axis = UILayoutConstraintAxisVertical; right.spacing = 16; all.spacing = 24; all.alignment = UIStackViewAlignmentCenter;
    all.translatesAutoresizingMaskIntoConstraints = NO; [self.view addSubview:all]; UILayoutGuide *const g = self.view.safeAreaLayoutGuide;
    [NSLayoutConstraint activateConstraints:@[[all.leadingAnchor constraintEqualToAnchor:g.leadingAnchor constant:24], [all.trailingAnchor constraintEqualToAnchor:g.trailingAnchor constant:-24], [all.centerYAnchor constraintEqualToAnchor:g.centerYAnchor], [qr.widthAnchor constraintEqualToAnchor:qr.heightAnchor], [qr.heightAnchor constraintEqualToAnchor:g.heightAnchor multiplier:.8]]];
}
- (void)dealloc { if (in) dispatch_source_cancel(in); }
- (void)close { if (in) { dispatch_source_cancel(in); in = nil; } [self.presentingViewController dismissViewControllerAnimated:YES completion:nil]; }
- (void)cancel { if (!atomic_exchange(&done, true)) tell(page, @"error", @"cancelled", nil); [self close]; }
@end

void signin_page(NSURL *u, UIViewController *on)                                      // on the main thread: any page the launcher opens
{
    NSURLComponents *const c = [NSURLComponents componentsWithURL:u resolvingAgainstBaseURL:NO]; const int port = part(c, @"port").intValue;
    if (!part(c, @"state").length || !part(c, @"challenge").length || port <= 0 || port > 65535) { safari(u, on); return; }
    UIAlertController *const a = [UIAlertController alertControllerWithTitle:@"Sign in" message:@"On an older iOS some sign-in pages, such as GitHub's two-factor page, do not work in the iPhone's browser. Use another device then." preferredStyle:UIAlertControllerStyleAlert];
    [a addAction:[UIAlertAction actionWithTitle:@"On this iPhone" style:UIAlertActionStyleDefault handler:^(UIAlertAction *x) { safari(u, on); }]];
    [a addAction:[UIAlertAction actionWithTitle:@"On another device (QR code)" style:UIAlertActionStyleDefault handler:^(UIAlertAction *x) { [on presentViewController:[[Other alloc] initWith:u] animated:YES completion:nil]; }]];
    [a addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:^(UIAlertAction *x) { tell(u, @"error", @"cancelled", nil); }]];
    [on presentViewController:a animated:YES completion:nil];
}
