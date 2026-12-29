// port/ios/keys.m -- a gamepad and a real keyboard, as Windows would tell the game: android/java/.../Keys.java for iOS
#import <GameController/GameController.h>
#import "shell.h"

// USB's numbers for keys, from A on: UIKeyboardHIDUsage
int keys_vk(long k)
{
    static const uint8_t from40[] = {0x0D, 0x1B, 0x08, 0x09, 0x20, 0xBD, 0xBB, 0xDB, 0xDD, 0xDC, 0, 0xBA, 0xDE, 0xC0, 0xBC, 0xBE, 0xBF}, from73[] = {0x2D, 0x24, 0x21, 0x2E, 0x23, 0x22, 0x27, 0x25, 0x28, 0x26}, from224[] = {0xA2, 0xA0, 0xA4, 0, 0xA3, 0xA1, 0xA5};
    if (k >= 4 && k <= 29) return 'A' + (int)k - 4;
    if (k >= 30 && k <= 38) return '1' + (int)k - 30;
    if (k == 39) return '0';
    if (k >= 40 && k < 40 + (long)sizeof from40) return from40[k - 40];
    if (k >= 58 && k <= 69) return 0x70 + (int)k - 58;
    if (k >= 73 && k < 73 + (long)sizeof from73) return from73[k - 73];
    if (k == 88) return 0x0D;
    if (k >= 89 && k <= 97) return 0x61 + (int)k - 89;
    if (k == 98) return 0x60;
    if (k >= 224 && k < 224 + (long)sizeof from224) return from224[k - 224];
    return 0;
}

static HostPad g_pad; static __weak Controls *g_controls; static NSUInteger g_waits;
static void say(void) { if (g_on) g_game.pad(1, &g_pad); }
// Options (Select) held for half a second is the app's menu. Let go before that it is the game's own.
static void back(BOOL down)
{
    static BOOL was; if (down == was) return;
    was = down;
    const NSUInteger now = ++g_waits; static BOOL waits;
    if (down) { waits = YES; dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 500 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ if (g_waits == now) { waits = NO; [g_controls more]; } }); return; }
    if (!waits) return;
    waits = NO; g_pad.buttons |= P_BACK; say();
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 90 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ g_pad.buttons &= ~(uint32_t)P_BACK; say(); });
}
static void heard(GCExtendedGamepad *p)
{
    uint32_t b = g_pad.buttons & P_BACK;
    const struct { GCControllerButtonInput *is; uint32_t bit; } all[] = {{p.dpad.up, P_UP}, {p.dpad.down, P_DOWN}, {p.dpad.left, P_LEFT}, {p.dpad.right, P_RIGHT}, {p.buttonMenu, P_START}, {p.leftThumbstickButton, P_L3}, {p.rightThumbstickButton, P_R3},
        {p.leftShoulder, P_LB}, {p.rightShoulder, P_RB}, {p.buttonA, P_A}, {p.buttonB, P_B}, {p.buttonX, P_X}, {p.buttonY, P_Y}};
    for (size_t i = 0; i < sizeof all / sizeof *all; ++i) if (all[i].is.pressed) b |= all[i].bit;
#define AXIS(v) (int16_t)((v) * 32767)
    g_pad = (HostPad){1, b, (uint8_t)(p.leftTrigger.value * 255), (uint8_t)(p.rightTrigger.value * 255), AXIS(p.leftThumbstick.xAxis.value), AXIS(p.leftThumbstick.yAxis.value), AXIS(p.rightThumbstick.xAxis.value), AXIS(p.rightThumbstick.yAxis.value)};
    say(); back(p.buttonOptions.pressed);
    [g_controls pad:YES];
}
static void here(GCController *c) { c.extendedGamepad.valueChangedHandler = ^(GCExtendedGamepad *p, GCControllerElement *_) { heard(p); }; }
void keys_away(void) { ++g_waits; g_pad = (HostPad){.on = g_pad.on}; say(); }
void keys_pads(Controls *controls)
{
    g_controls = controls;
    NSNotificationCenter *n = NSNotificationCenter.defaultCenter;
    [n addObserverForName:GCControllerDidConnectNotification object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *x) { here(x.object); }];
    [n addObserverForName:GCControllerDidDisconnectNotification object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *x) {
        for (GCController *c in GCController.controllers) if (c != x.object && c.extendedGamepad) return;
        ++g_waits; g_pad = (HostPad){0}; say(); [g_controls pad:NO];
    }];
    for (GCController *c in GCController.controllers) here(c);
}
