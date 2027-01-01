// Tango's launcher without a window system: this stands in for Avalonia's X11 part and lets it draw into memory (Avalonia.Headless), which the app
// shows (native/link.h, app.c, java/Main.java). What fingers and the keyboard do comes back the same way. The launcher itself is not changed for it.
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.MemoryMappedFiles;
using System.Linq;
using System.Reflection;
using System.Threading;
using System.Threading.Tasks;
using Avalonia.Controls;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Controls.Platform;
using Avalonia.Headless;
using Avalonia.Input;
using Avalonia.Input.Raw;
using Avalonia.Platform;
using Avalonia.Platform.Storage;
using Avalonia.Platform.Storage.FileIO;
using Avalonia.Rendering;
using Avalonia.Rendering.Composition;
using Avalonia.Threading;
using Avalonia.VisualTree;

namespace Avalonia;

public static unsafe class AvaloniaX11PlatformExtensions
{
    const int W = 1440, H = 1080, Pictures = 4096, Events = 64;
    const BindingFlags Any = BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic;
    static uint* link;                       // Link in link.h: 0 front, 1 serial, 2 taken, 3 in, 4 out, 5 text, 6 screen, 7 home, from 8 on the events, behind them 4 for Go, 1 looks
    static MethodInfo[] calls = Array.Empty<MethodInfo>();
    static object? shown;
    static string before = "";
    static RawInputModifiers held;
    static long drawn;
    static bool visible;

    public static AppBuilder UseX11(this AppBuilder b)
    {
        var at = Environment.GetEnvironmentVariable("SM64DS_SCREEN") + "/screen";
        byte* p = null;
        MemoryMappedFile.CreateFromFile(at, FileMode.Open).CreateViewAccessor().SafeMemoryMappedViewHandle.AcquirePointer(ref p);
        link = (uint*)p;
        b.UseStandardRuntimePlatformSubsystem().UseHeadless(new AvaloniaHeadlessPlatformOptions { UseHeadlessDrawing = false, FrameBufferFormat = PixelFormat.Rgba8888 });
        b.AfterSetup(_ =>
        {
            AvaloniaLocator.CurrentMutable.Bind<IRenderLoop>().ToConstant(RenderLoop.FromTimer(beat));
            typeof(AvaloniaHeadlessPlatform).GetProperty("Compositor", Any | BindingFlags.Static)!.SetValue(null, new Compositor(Chip.Start()));
        });
        b.AfterSetup(_ => AvaloniaLocator.CurrentMutable.Bind<IStorageProviderFactory>().ToConstant(new Phone.Factory()));
        // not before: on a slow start the first post would make the timer's thread the one that owns the windows
        b.AfterSetup(_ => clock = new Timer(_ => { if (Interlocked.Exchange(ref due, 1) == 0) Dispatcher.UIThread.Post(Turn, DispatcherPriority.Input); }, null, 0, every));
        return b;
    }
    static Timer? clock;
    static int due, every = 5;

    // Avalonia draws and moves things on when this ticks: when the app has the last picture, up to 60 times a second, and only while somebody looks
    sealed class Beat : IRenderTimer { public Action<TimeSpan>? Tick { get; set; } public bool RunsInBackground => false; }
    static readonly Beat beat = new();
    static long ticked;
    static void Turn()
    {
        due = 0;
        var seen = Seen();
        visible = seen;
        if (!seen) { shown = null; Chip.New = true; drawn = 0; } // the next look must publish a picture, even if nothing changed
        Step();
        if (every != (seen ? 5 : 100)) clock?.Change(0, every = seen ? 5 : 100);
        if (!seen || Environment.TickCount64 - ticked < 15 || !Taken()) return;
        ticked = Environment.TickCount64;
        beat.Tick?.Invoke(TimeSpan.FromMilliseconds(ticked));
        if (Chip.New) Step();
    }

