// port/ios/controls.m -- what lies over the game's picture; android/java/.../Controls.java, for UIKit: the same places, sizes and rules. In a level: a stick on the left, buttons on the right, between them a finger turns the
// camera and a tap is the DS's stylus. In menus the whole screen is the stylus. A gamepad makes all of it go away, a touch brings it back. The player can move, resize, hide and show every button.
#import "shell.h"

enum { LT = 1 << 16, RT = 1 << 17, STICK = 1 << 18, MORE = 1 << 19, CHAT = 1 << 20, PARTY = 1 << 21, DPAD = P_UP | P_DOWN | P_LEFT | P_RIGHT };
// side 0 left or top, 1 right or bottom; dx, dy from that corner
typedef struct { const char *id, *name, *say; int bit, sideX, sideY; CGFloat dx, dy, size; BOOL usual; CGFloat x, y, r, scale, ownX, ownY; BOOL on; __unsafe_unretained UITouch *finger; } Knob;       // ownX < 0: the usual place
static Knob g_knob[] = {
    {"stick", "", "", STICK, 0, 1, 120, 115, 62, YES}, {"a", "A", "jump", P_A, 1, 1, 76, 92, 38, YES}, {"b", "B", "punch", P_B, 1, 1, 162, 66, 33, YES}, {"rt", "RT", "crouch", RT, 1, 1, 100, 184, 33, YES},
    {"y", "Y", "look", P_Y, 1, 1, 166, 146, 25, YES}, {"lt", "LT", "camera", LT, 1, 1, 232, 50, 25, YES}, {"start", "II", "", P_START, 1, 0, 150, 30, 20, YES}, {"more", "\u2261", "", MORE, 0, 0, 170, 30, 20, YES},
    {"chat", "chat", "", CHAT, 0, 0, 225, 30, 22, YES}, {"party", "party", "", PARTY, 0, 0, 280, 30, 22, YES}, {"x", "X", "run", P_X, 1, 1, 222, 118, 27, NO}, {"lb", "LB", "", P_LB, 0, 1, 60, 220, 24, NO},
    {"rb", "RB", "", P_RB, 0, 1, 130, 220, 24, NO}, {"dpad", "", "", DPAD, 0, 1, 265, 90, 54, NO},
    {"r3", "R3", "view", P_R3, 1, 1, 290, 50, 22, NO}, {"back", "back", "", P_BACK, 1, 0, 205, 30, 20, NO},
};
enum { KNOBS = sizeof g_knob / sizeof *g_knob };
#define EACH(k) for (Knob *k = g_knob; k < g_knob + KNOBS; ++k)
static Knob *const S = g_knob;                            // the stick

