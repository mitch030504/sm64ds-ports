// port/ios/online.m -- what Tango's launcher does for playing online and what this app has to do itself, as the launcher does not run here: signing in, which happens on tangos.dev's own page in Safari's view (we never see a
// password), and asking the lobby for a world when the game wants one. That goes through two files, as with the launcher: save/online/join_request.json and join_plan.json.
#import <CommonCrypto/CommonDigest.h>
#import <SafariServices/SafariServices.h>
#import <Security/Security.h>
#include <arpa/inet.h>
#include <sys/select.h>
#include <sys/socket.h>
#import "shell.h"

static NSString *env(const char *n) { const char *v = getenv(n); return v && *v ? @(v) : nil; }
static NSString *text(NSDictionary *d, NSString *k) { id v = [d isKindOfClass:NSDictionary.class] ? d[k] : nil; return [v isKindOfClass:NSString.class] ? v : @""; }
static int number(NSDictionary *d, NSString *k, int none) { id v = [d isKindOfClass:NSDictionary.class] ? d[k] : nil; return [v isKindOfClass:NSNumber.class] ? [v intValue] : none; }
static BOOL only(NSString *s, NSString *of, NSUInteger least, NSUInteger most) { return s.length >= least && s.length <= most && [s rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:of].invertedSet].location == NSNotFound; }
#define AZ @"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"

// ---- asking. X86_NET_TO means here what it means to the game (x86/win_net.c): a test never reaches the real servers
static NSString *lobby(void) { NSString *t = env("X86_NET_TO"); return t ? [NSString stringWithFormat:@"http://%@/port/lobby", t] : env("SM64DS_LOBBY_URL") ?: @"https://tangos.dev/port/lobby"; }
static NSString *site(void) { NSString *t = env("X86_NET_TO"); return t ? [@"http://" stringByAppendingString:t] : @"https://tangos.dev"; }
static BOOL own_lobby(void) { return !env("X86_NET_TO") && env("SM64DS_LOBBY_URL"); }          // somebody else's: it does not get the player's tickets
static int ask(NSString *url, NSString *bearer, NSDictionary *body, NSDictionary **answer)     // the HTTP status, 0: nobody answered. Never on the main thread
{
    static NSURLSession *all; static dispatch_once_t once; dispatch_once(&once, ^{ all = [NSURLSession sessionWithConfiguration:NSURLSessionConfiguration.ephemeralSessionConfiguration]; });
    NSMutableURLRequest *r = [NSMutableURLRequest requestWithURL:[NSURL URLWithString:url] cachePolicy:NSURLRequestReloadIgnoringLocalCacheData timeoutInterval:10];
    r.HTTPMethod = @"POST"; r.HTTPBody = [NSJSONSerialization dataWithJSONObject:body options:0 error:nil]; [r setValue:@"application/json" forHTTPHeaderField:@"Content-Type"];
    if (bearer) [r setValue:[@"Bearer " stringByAppendingString:bearer] forHTTPHeaderField:@"Authorization"];
    __block int status = 0; __block NSDictionary *got; dispatch_semaphore_t done = dispatch_semaphore_create(0);
    [[all dataTaskWithRequest:r completionHandler:^(NSData *d, NSURLResponse *a, NSError *e) {
        id o = d.length && d.length < 1 << 20 ? [NSJSONSerialization JSONObjectWithData:d options:0 error:nil] : nil;
        got = [o isKindOfClass:NSDictionary.class] ? o : nil; status = [a isKindOfClass:NSHTTPURLResponse.class] ? (int)((NSHTTPURLResponse *)a).statusCode : 0;
        if (e) fprintf(stderr, "[online] %s: %s\n", r.URL.lastPathComponent.UTF8String, e.localizedDescription.UTF8String);
        dispatch_semaphore_signal(done);
    }] resume];
    dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
    if (answer) *answer = got;
    return status;
}