    static object Impl(TopLevel w) => typeof(TopLevel).GetProperty("PlatformImpl", Any)!.GetValue(w)!;
    static object? Call(Window w, string name, params object?[] a)
    {
        var impl = Impl(w);
        if (calls.Length == 0) calls = impl.GetType().GetInterfaces().First(x => x.Name == "IHeadlessWindow").GetMethods();
        return calls.First(m => m.Name == name).Invoke(impl, a);
    }

    // where a window stands on the panel: the middle, as large as fits
    static (double scale, int x, int y) Place(Window w)
    {
        var s = Math.Min(1.6, Math.Min(W / Math.Max(w.ClientSize.Width, 1), H / Math.Max(w.ClientSize.Height, 1)));
        return (s, (int)(W - w.ClientSize.Width * s) / 2, (int)(H - w.ClientSize.Height * s) / 2);
    }

    // does anybody look (native/link.h, looks); during the game nobody does
    static bool Seen()
    {
        var n = Volatile.Read(ref link[8 + Events * 4 + 4]);
        if (n != looks) { looks = n; lookedAt = Environment.TickCount64; }
        return Environment.TickCount64 - lookedAt < 500;
    }
    static uint looks;
    static long lookedAt = Environment.TickCount64;

    static void Step()
    {
        if (Application.Current?.ApplicationLifetime is not IClassicDesktopStyleApplicationLifetime life) return;
        try
        {
            var all = life.Windows.Where(w => w.IsVisible).ToList();
            if (all.Count == 0) return;
            foreach (var w in all)
            {
                if (w.WindowState == WindowState.Minimized)          // the app goes to the background, and its icon brings it back
                {
                    w.WindowState = WindowState.Normal;
                    var ask = Environment.GetEnvironmentVariable("SM64DS_SCREEN") + "/open";
                    File.WriteAllText(ask + ".part", "home"); File.Move(ask + ".part", ask, true);
                }
                Real(w);
                var s = Place(w).scale;
                if (Math.Abs(w.RenderScaling - s) > 0.001) Call(w, "SetRenderScaling", s);
            }
            for (; link[4] != Volatile.Read(ref link[3]); Volatile.Write(ref link[4], link[4] + 1))
            {
                var e = link + 8 + link[4] % Events * 4;
                if (e[0] == 0x10) { life.Shutdown(); return; }
                Input(all[^1], e[0], e[1], e[2]);
            }
            Follow(all[^1]);
            Volatile.Write(ref link[5], Writing(all[^1]));
            Volatile.Write(ref link[7], all.Count == 1 && Home(all[0]) ? 1u : 0u);
            Draw(all);
        }
        catch (Exception e) when (e is not OutOfMemoryException) { if (before != e.Message) Console.Error.WriteLine("screen: " + (before = e.Message) + "\n" + e); }
    }

    // the phone's own screen instead of an invented one: the settings page offers its shape
    static void Real(Window w)
    {
        if (link[6] == 0 || w.Screens.Primary is not { } s || s.Bounds.Width == (int)(link[6] & 0xFFFF)) return;
        foreach (var name in new[] { "Bounds", "WorkingArea" }) typeof(Screen).GetProperty(name, Any)!.SetValue(s, new PixelRect(0, 0, (int)(link[6] & 0xFFFF), (int)(link[6] >> 16)));
    }

    static object? Of(object at, string name) => at.GetType().GetField(name, Any)?.GetValue(at);
    static bool Home(Window w)
    {
        if (!phone && w.GetType().GetFields(Any).FirstOrDefault(f => f.FieldType.Name == "SettingsPage")?.GetValue(w) is { } page)
        {
            phone = true;                       // what a PC has and a phone doesn't
            foreach (var name in new[] { "AddSteam", "MakeShortcuts" }) if (Of(page, name) is Control c) c.IsVisible = false;
            if (Of(page, "SkipLauncherHint") is TextBlock t) t.Text = "Hold the app's icon to open it";
            if (page.GetType().GetField("Hints", BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic)?.GetValue(null) is IDictionary<string, string> hints) hints["SkipLauncherBox"] = "Starts the game straight away. Hold the app's icon to open the launcher.";
        }
        return Of(w, "Home") is Control { IsVisible: true } && Of(w, "AccountMenu") is not Control { IsVisible: true } && !(Of(w, "DialogHost") is { } d && d.GetType().GetProperty("IsOpen")?.GetValue(d) is true);
    }
    static bool phone;