@implementation Controls {
    int state, alpha, way; CGFloat speed; BOOL fixed, padUsed, shownInMenus, edit; Knob *chosen; CGPoint off;
    CGPoint stick, thumb;
    __unsafe_unretained UITouch *look, *pen; CGPoint lookAt, penAt; NSTimeInterval lookSince, asked; BOOL drags, pressed, rolls;
    // asked: when the d-pad or the party button was last pressed. The panel it opens is steered with the same buttons, so they stay
    UIView *bar; UILabel *line; UIImpactFeedbackGenerator *tick;
}
- (instancetype)initWithFrame:(CGRect)f
{
    if (!(self = [super initWithFrame:f])) return nil;
    self.multipleTouchEnabled = YES; self.opaque = NO; self.backgroundColor = UIColor.clearColor; self.contentMode = UIViewContentModeRedraw;
    self.isAccessibilityElement = YES; self.accessibilityLabel = @"The game"; self.accessibilityTraits = UIAccessibilityTraitAllowsDirectInteraction;
    tick = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleLight];
    line = [UILabel new]; line.textColor = UIColor.whiteColor; line.backgroundColor = [UIColor colorWithWhite:0 alpha:0.7]; line.textAlignment = NSTextAlignmentCenter; line.numberOfLines = 0; line.alpha = 0; line.font = [UIFont systemFontOfSize:15];
    [self addSubview:line];
    [self read];
    return self;
}
static NSString *key(Knob *k, const char *what) { return [NSString stringWithFormat:@"%s.%s", k->id, what]; }
static CGFloat number(NSString *name, CGFloat usual) { NSNumber *n = [NSUserDefaults.standardUserDefaults objectForKey:name]; return n ? n.doubleValue : usual; }
static void keep(NSString *name, CGFloat v) { [NSUserDefaults.standardUserDefaults setDouble:v forKey:name]; }
- (void)read
{
    alpha = (int)number(@"alpha", 55); speed = number(@"speed", 1); fixed = number(@"fixed", 0) != 0;
    EACH(k) { k->on = number(key(k, "on"), k->usual || (k->bit == DPAD && (number(@"up.on", 0) || number(@"left.on", 0)))) != 0; k->scale = number(key(k, "scale"), 1); k->ownX = number(key(k, "x"), -1); k->ownY = number(key(k, "y"), -1); }
}
- (void)keep:(Knob *)k
{
    k->ownX = k->x / self.bounds.size.width; k->ownY = k->y / self.bounds.size.height;
    keep(key(k, "on"), k->on); keep(key(k, "scale"), k->scale); keep(key(k, "x"), k->ownX); keep(key(k, "y"), k->ownY);
}
- (void)layoutSubviews { [super layoutSubviews]; [self place]; }
- (void)safeAreaInsetsDidChange { [super safeAreaInsetsDidChange]; [self place]; }
// The usual places are for a screen 360 points high or more; on a lower one all of it shrinks.
- (void)place
{
    const CGFloat w = self.bounds.size.width, h = self.bounds.size.height, s = MIN(1.35, MIN(h / 360, w / 640)); const UIEdgeInsets in = self.safeAreaInsets;
    if (w == 0) return;
    EACH(k) {
        k->r = k->size * s * k->scale;
        k->x = k->ownX >= 0 ? k->ownX * w : k->sideX == 0 ? in.left + k->dx * s : w - in.right - k->dx * s;
        k->y = k->ownY >= 0 ? k->ownY * h : k->sideY == 0 ? in.top + k->dy * s : h - k->dy * s;
        if (k->ownX < 0 && k->sideY == 0) { const CGFloat over = h * .25 + 24 * s - 150 * s; if (over > 0) k->x += k->sideX == 0 ? MAX(0, over - 20 * s) : -over; }       // beside the game's counters in both corners, which grow with the height
        if (k->ownX < 0 && !edit && !self.level) { if (k->bit == MORE) k->x = w * .43; }        // where the game's pages have no button of their own
    }
    [self setNeedsDisplay];
}

// ---- what is there now
- (BOOL)level { return (state & 3) == 1; }
- (BOOL)page { return (state & 33) == 32; }               // the choice of a star: it hears the stick and A only, not a tap
- (BOOL)online { return (state & 8) != 0; }
- (BOOL)there:(Knob *)k
{
    if (edit) return YES;
    if (k->bit == MORE) return !padUsed;                  // a gamepad opens it by holding its Options button
    if (padUsed) return NO;
    if (self.page && (k->bit == STICK || k->bit == P_A)) return YES;
    if (!k->on && ((k->bit & 15) == 0 || (self.level ? !self.online || (k->bit & (P_UP | P_DOWN)) == 0 : !shownInMenus))) return NO;        // the debug menu wants a d-pad, a party its up (invite, accept) and down (leave)
    if (k->bit == CHAT || k->bit == PARTY) return self.online && self.level;
    return self.level || shownInMenus;
}
- (void)pad:(BOOL)used
{
    if (padUsed == used) return;
    padUsed = used; [self letGo];
    if (used && !number(@"told", 0)) { keep(@"told", 1); [self say:@"Hold the Options button of the gamepad for the menu"]; }
}
- (void)step:(int)now
{
    if (now == state) return;
    const BOOL was = self.level, wasPage = self.page;
    state = now;
    if (was != self.level || wasPage != self.page) { shownInMenus = was && !self.page && CACurrentMediaTime() - asked < .7; [self letGo]; [self place]; }
    [self setNeedsDisplay];
}
- (void)tell
{
    int bits = 0;
    EACH(k) if (k->finger) bits |= k->bit == DPAD ? way : k->bit;
    const CGFloat r = MAX(1, S->r);
    const HostPad p = {!padUsed, (uint32_t)(bits & 0xFFFF), bits & LT ? 255 : 0, bits & RT ? 255 : 0, (int16_t)(thumb.x / r * 32767), (int16_t)(-thumb.y / r * 32767), 0, 0};
    if (g_on) g_game.pad(0, &p);
}
- (void)mouse:(CGPoint)p button:(int)b down:(BOOL)d { if (g_on) g_game.mouse((int)(p.x * self.pixels), (int)(p.y * self.pixels), b, d); }
- (void)letGo
{
    EACH(k) k->finger = nil;
    thumb = CGPointZero;
    if (drags) [self mouse:CGPointMake(-1, -1) button:2 down:NO];
    if (pen && pressed) [self mouse:CGPointMake(-1, -1) button:1 down:NO];
    look = pen = nil; drags = NO;
    [self tell]; [self setNeedsDisplay];
}