// ---- the account: {token, name, id}, in the keychain of this device. The token stays here; the game and the lobby get tickets, which run out
static NSDictionary *g_account; static NSObject *g_lock;
static NSDictionary *place(void) { return @{(id)kSecClass: (id)kSecClassGenericPassword, (id)kSecAttrService: @"account"}; }
static NSDictionary *account(void) { @synchronized (g_lock) { return g_account; } }
static BOOL keep(NSDictionary *a)                         // nil: forgets it
{
    @synchronized (g_lock) { g_account = a; }
    SecItemDelete((CFDictionaryRef)place());
    if (!a) return YES;
    NSMutableDictionary *q = place().mutableCopy; q[(id)kSecValueData] = [NSPropertyListSerialization dataWithPropertyList:a format:NSPropertyListBinaryFormat_v1_0 options:0 error:nil]; q[(id)kSecAttrAccessible] = (id)kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly;
    return !SecItemAdd((CFDictionaryRef)q, NULL);
}
NSString *online_name(void) { NSDictionary *a = account(); return !a ? nil : text(a, @"name").length ? text(a, @"name") : @"your account"; }
static volatile double g_until;                           // when the game's ticket runs out, 0: never
static NSString *ticket(NSDate **until)                   // a fresh one, or nil: a guest
{
    NSDictionary *a = account(), *r; if (!a) return nil;
    const int s = ask([site() stringByAppendingString:@"/api/game/auth/ticket"], text(a, @"token"), @{}, &r); NSString *t = text(r, @"ticket");
    if (s == 401 && a == account()) keep(nil);            // ended on the account's page
    fprintf(stderr, "[online] a ticket: %d%s\n", s, s == 401 ? ", signed out" : "");
    if (s != 200 || t.length < 8 || t.length > 500 || [t rangeOfCharacterFromSet:[NSCharacterSet characterSetWithRange:NSMakeRange(33, 94)].invertedSet].location != NSNotFound) return nil;
    if (until) { NSISO8601DateFormatter *f = [NSISO8601DateFormatter new]; NSString *e = text(r, @"expiresAt"); *until = [f dateFromString:e]; if (!*until) { f.formatOptions |= NSISO8601DateFormatWithFractionalSeconds; *until = [f dateFromString:e]; } }
    return t;
}
static void tell(NSString *n, NSString *v)                // the game reads both anew with everything it asks its server
{
    if (g_game.variable) g_game.variable([NSString stringWithFormat:@"%@=%@", n, v ?: @""].UTF8String); else if (v) setenv(n.UTF8String, v.UTF8String, 1); else unsetenv(n.UTF8String);
}
static void renew(void)
{
    NSDate *until = nil; NSString *t = own_lobby() ? nil : ticket(&until), *was = text(account(), @"id");
    tell(@"SM64DS_ACCOUNT_OFFLINE", !t && was.length ? was : nil); tell(@"SM64DS_ACCOUNT_TICKET", t);
    g_until = t ? until.timeIntervalSince1970 : account() && !own_lobby() ? NSDate.date.timeIntervalSince1970 + 180 : 0;         // not reached: another try in a minute
}