    // a box that waits for letters: the row its lower edge stands in
    static uint Writing(Window w)
    {
        if (w.FocusManager?.GetFocusedElement() is not TextBox { IsReadOnly: false, IsEffectivelyVisible: true } t || t.TranslatePoint(new Point(0, Math.Min(t.Bounds.Height, 60)), w) is not { } p) return 0;
        var (s, _, y) = Place(w);
        return (uint)Math.Clamp(p.Y * s + y, 1, H);
    }

    static bool Taken() => Volatile.Read(ref link[2]) == link[1] || Environment.TickCount64 - drawn >= 200;       // the panel has the last one
    static void Draw(List<Window> all)
    {
        if (!visible || !Taken()) return;
        if (Chip.On)
        {
            if (!Chip.New && all.Count == count) return;
            Chip.New = false; count = all.Count;
            Chip.Read(all.Select(w => { var (_, x, y) = Place(w); return (Impl(w), x, y); }), W, H, (uint*)((byte*)link + Pictures) + (1 - link[0] & 1) * W * H);
            Show(); return;
        }
        var top = Impl(all[^1]);
        // Headless keeps the last picture in a field and makes a new one for every change: the same object means that nothing is new
        var now = top.GetType().GetField("_lastRenderedFrame", Any)?.GetValue(top);
        if (now != null && ReferenceEquals(now, shown)) return;
        shown = now;
        var back = 1 - link[0] & 1;
        var px = (uint*)((byte*)link + Pictures) + back * W * H;
        new Span<uint>(px, W * H).Fill(0xFF40231Bu);
        foreach (var w in all)
        {
            using var b = (Media.Imaging.WriteableBitmap?)Call(w, "GetLastRenderedFrame");
            if (b == null) continue;
            var (_, x0, y0) = Place(w);
            using var f = b.Lock();
            int n = Math.Min(f.Size.Width, W - x0), rows = Math.Min(f.Size.Height, H - y0);
            for (var y = 0; y < rows; y++)
            {
                uint* from = (uint*)((byte*)f.Address + y * f.RowBytes), to = px + (y0 + y) * W + x0;
                for (var x = 0; x < n; x++) if (from[x] >> 24 != 0) to[x] = from[x] | 0xFF000000u;
            }
        }
        Show();
    }
    static int count;
    static void Show()
    {
        Volatile.Write(ref link[0], 1 - link[0] & 1);
        Volatile.Write(ref link[1], link[1] + 1);
        drawn = Environment.TickCount64;
    }

    static void Input(Window w, uint message, uint a, uint l)
    {
        var (s, x0, y0) = Place(w);
        var at = new Point(((l & 0xFFFF) - x0) / s, ((l >> 16) - y0) / s);
        switch (message)
        {
            case 0x300: Go(w, a, at); return;
            case 0x200 or 0x240 when !aimedAt.Contains(at): aimed = null; break;       // a finger, or the stick
        }
        switch (message)
        {
            case 0x200: Call(w, "MouseMove", at, held); break;
            case 0x201: Call(w, "MouseMove", at, held); held |= RawInputModifiers.LeftMouseButton; Call(w, "MouseDown", at, MouseButton.Left, held); break;
            case 0x202: held &= ~RawInputModifiers.LeftMouseButton; Call(w, "MouseUp", at, MouseButton.Left, held); break;
            case 0x20A: Call(w, "MouseWheel", last, new Vector(0, (int)a > 0 ? 1 : -1), held); break;
            case 0x100: case 0x101: Key(w, a, message == 0x100); break;
            case 0x102: Call(w, "TextInput", char.ConvertFromUtf32((int)a)); break;
            case 0x240 when w.GetType().Name == "ModInstallerWindow":        // its buttons (GlossButton) hear only a pointer that was over them before, which a finger never is
                if (a >> 8 < 2) Input(w, a >> 8 == 0 ? 0x201u : 0x200u, 0, l); else Input(w, 0x202, 0, a >> 8 == 2 ? l : 0);
                break;
            case 0x240: Call(w, "Touch", at, (long)(a & 0xFF) + 1, (a >> 8) switch { 0 => RawPointerEventType.TouchBegin, 1 => RawPointerEventType.TouchUpdate, 2 => RawPointerEventType.TouchEnd, _ => RawPointerEventType.TouchCancel }, held); break;
        }
        if (message is >= 0x200 and <= 0x202) last = at;
    }
    static Point last;

