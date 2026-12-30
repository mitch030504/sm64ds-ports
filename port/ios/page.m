// port/ios/page.m -- the page for signing in, on iOS before 17: as Safari's view (launch.m), but with page.js, without which GitHub's page for the second factor does not react there. Nothing of what is typed is read or kept;
// the cookies stay in this app. It closes when the page has come back to the launcher, at 127.0.0.1.
#import <SafariServices/SafariServices.h>
#import <WebKit/WebKit.h>
#import "shell.h"

static UIViewController *safari(NSURL *u) { SFSafariViewController *const s = [[SFSafariViewController alloc] initWithURL:u]; s.modalPresentationStyle = UIModalPresentationFullScreen; return s; }

@interface Page : UIViewController <WKNavigationDelegate, WKUIDelegate>
@end
@implementation Page { WKWebView *web; NSURL *first; UINavigationItem *top; }
- (instancetype)initWith:(NSURL *)u { if ((self = [super init])) { first = u; self.modalPresentationStyle = UIModalPresentationFullScreen; self.overrideUserInterfaceStyle = UIUserInterfaceStyleDark; } return self; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations { return UIInterfaceOrientationMaskLandscape; }
- (void)viewDidLoad
{
    [super viewDidLoad]; self.view.backgroundColor = UIColor.systemBackgroundColor;
    WKWebViewConfiguration *const c = [WKWebViewConfiguration new];
    NSString *const js = [NSString stringWithContentsOfFile:[NSBundle.mainBundle pathForResource:@"page" ofType:@"js"] encoding:NSUTF8StringEncoding error:nil];
    if (js) [c.userContentController addUserScript:[[WKUserScript alloc] initWithSource:js injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES]];
    web = [[WKWebView alloc] initWithFrame:CGRectZero configuration:c]; web.navigationDelegate = self; web.UIDelegate = self; web.allowsBackForwardNavigationGestures = YES;
    UINavigationBar *const bar = [UINavigationBar new]; top = [[UINavigationItem alloc] initWithTitle:first.host ?: @""];
    top.leftBarButtonItem = [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemDone target:self action:@selector(close)];
    top.rightBarButtonItem = [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemRefresh target:web action:@selector(reload)];
    bar.items = @[top]; UILayoutGuide *const g = self.view.safeAreaLayoutGuide;
    for (UIView *v in @[web, bar]) { v.translatesAutoresizingMaskIntoConstraints = NO; [self.view addSubview:v]; [v.leadingAnchor constraintEqualToAnchor:g.leadingAnchor].active = YES; [v.trailingAnchor constraintEqualToAnchor:g.trailingAnchor].active = YES; }
    [NSLayoutConstraint activateConstraints:@[[bar.topAnchor constraintEqualToAnchor:g.topAnchor], [web.topAnchor constraintEqualToAnchor:bar.bottomAnchor], [web.bottomAnchor constraintEqualToAnchor:self.view.bottomAnchor]]];
    [web loadRequest:[NSURLRequest requestWithURL:first]];
}
- (void)close { [self.presentingViewController dismissViewControllerAnimated:YES completion:nil]; }
- (void)webView:(WKWebView *)w decidePolicyForNavigationAction:(WKNavigationAction *)a decisionHandler:(void (^)(WKNavigationActionPolicy))d
{
    const BOOL google = a.targetFrame.mainFrame && [a.request.URL.host isEqual:@"accounts.google.com"]; d(google ? WKNavigationActionPolicyCancel : WKNavigationActionPolicyAllow); if (!google) return;
    UIViewController *const on = self.presentingViewController; NSURL *const u = first;       // Google wants Safari, which does react there: from the start, as the cookies are not shared
    [on dismissViewControllerAnimated:NO completion:^{ [on presentViewController:safari(u) animated:YES completion:nil]; }];
}
- (void)webView:(WKWebView *)w didCommitNavigation:(WKNavigation *)n { top.title = [w.URL.scheme isEqual:@"https"] ? [@"\U0001F512 " stringByAppendingString:w.URL.host ?: @""] : w.URL.host; }      // whose page it is, always in sight
- (void)webView:(WKWebView *)w didFinishNavigation:(WKNavigation *)n
{
    if ([w.URL.host isEqual:@"127.0.0.1"] && [w.URL.path isEqual:@"/cb"]) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{ [self close]; });
}
- (void)said:(NSError *)e { if (e.code != NSURLErrorCancelled && e.code != 102) { fprintf(stderr, "[page] %s\n", e.localizedDescription.UTF8String); top.title = e.localizedDescription; } }       // 102: the page went elsewhere
- (void)webView:(WKWebView *)w didFailProvisionalNavigation:(WKNavigation *)n withError:(NSError *)e { [self said:e]; }
- (void)webView:(WKWebView *)w didFailNavigation:(WKNavigation *)n withError:(NSError *)e { [self said:e]; }
- (WKWebView *)webView:(WKWebView *)w createWebViewWithConfiguration:(WKWebViewConfiguration *)c forNavigationAction:(WKNavigationAction *)a windowFeatures:(WKWindowFeatures *)f { [w loadRequest:a.request]; return nil; }       // a window of its own: here
@end
UIViewController *page_for(NSURL *u)
{
    if (@available(iOS 17, *)) {} else if ([u.query containsString:@"state="]) return [[Page alloc] initWith:u];          // signing in, not any page
    return safari(u);
}