// ---- fingers
static int arm(CGFloat x, CGFloat y, CGFloat r) { return hypot(x, y) < r * .2 ? 0 : fabs(x) > fabs(y) ? x < 0 ? P_LEFT : P_RIGHT : y < 0 ? P_UP : P_DOWN; }       // of the d-pad, under the thumb
- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)e
{
    if (padUsed) [self pad:NO];
    for (UITouch *t in touches) if (edit) [self choose:[t locationInView:self]]; else [self down:t at:[t locationInView:self]];
}
- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)e
{
    for (UITouch *t in touches) {
        const CGPoint p = [t locationInView:self]; const CGSize z = self.bounds.size;
        if (!edit) [self moved:t to:p];
        else if (chosen) { chosen->x = MAX(chosen->r, MIN(z.width - chosen->r, p.x + off.x)); chosen->y = MAX(chosen->r, MIN(z.height - chosen->r, p.y + off.y)); [self setNeedsDisplay]; }
    }
}
- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)e { for (UITouch *t in touches) if (!edit) [self up:t at:[t locationInView:self]]; else if (chosen) [self keep:chosen]; }
- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)e { [self letGo]; }
static CGFloat far(CGPoint a, CGFloat x, CGFloat y) { return hypot(a.x - x, a.y - y); }
- (void)down:(UITouch *)t at:(CGPoint)p
{
    Knob *hit = NULL; CGFloat best = 1.3; const CGSize z = self.bounds.size;
    EACH(k) if (k->bit != STICK && [self there:k]) { const CGFloat f = far(p, k->x, k->y) / k->r; if (f < best && (k->bit != DPAD || f < 1.1)) { best = f; hit = k; } }
    if (hit) {
        if (hit->finger) return;
        hit->finger = t; [tick impactOccurred]; if (hit->bit == DPAD) { way = arm(p.x - hit->x, p.y - hit->y, hit->r); asked = CACurrentMediaTime(); }
        if (hit->bit <= RT) [self tell];
        [self setNeedsDisplay];
    } else if ([self there:S] && !S->finger && (self.level && !fixed ? p.x < z.width * .4 && p.y > z.height * .3 : far(p, S->x, S->y) < S->r * 1.4)) {
        S->finger = t; stick = self.level && !fixed ? p : CGPointMake(S->x, S->y);          // the stick stands where the thumb comes down
        [self moved:t to:p];
    } else if (self.level) {
        if (!look) { look = t; lookAt = p; lookSince = t.timestamp; }
    } else if (!pen) {
        pen = t; penAt = p; rolls = NO; _lastTouch = p.y;
        [self mouse:p button:0 down:NO];
        if ((pressed = (state & 2) == 0)) [self mouse:p button:1 down:YES];               // a menu waits: a tap, a slider, or a list to roll
    }
}
- (void)moved:(UITouch *)t to:(CGPoint)p
{
    enum { ROLL = 36 };                                   // so many points are one step of the PC's mouse wheel
    if (t == pen) {
        if (!pressed && !rolls && far(p, penAt.x, penAt.y) > 10) {
            if ((rolls = fabs(p.y - penAt.y) > fabs(p.x - penAt.x))) penAt.y = p.y; else { pressed = YES; [self mouse:penAt button:1 down:YES]; }
        }
        if (pressed) [self mouse:p button:0 down:NO];
        else if (rolls) { const int n = (int)((p.y - penAt.y) / ROLL); if (n) { penAt.y += n * ROLL; if (g_on) g_game.wheel(n); } }
    } else if (t == look) {
        if (!drags && far(p, lookAt.x, lookAt.y) > 8) { drags = YES; lookAt = p; [self mouse:CGPointMake(-1, -1) button:2 down:YES]; }
        else if (drags) {                                 // the PC's right mouse button. The game puts the pointer back after every look, so it wants to know how far, not where
            const CGFloat step = 1 / 2.5 / speed; const int dx = (int)lround((p.x - lookAt.x) / step), dy = (int)lround((p.y - lookAt.y) / step);
            lookAt.x += dx * step; lookAt.y += dy * step;
            if ((dx || dy) && g_on) g_game.by(dx, dy);
        }
    } else if (t == S->finger) {
        const CGFloat r = S->r; thumb = CGPointMake(p.x - stick.x, p.y - stick.y); const CGFloat n = hypot(thumb.x, thumb.y);
        if (n > r) {                                      // the stick comes along, so that turning round is as short as it was
            if (!fixed) { stick.x += thumb.x * (1 - r / n) * .6; stick.y += thumb.y * (1 - r / n) * .6; }
            thumb.x *= r / n; thumb.y *= r / n;
        }
        [self tell]; [self setNeedsDisplay];
    } else EACH(k) if (k->finger == t && k->bit <= RT) {   // a thumb slides from one button to the next; beside them all it keeps the last
        if (k->bit == DPAD) { const int now = arm(p.x - k->x, p.y - k->y, k->r); if (now != way) { way = now; if (now) [tick impactOccurred]; [self tell]; [self setNeedsDisplay]; } return; }
        EACH(o) if (o != k && o->bit <= RT && o->bit != DPAD && !o->finger && [self there:o] && far(p, o->x, o->y) < o->r) { k->finger = nil; o->finger = t; [tick impactOccurred]; [self tell]; [self setNeedsDisplay]; return; }
        return;
    }
}
- (void)up:(UITouch *)t at:(CGPoint)p
{
    __weak Controls *me = self;
    if (t == pen) {
        pen = nil;
        if (!pressed && !rolls) [self mouse:penAt button:1 down:YES];
        if (!rolls) [self mouse:CGPointMake(-1, -1) button:1 down:NO];
        if (!rolls && state & 4) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 400 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ Controls *c = me; if (c && c->state & 4) c.keyboard(); });       // still to be written after this tap
    } else if (t == look) {
        look = nil;
        if (drags) { drags = NO; [self mouse:CGPointMake(-1, -1) button:2 down:NO]; }
        else if (t.timestamp - lookSince < 0.3) {         // a tap: the DS's touch screen
            [self mouse:p button:0 down:NO]; [self mouse:p button:1 down:YES];
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 80 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ Controls *c = me; if (c && !c->pen) [c mouse:p button:1 down:NO]; });
            if (state & 4) self.keyboard();
        }
    } else EACH(k) if (k->finger == t) {
        k->finger = nil;
        if (k->bit == STICK) thumb = CGPointZero; else if (k->bit == MORE) [self more]; else if (k->bit == CHAT) { if (state & 4) self.keyboard(); else app_tap('T'); } else if (k->bit == PARTY) { asked = CACurrentMediaTime(); app_tap('O'); }
        [self tell]; [self setNeedsDisplay];
    }
}