    // ---- a gamepad's d-pad: from where it is to the next thing that can be pressed that way
    static bool Pressable(Control c) => c.IsEffectivelyVisible && c.IsEffectivelyEnabled && c.Bounds.Width > 3 && c.Bounds.Height > 3 &&
        (c is Button or ToggleSwitch or ComboBox or ComboBoxItem or TextBox or Slider or ListBoxItem or TabItem or MenuItem || c.GetType().Name.EndsWith("Button") || (c is not (Window or ScrollViewer or ItemsControl) && c.IsSet(InputElement.CursorProperty) && c.Cursor?.ToString() == "Hand"));
    static Rect? Box(Control c, Window w) => c.TranslatePoint(default, w) is { } p && c.TranslatePoint(new Point(c.Bounds.Width, c.Bounds.Height), w) is { } q ? new Rect(p, q) : null;        // some pages are drawn smaller
    static bool Seen(Control c, Rect r, Window w) => w.InputHitTest(r.Center) is Visual hit && (hit == c || c.IsVisualAncestorOf(hit) || hit.IsVisualAncestorOf(c) && hit.GetVisualChildren().Contains(c));
    static void Go(Window w, uint way, Point at)
    {
        double dx = way == 0 ? -1 : way == 2 ? 1 : 0, dy = way == 1 ? -1 : way == 3 ? 1 : 0;
        var all = w.GetVisualDescendants().OfType<Control>().Where(Pressable).ToList();
        all.RemoveAll(c => c.GetVisualAncestors().OfType<Control>().Any(all.Contains));       // a slider's own small buttons
        var boxes = all.Select(c => (c, r: Box(c, w))).Where(x => x.r != null).Select(x => (x.c, r: x.r!.Value)).ToList();
        var here = boxes.FirstOrDefault(x => x.r.Contains(at) && Seen(x.c, x.r, w));
        if (way > 3)                                                                           // what stands here now, or nearest; not the window's own two buttons, all there is while a page still opens
        {
            var near = here.c != null ? here : boxes.Where(x => x.r.Center.Y > w.ClientSize.Height * .06).OrderBy(x => Math.Pow(x.r.Center.X - at.X, 2) + Math.Pow(x.r.Center.Y - at.Y, 2)).FirstOrDefault(x => Seen(x.c, x.r, w));
            if (near.c != null) Aim(w, near.c, near.r);
            return;
        }
        if (here.c is Slider s && dx != 0)
        {
            var step = s.IsSnapToTickEnabled && s.TickFrequency > 0 ? s.TickFrequency : (s.Maximum - s.Minimum) / 20;
            s.Value = Math.Clamp(s.Value + dx * step, s.Minimum, s.Maximum);
            Aim(w, here.c, here.r); return;
        }
        var from = here.c != null ? here.r : new Rect(at, new Size(1, 1));
        // how far on, and how far beside it, which counts more: a row is walked along before it is left
        double Cost(Rect r)
        {
            double on = dx != 0 ? (dx > 0 ? r.Left - from.Right : from.Left - r.Right) : dy > 0 ? r.Top - from.Bottom : from.Top - r.Bottom;
            double mid = dx != 0 ? (r.Center.X - from.Center.X) * dx : (r.Center.Y - from.Center.Y) * dy;
            double side = dx != 0 ? Math.Max(0, Math.Max(r.Top - from.Bottom, from.Top - r.Bottom)) : Math.Max(0, Math.Max(r.Left - from.Right, from.Left - r.Right));
            double off = dx != 0 ? Math.Abs(r.Center.Y - from.Center.Y) : Math.Abs(r.Center.X - from.Center.X);
            return mid < 4 || on < -Math.Min(dx != 0 ? r.Width : r.Height, dx != 0 ? from.Width : from.Height) / 2 ? double.MaxValue : Math.Max(on, 0) + 3 * side + .2 * off;
        }
        foreach (var x in boxes.Where(x => x.c != here.c).Select(x => (x.c, x.r, cost: Cost(x.r))).Where(x => x.cost < double.MaxValue).OrderBy(x => x.cost))
        {
            if (Seen(x.c, x.r, w)) { Aim(w, x.c, x.r); return; }
            if (x.c.FindAncestorOfType<ScrollViewer>() is not { } list || Box(list, w) is not { } view || !Seen(list, view, w)) continue;       // below the edge of its list: the list rolls
            x.c.BringIntoView(); w.UpdateLayout();
            if (Box(x.c, w) is { } now && Seen(x.c, now, w)) { Aim(w, x.c, now); return; }
        }
    }
    // the button it stood on moves, or its page has gone: then to what stands there now
    static Control? aimed;
    static Rect aimedAt;
    static long followed;
    static void Follow(Window w)
    {
        if (aimed == null || held != RawInputModifiers.None || Environment.TickCount64 - followed < 100) return;
        followed = Environment.TickCount64;
        if (!aimed.IsEffectivelyVisible || TopLevel.GetTopLevel(aimed) != w || Box(aimed, w) is not { } r || !Seen(aimed, r, w)) Go(w, 4, aimedAt.Center);
        else if (r != aimedAt) Aim(w, aimed, r);
    }
    static void Aim(Window w, Control c, Rect r)
    {
        aimed = c; aimedAt = r;
        var (s, x0, y0) = Place(w);
        uint Two(double a, double b) => (uint)Math.Clamp(a, 0, W - 1) | (uint)Math.Clamp(b, 0, H - 1) << 16;
        var to = link + 8 + Events * 4;
        to[1] = Two(r.Center.X * s + x0, r.Center.Y * s + y0); to[2] = Two(r.Width * s, r.Height * s); to[3] = c is Slider ? 1u : 0u;
        Volatile.Write(ref to[0], to[0] + 1);
        Call(w, "MouseMove", last = r.Center, held);                 // it lights up as under a mouse
    }