// ---- a world, when the game asks for one
static NSString *in_json(NSString *s)                     // as the launcher writes it
{
    NSMutableString *o = [NSMutableString new];
    for (NSUInteger i = 0; i < s.length; ++i) { const unichar c = [s characterAtIndex:i]; if (c < 32 || c > 126 || strchr("\"&'+<>\\`", c)) [o appendFormat:@"\\u%04X", c]; else [o appendFormat:@"%C", c]; }
    return o;
}
static NSString *nick(NSString *s)
{
    NSMutableString *o = [NSMutableString new];
    for (NSUInteger i = 0; i < s.length && o.length < 16; ++i) { const unichar c = [s characterAtIndex:i]; if (c >= 32 && c < 127 && c != ',' && c != '"') [o appendFormat:@"%C", c]; }
    return [o stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
}
static void put(NSString *f, NSString *s) { [[s stringByAppendingString:@"\n"] writeToFile:f atomically:YES encoding:NSUTF8StringEncoding error:nil]; }
static NSDictionary *file(NSString *f) { NSData *d = [NSData dataWithContentsOfFile:f]; id o = d.length ? [NSJSONSerialization JSONObjectWithData:d options:0 error:nil] : nil; return [o isKindOfClass:NSDictionary.class] ? o : nil; }
static NSString *install(void)                            // a number for this copy of the game, made up here
{
    for (NSString *f in @[@"save/lobby_install.txt", @"install_id.txt"]) { NSString *t = [[NSString stringWithContentsOfFile:f encoding:NSUTF8StringEncoding error:nil] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]; if (only(t, @"0123456789abcdef", 32, 32)) return t; }
    NSString *t = [NSUUID.UUID.UUIDString stringByReplacingOccurrencesOfString:@"-" withString:@""].lowercaseString;
    [t writeToFile:@"install_id.txt" atomically:YES encoding:NSUTF8StringEncoding error:nil]; return t;
}
static NSString *game(void)                               // which game this is, as the launcher says it
{
    NSDictionary *v = file(@"version.json"); NSString *tip = text(v, @"GameGitTip"), *n = text(v, @"GameVersion"); if (!n.length) n = @"unknown";
    if (tip.length >= 8 && only([tip substringToIndex:8], @"0123456789abcdefABCDEF", 8, 8)) n = [NSString stringWithFormat:@"%@-%@", n, [tip substringToIndex:8].lowercaseString];
    return n.length > 24 ? [n substringToIndex:24] : n;
}
static BOOL relay_ok(NSString *s) { NSArray *p = [s componentsSeparatedByString:@":"]; return s.length <= 64 && p.count == 2 && only(p[0], AZ @".", 1, 58) && only(p[1], @"0123456789", 1, 5); }
static NSString *words(int status, NSDictionary *a)
{
    NSString *why = @{@"signed_out": @"Your sign-in ran out. Sign in again from the title.", @"accounts_down": @"Accounts are down right now. Try again shortly.", @"name_needed": @"Pick a name first.", @"hdui_needed": @"Update the game to play online.",
        @"bad_game": @"The server does not take this version of the game. Check for an update.", @"bad_nick": @"That name has a character the lobby will not take.", @"full": @"The lobby server is full right now. Try again shortly.",
        @"busy": @"The lobby server is busy right now. Try again shortly.", @"ignored": @"Too many requests just now. Wait a few seconds."}[text(a, @"error")];
    return why ?: status ? [NSString stringWithFormat:@"No server could be found. (%d %@)", status, text(a, @"error")] : @"The lobby server could not be reached.";
}
static void roster(NSString *dir, NSString *code, NSDictionary *a)        // who is there and what they wear
{
    if (![a[@"roster"] isKindOfClass:NSArray.class]) return;
    NSMutableArray *all = [NSMutableArray new];
    for (NSDictionary *p in a[@"roster"]) {
        NSString *n = text(p, @"nick"), *who = text(p, @"accountId"); if (!n.length || n.length > 24 || all.count >= 32) continue;
        NSMutableArray *worn = [NSMutableArray new]; NSDictionary *on = p[@"equipped"];
        if ([on isKindOfClass:NSDictionary.class]) for (NSDictionary *c in on.allValues) {
            NSDictionary *slots = [c isKindOfClass:NSDictionary.class] ? c[@"slots"] : nil;
            if ([slots isKindOfClass:NSDictionary.class]) for (NSString *w in slots.allValues) if ([w isKindOfClass:NSString.class] && w.length && w.length <= 32 && worn.count < 32) { NSString *q = [NSString stringWithFormat:@"\"%@\"", in_json(w)]; if (![worn containsObject:q]) [worn addObject:q]; }
        }
        NSString *id_ = [who hasPrefix:@"acct_"] && only(who, AZ, 6, 36) ? [NSString stringWithFormat:@",\"accountId\":\"%@\"", who] : @"";
        [all addObject:[NSString stringWithFormat:@"{\"nick\":\"%@\",\"worn\":[%@]%@}", in_json(n), [worn componentsJoinedByString:@","], id_]];
    }
    put([dir stringByAppendingPathComponent:@"world_roster.json"], [NSString stringWithFormat:@"{\"v\":1,\"code\":\"%@\",\"roster\":[%@]}", code, [all componentsJoinedByString:@","]]);
}
static NSString *lobby_verb(NSString *v) { return [NSString stringWithFormat:@"%@/%@", lobby(), v]; }
static NSMutableDictionary *seat_wish(NSString *name, NSString *hdui)
{
    NSMutableDictionary *b = @{@"v": @9, @"nick": name, @"game": game(), @"install": install(), @"hdui": hdui}.mutableCopy; NSDictionary *s = file(@"settings.json"); NSString *body = text(s, @"YoshiColor").uppercaseString, *shoes = text(s, @"YoshiShoeColor").uppercaseString;
    if (only(body, @"0123456789ABCDEF", 6, 6) && only(shoes, @"0123456789ABCDEF", 6, 6)) { b[@"color"] = body; b[@"shoes"] = shoes; }
    NSString *t = own_lobby() ? nil : ticket(NULL); if (t) b[@"ticket"] = t;
    return b;
}
static void serve(void)
{
    NSString *dir = @"save/online", *req = @"save/online/join_request.json", *plan = @"save/online/join_plan.json", *code, *token; NSFileManager *fm = NSFileManager.defaultManager;
    NSMutableDictionary *wish; double last = 0; const long long began = (long long)(NSDate.date.timeIntervalSince1970 * 1000);
    [fm createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];
    for (NSString *f in @[req, plan, @"save/online/world_roster.json"]) [fm removeItemAtPath:f error:nil];
    for (;; usleep(250000)) @autoreleasepool {
        if (g_until && g_until - NSDate.date.timeIntervalSince1970 < 120) renew();
        NSDate *now = NSDate.date; NSDictionary *a; int s;
        if (code && fabs(now.timeIntervalSince1970 - last) >= 10) {             // this keeps the place
            last = now.timeIntervalSince1970; s = ask(lobby_verb(@"world_ping"), nil, @{@"v": @9, @"code": code, @"token": token}, &a);
            if (s == 200) roster(dir, code, a);
            else if ((s == 403 && [text(a, @"error") isEqual:@"not_a_member"]) || (s == 404 && [text(a, @"error") isEqual:@"no_such_world"])) {        // the app was away for longer than the lobby waits
                NSString *t = wish[@"ticket"] ? ticket(NULL) : nil; if (t) wish[@"ticket"] = t; else [wish removeObjectForKey:@"ticket"];
                s = ask(lobby_verb(@"world"), nil, wish, &a);
                if (s == 200 && [text(a, @"code") isEqual:code] && text(a, @"token").length) token = text(a, @"token"); else code = nil;
            }
        }
        if (access(req.fileSystemRepresentation, F_OK)) continue;
        NSDictionary *r = file(req); const long long stamp = [r[@"stamp"] isKindOfClass:NSNumber.class] ? [r[@"stamp"] longLongValue] : 0;
        if (number(r, @"v", 0) != 1 || ![text(r, @"mode") isEqual:@"adventure"] || stamp <= began) { [fm removeItemAtPath:req error:nil]; continue; }
        NSString *name = nick(text(r, @"nick")), *hdui = text(r, @"hdui"); if (!name.length) name = @"Player";
        if (!only(hdui, @"0123456789.", 1, 16)) hdui = @"1.8";                                   // the launcher's own answer to that
        wish = seat_wish(name, hdui); s = ask(lobby_verb(@"world"), nil, wish, &a);
        NSString *c = text(a, @"code"), *to = text(a, @"relay"), *k = text(a, @"token"); const int seat = number(a, @"want_seat", 255), no = number(a, @"world_no", 0);
        if (s == 200 && only(c, @"ABCDEFGHJKMNPQRSTUVWXYZ23456789", 8, 8) && relay_ok(to) && k.length) {
            NSString *mine = nick(text(a[@"you"], @"nick")); NSMutableString *p = [NSMutableString stringWithFormat:@"{\"relay\":\"%@\",\"code\":\"%@\",\"kind\":\"world\"", to, c];
            if (seat >= 0 && seat < 16) [p appendFormat:@",\"seat\":%d", seat];
            [p appendFormat:@",\"name\":\"%@\"", in_json(mine.length ? mine : name)];
            if (wish[@"color"]) [p appendFormat:@",\"color\":\"%@\",\"shoes\":\"%@\"", wish[@"color"], wish[@"shoes"]];
            put(plan, [NSString stringWithFormat:@"{\"v\":1,\"stamp\":%lld,\"ok\":true,\"server\":%d,\"plan\":%@}}", stamp, no, p]);
            code = c; token = k; last = NSDate.date.timeIntervalSince1970; [fm removeItemAtPath:@"save/online/world_roster.json" error:nil]; roster(dir, code, a);
        } else {
            NSString *e = text(a, @"error"); if (![@[@"signed_out", @"accounts_down", @"name_needed", @"hdui_needed"] containsObject:e]) e = nil;       // those the game knows itself
            put(plan, [NSString stringWithFormat:@"{\"v\":1,\"stamp\":%lld,\"ok\":false,\"why\":\"%@\"%@}", stamp, s == 200 ? @"The server's answer looked wrong. Try again." : words(s, a), e ? [NSString stringWithFormat:@",\"error\":\"%@\"", e] : @""]);
        }
        fprintf(stderr, "[online] a world: %d %s, server %d\n", s, text(a, @"error").UTF8String, no);
        [fm removeItemAtPath:req error:nil];
    }
}
void online_start(void)                                   // before the game is started, in its folder; not on the main thread
{
    g_lock = [NSObject new]; NSMutableDictionary *q = place().mutableCopy; q[(id)kSecReturnData] = @YES; CFTypeRef r = NULL; void (*const live)(const char *) = g_game.variable;
    if (!SecItemCopyMatching((CFDictionaryRef)q, &r)) { id a = [NSPropertyListSerialization propertyListWithData:CFBridgingRelease(r) options:0 format:nil error:nil]; if (text(a, @"token").length) g_account = a; }
    g_game.variable = NULL; if (g_account) renew(); g_game.variable = live;                       // the game takes them from us as it starts
    [NSThread detachNewThreadWithBlock:^{ serve(); }];
}

// ---- signing in. The page ends at http://127.0.0.1:PORT/cb?code=..&state=.., where this app waits
@interface SignIn : NSObject <SFSafariViewControllerDelegate>
@end
@implementation SignIn { @public volatile BOOL over; }
- (void)safariViewControllerDidFinish:(SFSafariViewController *)c { over = YES; }
@end
static NSString *chance(int n) { unsigned char r[64]; if (n > 64 || SecRandomCopyBytes(kSecRandomDefault, n, r)) abort(); NSMutableString *s = [NSMutableString new]; for (int i = 0; i < n; ++i) [s appendFormat:@"%C", [AZ characterAtIndex:r[i] & 63]]; return s; }
static NSString *heard(char *b, NSString *state, BOOL *cancelled, NSString **page)             // one request of the browser. The code, or nil
{
    b[strcspn(b, "\r\n")] = 0; char *u = strncmp(b, "GET ", 4) ? NULL : b + 4; if (!u) return nil;
    u[strcspn(u, " ")] = 0; NSURLComponents *c = [NSURLComponents componentsWithString:@(u) ?: @""]; if (![c.path isEqual:@"/cb"]) return nil;
    NSMutableDictionary *d = [NSMutableDictionary new]; for (NSURLQueryItem *i in c.queryItems) d[i.name] = i.value;
    if (![d[@"state"] isEqual:state]) return nil;         // not from the page we opened
    NSString *code = d[@"code"]; if (code.length && code.length < 512) { *page = @"Thank you. Back to the game."; return code; }
    *cancelled = YES; *page = @"Signing in was cancelled."; return nil;
}
static NSString *wait_code(int fd, NSString *state, SignIn *w)
{
    enum { MANY = 8 }; int p[MANY + 1] = {fd}, n[MANY + 1] = {0}, next = 0; static char b[MANY + 1][4096]; NSString *code; BOOL cancelled = NO; const NSTimeInterval end = NSProcessInfo.processInfo.systemUptime + 300;
    for (int i = 1; i <= MANY; ++i) p[i] = -1;                                                   // browsers open connections ahead and say nothing on them
    while (!code && !cancelled && !w->over && NSProcessInfo.processInfo.systemUptime < end) {
        fd_set in; FD_ZERO(&in); int top = 0; struct timeval t = {0, 250000};                     // not poll: iOS 15's hears nothing at all when one of the numbers is -1
        for (int i = 0; i <= MANY; ++i) if (p[i] >= 0) { FD_SET(p[i], &in); top = MAX(top, p[i]); }
        if (select(top + 1, &in, NULL, NULL, &t) <= 0) continue;
        for (int i = 1; i <= MANY && !code && !cancelled; ++i) if (p[i] >= 0 && FD_ISSET(p[i], &in)) {
            const ssize_t r = recv(p[i], b[i] + n[i], sizeof b[i] - 1 - n[i], 0); if (r > 0) { b[i][n[i] += r] = 0; if (!strstr(b[i], "\r\n\r\n") && n[i] < (int)sizeof b[i] - 1) continue; }
            if (r > 0) {
                NSString *page; code = heard(b[i], state, &cancelled, &page); NSString *h = page ? [NSString stringWithFormat:@"<!doctype html><meta name=viewport content='width=device-width'><p style='font:20px sans-serif;text-align:center;margin-top:20vh'>%@", page] : @"Not found.";
                const char *o = [NSString stringWithFormat:@"HTTP/1.1 %@\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %lu\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\n\r\n%@", page ? @"200 OK" : @"404 Not Found", (unsigned long)h.length, h].UTF8String;
                const int on = 1; setsockopt(p[i], SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on); send(p[i], o, strlen(o), 0);
            }
            close(p[i]); p[i] = -1;
        }
        if (FD_ISSET(fd, &in)) { const int s = accept(fd, NULL, NULL); if (s >= FD_SETSIZE) close(s); else if (s >= 0) { next = next % MANY + 1; if (p[next] >= 0) close(p[next]); p[next] = s; n[next] = 0; } }
    }
    for (int i = 1; i <= MANY; ++i) if (p[i] >= 0) close(p[i]);
    return code;
}
static void sign_in(UIViewController *on, void (^say)(NSString *))
{
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)}; socklen_t l = sizeof a; const int fd = socket(AF_INET, SOCK_STREAM, 0);          // nobody else in the network reaches it
    if (fd < 0 || fd >= FD_SETSIZE || bind(fd, (struct sockaddr *)&a, l) || listen(fd, 8) || getsockname(fd, (struct sockaddr *)&a, &l)) { if (fd >= 0) close(fd); say(@"This iPhone cannot offer the page for signing in."); return; }
    NSString *verifier = chance(64), *state = chance(32); unsigned char h[CC_SHA256_DIGEST_LENGTH]; CC_SHA256(verifier.UTF8String, 64, h);
    NSString *challenge = [[[[[NSData dataWithBytes:h length:sizeof h] base64EncodedStringWithOptions:0] stringByReplacingOccurrencesOfString:@"+" withString:@"-"] stringByReplacingOccurrencesOfString:@"/" withString:@"_"] stringByReplacingOccurrencesOfString:@"=" withString:@""];
    NSURL *u = [NSURL URLWithString:[NSString stringWithFormat:@"%@/auth/game?challenge=%@&state=%@&port=%d", site(), challenge, state, ntohs(a.sin_port)]];
    SignIn *w = [SignIn new]; SFSafariViewController *page = [[SFSafariViewController alloc] initWithURL:u]; page.delegate = w; page.dismissButtonStyle = SFSafariViewControllerDismissButtonStyleCancel; page.modalPresentationStyle = UIModalPresentationFullScreen;
    [on presentViewController:page animated:YES completion:nil];
    [NSThread detachNewThreadWithBlock:^{
        NSString *code = wait_code(fd, state, w), *said = @"Signing in was cancelled."; close(fd); NSDictionary *r;
        dispatch_async(dispatch_get_main_queue(), ^{ if (page.presentingViewController) [page dismissViewControllerAnimated:YES completion:nil]; });
        if (code) {
            const int s = ask([site() stringByAppendingString:@"/api/game/auth/token"], nil, @{@"code": code, @"verifier": verifier}, &r); NSString *t = text(r, @"token"); fprintf(stderr, "[online] signing in: %d\n", s);
            if (s == 200 && t.length && t.length < 4096) {
                const BOOL kept = keep(@{@"token": t, @"id": text(r, @"accountId"), @"name": number(r, @"nameValid", 0) ? text(r, @"displayName") : @""}); renew();
                said = [NSString stringWithFormat:@"Signed in as %@.%@", online_name() ?: @"your account", kept ? @"" : @" It could not be saved: next time you have to sign in again."];
            } else said = s ? @"Signing in did not go through. Try again." : @"tangos.dev could not be reached. Try again shortly.";
        }
        dispatch_async(dispatch_get_main_queue(), ^{ say(said); });
    }];
}
void online_sign(UIViewController *on, void (^say)(NSString *))
{
    NSString *name = online_name(); if (!name) { sign_in(on, say); return; }
    UIAlertController *a = [UIAlertController alertControllerWithTitle:[NSString stringWithFormat:@"Signed in as %@", name] message:nil preferredStyle:UIAlertControllerStyleAlert];
    [a addAction:[UIAlertAction actionWithTitle:@"Sign out" style:UIAlertActionStyleDestructive handler:^(UIAlertAction *_) {
        NSString *t = text(account(), @"token"); keep(nil); tell(@"SM64DS_ACCOUNT_TICKET", nil); tell(@"SM64DS_ACCOUNT_OFFLINE", nil); g_until = 0; say(@"Signed out.");
        [NSThread detachNewThreadWithBlock:^{ ask([site() stringByAppendingString:@"/api/game/auth/revoke"], t, @{}, NULL); }];
    }]];
    [a addAction:[UIAlertAction actionWithTitle:@"Stay signed in" style:UIAlertActionStyleCancel handler:nil]];
    [on presentViewController:a animated:YES completion:nil];
}