#if TARGET_OS_SIMULATOR
// Documents/touch.txt instead of fingers, for tests: "MS down FINGER X Y" (in hundredths of the screen) or "MS down FINGER BUTTON [X Y]" (in its own radius from its middle), "MS move FINGER X Y", "MS up FINGER X Y", "MS key VK", "MS close 0" (the keyboard)
- (void)script
{
    [NSThread detachNewThreadWithBlock:^{                 // each waits for the one before, and the time between them stays: dispatch_after may be a tenth late, and a slow Mac stands still for seconds when the keyboard comes
    NSMutableDictionary<NSNumber *, UITouch *> *all = [NSMutableDictionary new]; int gone = 0;
    for (NSString *l in [[NSString stringWithContentsOfFile:@"touch.txt" encoding:NSUTF8StringEncoding error:nil] componentsSeparatedByString:@"\n"]) {
        int ms, n; char what[8], at[16] = ""; double y = 0, z = 0;
        if (sscanf(l.UTF8String, "%d %7s %d %15s %lf %lf", &ms, what, &n, at, &y, &z) < 3) continue;
        NSString *w = @(what), *name = @(at);
        if (ms > gone) { usleep((useconds_t)(ms - gone) * 1000); gone = ms; }
        dispatch_sync(dispatch_get_main_queue(), ^{
            if ([w isEqual:@"key"]) { app_tap(n); return; }
            if ([w isEqual:@"close"]) { [UIApplication.sharedApplication sendAction:@selector(resignFirstResponder) to:nil from:nil forEvent:nil]; return; }     // the keyboard, as its own key does
            CGPoint p = CGPointMake(name.doubleValue / 100 * self.bounds.size.width, y / 100 * self.bounds.size.height);
            EACH(k) if ([name isEqual:@(k->id)]) p = CGPointMake(k->x + y * k->r, k->y + z * k->r);
            if (!all[@(n)]) all[@(n)] = [UITouch new];
            if ([w isEqual:@"down"]) [self down:all[@(n)] at:p]; else if ([w isEqual:@"move"]) [self moved:all[@(n)] to:p]; else [self up:all[@(n)] at:p];
        });
    }
    }];
}
#endif