    // a Windows key number (keys.c)
    static void Key(Window w, uint vk, bool down)
    {
        var mod = vk switch { 0x10 => RawInputModifiers.Shift, 0x11 => RawInputModifiers.Control, 0x12 => RawInputModifiers.Alt, _ => RawInputModifiers.None };
        if (down) held |= mod; else held &= ~mod;
        var (key, text) = Named(vk, (held & RawInputModifiers.Shift) != 0);
        Call(w, down ? "KeyPress" : "KeyRelease", key, held, PhysicalKey.None, text);
        if (down && text != null && (held & (RawInputModifiers.Control | RawInputModifiers.Alt)) == 0) Call(w, "TextInput", text);
    }
    internal static (Key, string?) Named(uint vk, bool shift)
    {
        if (vk is >= 'A' and <= 'Z') return (Avalonia.Input.Key.A + (int)(vk - 'A'), ((char)(shift ? vk : vk + 32)).ToString());
        if (vk is >= '0' and <= '9') return (Avalonia.Input.Key.D0 + (int)(vk - '0'), (shift ? ")!@#$%^&*("[(int)(vk - '0')] : (char)vk).ToString());
        if (vk is >= 0x70 and <= 0x7B) return (Avalonia.Input.Key.F1 + (int)(vk - 0x70), null);
        (Key, string?) T(Key k, string both) => (k, both[shift ? 1 : 0].ToString());
        return vk switch
        {
            0x08 => (Avalonia.Input.Key.Back, null), 0x09 => (Avalonia.Input.Key.Tab, null), 0x0D => (Avalonia.Input.Key.Return, null), 0x1B => (Avalonia.Input.Key.Escape, null),
            0x10 => (Avalonia.Input.Key.LeftShift, null), 0x11 => (Avalonia.Input.Key.LeftCtrl, null), 0x12 => (Avalonia.Input.Key.LeftAlt, null), 0x20 => (Avalonia.Input.Key.Space, " "),
            0x21 => (Avalonia.Input.Key.PageUp, null), 0x22 => (Avalonia.Input.Key.PageDown, null), 0x23 => (Avalonia.Input.Key.End, null), 0x24 => (Avalonia.Input.Key.Home, null),
            0x25 => (Avalonia.Input.Key.Left, null), 0x26 => (Avalonia.Input.Key.Up, null), 0x27 => (Avalonia.Input.Key.Right, null), 0x28 => (Avalonia.Input.Key.Down, null), 0x2E => (Avalonia.Input.Key.Delete, null),
            0xBA => T(Avalonia.Input.Key.OemSemicolon, ";:"), 0xBB => T(Avalonia.Input.Key.OemPlus, "=+"), 0xBC => T(Avalonia.Input.Key.OemComma, ",<"), 0xBD => T(Avalonia.Input.Key.OemMinus, "-_"),
            0xBE => T(Avalonia.Input.Key.OemPeriod, ".>"), 0xBF => T(Avalonia.Input.Key.OemQuestion, "/?"), 0xC0 => T(Avalonia.Input.Key.OemTilde, "`~"), 0xDB => T(Avalonia.Input.Key.OemOpenBrackets, "[{"),
            0xDC => T(Avalonia.Input.Key.OemPipe, "\\|"), 0xDD => T(Avalonia.Input.Key.OemCloseBrackets, "]}"), 0xDE => T(Avalonia.Input.Key.OemQuotes, "'\""),
            _ => (Avalonia.Input.Key.None, null),
        };
    }
}

/// <summary>Choosing a file with the phone's own list: the app shows it, and leaves a copy of what was chosen (java/Main.java, picked).</summary>
sealed class Phone : BclStorageProvider
{
    internal sealed class Factory : IStorageProviderFactory { public IStorageProvider CreateProvider(TopLevel w) => new Phone(); }
    public override bool CanOpen => true;
    public override bool CanSave => false;
    public override bool CanPickFolder => false;
    public override async Task<OpenFilePickerResult> OpenFilePickerWithResultAsync(FilePickerOpenOptions options)
    {
        var dir = Environment.GetEnvironmentVariable("SM64DS_SCREEN")!;
        string ask = dir + "/pick", got = dir + "/picked";
        string token = Guid.NewGuid().ToString("N");
        File.Delete(got);
        File.WriteAllText(ask + ".part", token); File.Move(ask + ".part", ask, true);
        using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(60));
        try
        {
            string reply;
            do {
                await Task.Delay(200, timeout.Token);
                reply = File.Exists(got) ? await File.ReadAllTextAsync(got, timeout.Token) : "";
            } while (!reply.StartsWith(token + "\n", StringComparison.Ordinal));
            var path = reply.Substring(token.Length + 1);
            return new OpenFilePickerResult { Files = path == "" ? Array.Empty<IStorageFile>() : new IStorageFile[] { new BclStorageFile(new FileInfo(path)) } };
        }
        catch (OperationCanceledException)
        {
            return new OpenFilePickerResult { Files = Array.Empty<IStorageFile>() };
        }
        finally { File.Delete(ask); File.Delete(got); }
    }
    public override Task<SaveFilePickerResult> SaveFilePickerWithResultAsync(FilePickerSaveOptions options) => Task.FromResult(new SaveFilePickerResult());
    public override Task<IReadOnlyList<IStorageFolder>> OpenFolderPickerAsync(FolderPickerOpenOptions options) => Task.FromResult<IReadOnlyList<IStorageFolder>>(Array.Empty<IStorageFolder>());
}