// ---- the picture
- (void)drawRect:(CGRect)all
{
    const CGContextRef c = UIGraphicsGetCurrentContext();
    UIColor *(^dark)(CGFloat) = ^(CGFloat a) { return [UIColor colorWithRed:20 / 255. green:24 / 255. blue:40 / 255. alpha:a]; };
    void (^ring)(CGFloat, CGFloat, CGFloat) = ^(CGFloat x, CGFloat y, CGFloat r) { CGContextStrokeEllipseInRect(c, CGRectMake(x - r, y - r, 2 * r, 2 * r)); };
    void (^disc)(CGFloat, CGFloat, CGFloat) = ^(CGFloat x, CGFloat y, CGFloat r) { CGContextFillEllipseInRect(c, CGRectMake(x - r, y - r, 2 * r, 2 * r)); };
    void (^write)(const char *, CGFloat, CGFloat, CGFloat, CGFloat) = ^(const char *s, CGFloat x, CGFloat y, CGFloat size, CGFloat a) {
        NSString *t = @(s); NSShadow *w = [NSShadow new]; w.shadowBlurRadius = 2; w.shadowColor = dark(.8);
        NSDictionary *how = @{NSFontAttributeName: [UIFont boldSystemFontOfSize:size], NSForegroundColorAttributeName: [UIColor colorWithWhite:1 alpha:a], NSShadowAttributeName: w}; const CGSize z = [t sizeWithAttributes:how];
        [t drawAtPoint:CGPointMake(x - z.width / 2, y - z.height / 2) withAttributes:how];
    };
    CGContextSetLineWidth(c, 1.5);
    EACH(k) {
        if (![self there:k]) continue;
        const BOOL held = k->finger != nil, stk = k->bit == STICK; const CGFloat x = stk && held ? stick.x : k->x, y = stk && held ? stick.y : k->y;
        const CGFloat full = (edit ? k->on ? 1 : .35 : k->bit == MORE && !self.level ? .5 : 1) * (edit ? .8 : alpha / 100.);
        if (k->bit == DPAD) {
            const CGFloat r = k->r, w = r * .34; UIBezierPath *const b = [UIBezierPath new]; [b moveToPoint:CGPointMake(-w, -r)];
            const CGPoint all[] = {{w, -r}, {w, -w}, {r, -w}, {r, w}, {w, w}, {w, r}, {-w, r}, {-w, w}, {-r, w}, {-r, -w}, {-w, -w}}; for (int i = 0; i < 11; ++i) [b addLineToPoint:all[i]]; [b closePath];
            CGContextSaveGState(c); CGContextTranslateCTM(c, x, y); [dark(full / 3) setFill]; [b fill];
            [dark(full / 2) setStroke]; b.lineWidth = 4.5; [b stroke]; [(k == chosen ? [UIColor colorWithRed:1 green:200 / 255. blue:40 / 255. alpha:1] : [UIColor colorWithWhite:1 alpha:full]) setStroke]; b.lineWidth = 1.5; [b stroke];
            const int arms[] = {P_UP, P_RIGHT, P_DOWN, P_LEFT};
            for (int i = 0; i < 4; ++i, CGContextRotateCTM(c, M_PI_2)) {
                if (held && way == arms[i]) { [dark(MIN(1, full * 1.5)) setFill]; CGContextFillRect(c, CGRectMake(-w, -r, 2 * w, r - w)); }
                UIBezierPath *const a = [UIBezierPath new]; [a moveToPoint:CGPointMake(0, -r * .82)]; [a addLineToPoint:CGPointMake(r * .17, -r * .55)]; [a addLineToPoint:CGPointMake(-r * .17, -r * .55)]; [a closePath]; [[UIColor colorWithWhite:1 alpha:MIN(1, full * 1.25)] setFill]; [a fill];
            }
            CGContextRestoreGState(c); continue;
        }
        [dark(held && !stk ? MIN(1, full * 1.5) : full / 3) setFill]; disc(x, y, k->r);
        [dark(full * 2 / 3) setStroke]; ring(x, y, k->r + 1.5);                          // a dark rim, or it is lost on snow and paper
        [(k == chosen ? [UIColor colorWithRed:1 green:200 / 255. blue:40 / 255. alpha:1] : [UIColor colorWithWhite:1 alpha:full]) setStroke]; ring(x, y, k->r);
        if (stk) { [[UIColor colorWithWhite:1 alpha:full * 2 / 3] setFill]; disc(x + (held ? thumb.x : 0), y + (held ? thumb.y : 0), k->r * .42); continue; }
        const CGFloat a = MIN(1, full * 1.25);
        write(k->name, x, *k->say ? y - k->r * .17 : y, k->r * (strlen(k->name) > 3 ? .6 : .8), a);
        if (*k->say) write(k->say, x, y + k->r * .45, k->r * .42, a);
    }
}
- (void)say:(NSString *)s
{
    line.text = s;
    const CGSize z = [line sizeThatFits:CGSizeMake(self.bounds.size.width * .7, 200)]; line.bounds = CGRectMake(0, 0, z.width + 24, z.height + 12); line.center = CGPointMake(CGRectGetMidX(self.bounds), self.bounds.size.height * .8);
    [line.layer removeAllAnimations]; line.alpha = 1;
    [UIView animateWithDuration:0.5 delay:2.5 options:UIViewAnimationOptionAllowUserInteraction animations:^{ self->line.alpha = 0; } completion:nil];
    UIAccessibilityPostNotification(UIAccessibilityAnnouncementNotification, s);
}

// ---- the panel behind the three lines. shortcut: a gamepad opens it, but choosing takes a finger, UIKit's own sheets do not hear a gamepad on an iPhone; a panel of our own if players ask
- (BOOL)debug                                             // the game's own setting; without it the game does not hear these keys. It keeps settings.json up to date itself
{
    NSData *d = [NSData dataWithContentsOfFile:@"settings.json"]; NSDictionary *s = d ? [NSJSONSerialization JSONObjectWithData:d options:0 error:nil] : nil;
    return [s isKindOfClass:NSDictionary.class] && [s[@"DebugMenu"] isKindOfClass:NSNumber.class] && [s[@"DebugMenu"] boolValue];
}
- (void)more
{
    UIViewController *top = self.window.rootViewController;
    if (edit) { [self done]; return; }
    if (top.presentedViewController) { [top dismissViewControllerAnimated:YES completion:nil]; return; }
    __weak Controls *me = self;
    UIAlertController *a = [UIAlertController alertControllerWithTitle:nil message:nil preferredStyle:UIAlertControllerStyleActionSheet];
    void (^add)(NSString *, void (^)(Controls *)) = ^(NSString *name, void (^what)(Controls *)) { [a addAction:[UIAlertAction actionWithTitle:name style:UIAlertActionStyleDefault handler:^(UIAlertAction *_) { Controls *c = me; if (c) what(c); }]]; };
    void (^press)(NSString *, int) = ^(NSString *name, int vk) { add(name, ^(Controls *c) { app_tap(vk); }); };
    add(@"Keyboard", ^(Controls *c) { c.keyboard(); });
    if (!self.level) add(shownInMenus ? @"Hide the buttons" : @"Show the buttons", ^(Controls *c) { c->shownInMenus = !c->shownInMenus; [c letGo]; });
    press(@"Change the camera", 'V'); press(@"Photo mode", 'P'); press(@"Take a picture", 0x71); press(@"Hide the display", 0x70); press(@"Map", 'M');
    if (self.online) press(@"Players list", 0x09);
    if (!self.debug) add(@"Save states, cheats", ^(Controls *c) { [c say:@"Turn on Debug menu first: pause, the wrench, Game. Then save states, changing character and the debug menu are here."]; });
    else { if (!self.online) { press(@"Save state", 0x77); press(@"Load state", 0x78); press(@"Change character", 0x73); } press(@"Debug menu", 0x74); }
    press(@"Speed and place", 0x72);
    if ([NSBundle.mainBundle pathForResource:@"game" ofType:@"dylib" inDirectory:@"Frameworks"]) {
        add(@"Performance tests", ^(Controls *c) { [c say:@"Performance tests require the app that builds the game on this device."]; });
    } else {
        add(@"Run benchmark again", ^(Controls *c) {
            [NSFileManager.defaultManager removeItemAtPath:[setup_home() stringByAppendingPathComponent:@"game/benchmark.json"] error:nil];
            [c say:@"Quit and press Play to test graphics."];
        });
        add(@"Rebuild and run both tests", ^(Controls *c) {
            NSString *dir = [setup_home() stringByAppendingPathComponent:@"game"];
            [@"" writeToFile:[dir stringByAppendingPathComponent:@"benchmark-both"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
            [c say:@"Close and reopen the app to rebuild and test."];
        });
    }
    add(@"Buttons, stick, camera speed", ^(Controls *c) { [c letGo]; c->edit = YES; c->chosen = NULL; [c place]; [c editor]; });
    [a addAction:[UIAlertAction actionWithTitle:@"Quit" style:UIAlertActionStyleDestructive handler:^(UIAlertAction *_) { if (g_on) g_game.quit(); }]];
    [a addAction:[UIAlertAction actionWithTitle:@"Go on" style:UIAlertActionStyleCancel handler:nil]];
    a.popoverPresentationController.sourceView = self; a.popoverPresentationController.sourceRect = CGRectMake(g_knob[7].x, g_knob[7].y, 1, 1);        // an iPad wants to know where
    [self letGo];
    [top presentViewController:a animated:YES completion:nil];
}

// ---- moving the buttons
- (void)editor
{
    [bar removeFromSuperview];
    __weak Controls *me = self;
    NSMutableArray *all = [NSMutableArray new];
    void (^add)(NSString *, void (^)(Controls *)) = ^(NSString *name, void (^what)(Controls *)) {
        UIButtonConfiguration *how = [UIButtonConfiguration grayButtonConfiguration]; how.title = name; how.buttonSize = UIButtonConfigurationSizeSmall; how.baseForegroundColor = UIColor.whiteColor;
        [all addObject:[UIButton buttonWithConfiguration:how primaryAction:[UIAction actionWithHandler:^(UIAction *_) { Controls *c = me; if (c) what(c); }]]];
    };
    void (^size)(Controls *, CGFloat) = ^(Controls *c, CGFloat by) { if (c->chosen) { c->chosen->scale = MAX(.6, MIN(2.2, c->chosen->scale * by)); [c keep:c->chosen]; [c place]; } };
    void (^clear)(Controls *, int) = ^(Controls *c, int by) { c->alpha = MAX(15, MIN(100, c->alpha + by)); keep(@"alpha", c->alpha); [c say:[NSString stringWithFormat:@"%d %%", c->alpha]]; };
    void (^camera)(Controls *, CGFloat) = ^(Controls *c, CGFloat to) { c->speed = MAX(.25, MIN(3, to)); keep(@"speed", c->speed); [c say:[NSString stringWithFormat:@"Camera %ld %%", lround(c->speed * 100)]]; };
    add(@"Smaller", ^(Controls *c) { size(c, .9); }); add(@"Larger", ^(Controls *c) { size(c, 1 / .9); });
    add(@"On / off", ^(Controls *c) { if (c->chosen && c->chosen->bit != MORE) { c->chosen->on = !c->chosen->on; [c keep:c->chosen]; [c setNeedsDisplay]; } });
    add(@"Fainter", ^(Controls *c) { clear(c, -10); }); add(@"Clearer", ^(Controls *c) { clear(c, 10); });
    add(@"Camera slower", ^(Controls *c) { camera(c, c->speed / 1.2); }); add(@"Camera faster", ^(Controls *c) { camera(c, c->speed * 1.2); });
    add(fixed ? @"Let the stick follow" : @"Keep the stick still", ^(Controls *c) { c->fixed = !c->fixed; keep(@"fixed", c->fixed); [c say:c->fixed ? @"The stick stays where it is" : @"The stick comes to your thumb"]; [c editor]; });
    add(@"As it was", ^(Controls *c) { [NSUserDefaults.standardUserDefaults removePersistentDomainForName:NSBundle.mainBundle.bundleIdentifier]; keep(@"told", 1); [c read]; c->chosen = NULL; [c place]; [c editor]; });
    add(@"Done", ^(Controls *c) { [c done]; });
    const NSUInteger half = (all.count + 1) / 2;
    UIStackView *rows = [UIStackView new]; rows.axis = UILayoutConstraintAxisVertical; rows.spacing = 6; rows.alignment = UIStackViewAlignmentCenter;
    for (int r = 0; r < 2; ++r) { UIStackView *s = [[UIStackView alloc] initWithArrangedSubviews:[all subarrayWithRange:r ? NSMakeRange(half, all.count - half) : NSMakeRange(0, half)]]; s.spacing = 6; [rows addArrangedSubview:s]; }
    bar = rows; rows.translatesAutoresizingMaskIntoConstraints = NO; [self addSubview:rows];
    [NSLayoutConstraint activateConstraints:@[[rows.centerXAnchor constraintEqualToAnchor:self.centerXAnchor], [rows.topAnchor constraintEqualToAnchor:self.safeAreaLayoutGuide.topAnchor constant:50]]];
}
- (void)done { edit = NO; chosen = NULL; [bar removeFromSuperview]; bar = nil; [self place]; }
- (void)choose:(CGPoint)p
{
    CGFloat best = 1.4; chosen = NULL;
    EACH(k) { const CGFloat f = far(p, k->x, k->y) / k->r; if (f < best) { best = f; chosen = k; } }
    if (chosen) off = CGPointMake(chosen->x - p.x, chosen->y - p.y);
    [self setNeedsDisplay];
}
@end
