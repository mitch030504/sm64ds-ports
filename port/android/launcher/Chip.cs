// The launcher's picture drawn by the graphics chip: Avalonia's part without a window system only knows memory, which the processor fills. Every window gets a
// texture to draw into; Screen.cs has them put together and read. Where that fails (Start says so) everything goes on as Avalonia.Headless does it.
using System;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.InteropServices;
using Avalonia.Controls.Platform;
using Avalonia.OpenGL;
using Avalonia.OpenGL.Egl;
using Avalonia.OpenGL.Surfaces;
using Avalonia.Platform;
using Avalonia.Platform.Surfaces;

namespace Avalonia;

static unsafe class Chip
{
    const string GL = "libGLESv3.so";
    [DllImport(GL)] static extern void glGenFramebuffers(int n, uint* o);
    [DllImport(GL)] static extern void glGenRenderbuffers(int n, uint* o);
    [DllImport(GL)] static extern void glGenTextures(int n, uint* o);
    [DllImport(GL)] static extern void glGenVertexArrays(int n, uint* o);
    [DllImport(GL)] static extern void glDeleteFramebuffers(int n, uint* o);
    [DllImport(GL)] static extern void glDeleteRenderbuffers(int n, uint* o);
    [DllImport(GL)] static extern void glDeleteTextures(int n, uint* o);
    [DllImport(GL)] static extern void glBindFramebuffer(uint at, uint o);
    [DllImport(GL)] static extern void glBindRenderbuffer(uint at, uint o);
    [DllImport(GL)] static extern void glBindTexture(uint at, uint o);
    [DllImport(GL)] static extern void glBindSampler(uint unit, uint o);
    [DllImport(GL)] static extern void glBindVertexArray(uint o);
    [DllImport(GL)] static extern void glBindBuffer(uint at, uint o);
    [DllImport(GL)] static extern void glActiveTexture(uint unit);
    [DllImport(GL)] static extern void glTexStorage2D(uint at, int levels, uint format, int w, int h);
    [DllImport(GL)] static extern void glTexParameteri(uint at, uint name, int v);
    [DllImport(GL)] static extern void glRenderbufferStorage(uint at, uint format, int w, int h);
    [DllImport(GL)] static extern void glFramebufferTexture2D(uint at, uint part, uint kind, uint o, int level);
    [DllImport(GL)] static extern void glFramebufferRenderbuffer(uint at, uint part, uint kind, uint o);
    [DllImport(GL)] static extern uint glCheckFramebufferStatus(uint at);
    [DllImport(GL)] static extern uint glCreateShader(uint kind);
    [DllImport(GL)] static extern void glShaderSource(uint o, int n, byte** text, int* sizes);
    [DllImport(GL)] static extern void glCompileShader(uint o);
    [DllImport(GL)] static extern uint glCreateProgram();
    [DllImport(GL)] static extern void glAttachShader(uint o, uint shader);
    [DllImport(GL)] static extern void glLinkProgram(uint o);
    [DllImport(GL)] static extern void glGetProgramiv(uint o, uint name, int* v);
    [DllImport(GL)] static extern void glUseProgram(uint o);
    [DllImport(GL)] static extern void glEnable(uint what);
    [DllImport(GL)] static extern void glDisable(uint what);
    [DllImport(GL)] static extern void glColorMask(byte r, byte g, byte b, byte a);
    [DllImport(GL)] static extern void glBlendFunc(uint from, uint to);
    [DllImport(GL)] static extern void glBlendEquation(uint how);
    [DllImport(GL)] static extern void glClearColor(float r, float g, float b, float a);
    [DllImport(GL)] static extern void glClear(uint what);
    [DllImport(GL)] static extern void glViewport(int x, int y, int w, int h);
    [DllImport(GL)] static extern void glDrawArrays(uint how, int first, int n);
    [DllImport(GL)] static extern void glPixelStorei(uint name, int v);
    [DllImport(GL)] static extern void glReadPixels(int x, int y, int w, int h, uint format, uint type, void* to);
    [DllImport(GL)] static extern uint glGetError();
    const uint FRAMEBUFFER = 0x8D40, RENDERBUFFER = 0x8D41, TEXTURE_2D = 0xDE1, RGBA8 = 0x8058;

    internal static bool On, New;                    // drawn here; something was drawn that Screen.cs has not taken
    static readonly Dictionary<object, Target> targets = new();
    static IGlContext? gl;
    static uint quad, points, whole, wholeAt;

    /// <summary>After Avalonia is set up, before its first window. Null: the processor draws.</summary>
    internal static IPlatformGraphics? Start()
    {
        try
        {
#if IOS
            var chip = new Eagl();                       // ios/launcher/Eagl.cs
#else
            var lib = NativeLibrary.Load("libEGL.so");
            var ask = (delegate* unmanaged<byte*, nint>)NativeLibrary.GetExport(lib, "eglGetProcAddress");
            var egl = new EglInterface(name =>
            {
                if (NativeLibrary.TryGetExport(lib, name, out var at)) return at;
                fixed (byte* s = System.Text.Encoding.ASCII.GetBytes(name + "\0")) return ask(s);
            });
            var chip = new EglPlatformGraphics(new EglDisplay(new EglDisplayCreationOptions { Egl = egl, SupportsMultipleContexts = true, SupportsContextSharing = true }));
#endif
            using (var trial = (IGlContext)chip.CreateContext()) using (trial.MakeCurrent()) if (trial.Version.Major < 3) throw new NotSupportedException("OpenGL ES " + trial.Version.Major);
            var windows = AvaloniaLocator.Current.GetService<IWindowingPlatform>()!;
            AvaloniaLocator.CurrentMutable.Bind<IWindowingPlatform>().ToConstant(new Windows(windows));
            On = true;
            return chip;
        }
        catch (Exception e) { Console.Error.WriteLine("screen: drawn by the processor: " + e.Message); return null; }
    }

    static T Own<T>(T window) where T : notnull
    {
        window.GetType().GetField("<Surfaces>k__BackingField", BindingFlags.Instance | BindingFlags.NonPublic)!.SetValue(window, new IPlatformRenderSurface[] { new Surface(window) });
        return window;
    }
    sealed class Windows(IWindowingPlatform of) : IWindowingPlatform
    {
        public IWindowImpl CreateWindow() => Own(of.CreateWindow());
        public ITopLevelImpl CreateEmbeddableTopLevel() => Own(of.CreateEmbeddableTopLevel());
        public IWindowImpl CreateEmbeddableWindow() => Own(of.CreateEmbeddableWindow());
        public ITrayIconImpl? CreateTrayIcon() => of.CreateTrayIcon();
        public void GetWindowsZOrder(ReadOnlySpan<IWindowImpl> windows, Span<long> zOrder) => of.GetWindowsZOrder(windows, zOrder);
    }
    sealed class Surface(object window) : IGlPlatformSurface
    {
        public IGlPlatformSurfaceRenderTarget CreateGlRenderTarget(IGlContext context) => targets[window] = new Target(window, gl = context);
    }

    sealed class Target(object window, IGlContext context) : IGlPlatformSurfaceRenderTarget, IGlPlatformSurfaceRenderingSession
    {
        internal uint Texture; uint frame, stencil; IDisposable? current;
        public PixelSize Size { get; private set; }
        public double Scaling { get; private set; }
        public IGlContext Context => context;
        public bool IsYFlipped => true;                              // its first row is the uppermost
        public IGlPlatformSurfaceRenderingSession BeginDraw(IRenderTarget.RenderTargetSceneInfo scene)
        {
            current = context.MakeCurrent(); Scaling = scene.Scaling;
            if (scene.Size != Size || Texture == 0)
            {
                Free(); Size = scene.Size;
                (Texture, frame) = Make(Size.Width, Size.Height);
                uint s; glGenRenderbuffers(1, &s); stencil = s;
                glBindRenderbuffer(RENDERBUFFER, s); glRenderbufferStorage(RENDERBUFFER, 0x88F0, Size.Width, Size.Height);       // DEPTH24_STENCIL8
                glFramebufferRenderbuffer(FRAMEBUFFER, 0x821A, RENDERBUFFER, s);
                if (glCheckFramebufferStatus(FRAMEBUFFER) is var got && got != 0x8CD5) Console.Error.WriteLine($"screen: frame buffer {got:x}");
            }
            glBindFramebuffer(FRAMEBUFFER, frame);
            return this;
        }
        void IDisposable.Dispose()
        {
            if (current is { } c) { current = null; New = true; c.Dispose(); return; }           // a picture is done; else the window has gone
            using (context.MakeCurrent()) Free();
            if (targets.TryGetValue(window, out var t) && t == this) targets.Remove(window);
        }
        void Free() { uint t = Texture, f = frame, s = stencil; if (t != 0) { glDeleteFramebuffers(1, &f); glDeleteTextures(1, &t); glDeleteRenderbuffers(1, &s); } Texture = 0; }
    }

    static (uint texture, uint frame) Make(int w, int h)
    {
        uint t, f; glGenTextures(1, &t); glActiveTexture(0x84C0); glBindTexture(TEXTURE_2D, t); glTexStorage2D(TEXTURE_2D, 1, RGBA8, w, h);
        glTexParameteri(TEXTURE_2D, 0x2801, 0x2600); glTexParameteri(TEXTURE_2D, 0x2800, 0x2600);     // smaller, larger: NEAREST
        glGenFramebuffers(1, &f); glBindFramebuffer(FRAMEBUFFER, f); glFramebufferTexture2D(FRAMEBUFFER, 0x8CE0, TEXTURE_2D, t, 0);
        return (t, f);
    }
    static uint Shader(uint kind, string text)
    {
        var o = glCreateShader(kind);
        fixed (byte* s = System.Text.Encoding.ASCII.GetBytes(text + "\0")) { var p = s; glShaderSource(o, 1, &p, null); }
        glCompileShader(o); return o;
    }

    /// <summary>All windows, one over the other on dark blue, into the W x H picture at TO.</summary>
    internal static void Read(IEnumerable<(object window, int x, int y)> all, int w, int h, uint* to)
    {
        if (gl == null) return;
        using var _ = gl.MakeCurrent();
        if (quad == 0)
        {
            uint v; glGenVertexArrays(1, &v); points = v; (whole, wholeAt) = Make(w, h); quad = glCreateProgram();
            glAttachShader(quad, Shader(0x8B31, "#version 300 es\nout vec2 at; void main() { at = vec2(gl_VertexID & 1, gl_VertexID >> 1); gl_Position = vec4(at * 2.0 - 1.0, 0, 1); }"));
            glAttachShader(quad, Shader(0x8B30, "#version 300 es\nprecision mediump float; uniform sampler2D of; in highp vec2 at; out vec4 c; void main() { c = texture(of, at); }"));
            int ok; glLinkProgram(quad); glGetProgramiv(quad, 0x8B82, &ok); if (ok == 0) Console.Error.WriteLine("screen: shader");
        }
        glBindFramebuffer(FRAMEBUFFER, wholeAt);
        foreach (var no in new uint[] { 0xC11, 0xB90, 0xB71, 0xB44, 0x8C89 }) glDisable(no);         // scissor, stencil, depth, culling, RASTERIZER_DISCARD: Skia leaves them as it likes
        glColorMask(1, 1, 1, 1); glClearColor(0x1B / 255f, 0x23 / 255f, 0x40 / 255f, 1); glClear(0x4000);
        glEnable(0xBE2); glBlendEquation(0x8006); glBlendFunc(1, 0x303); glUseProgram(quad); glBindVertexArray(points); glActiveTexture(0x84C0); glBindSampler(0, 0);
        foreach (var (window, x, y) in all)
        {
            if (!targets.TryGetValue(window, out var t) || t.Texture == 0) continue;
            glViewport(x, y, t.Size.Width, t.Size.Height); glBindTexture(TEXTURE_2D, t.Texture); glDrawArrays(5, 0, 4);
        }
        glBindBuffer(0x88EB, 0); glPixelStorei(0xD02, 0); glPixelStorei(0xD03, 0); glPixelStorei(0xD04, 0); glPixelStorei(0xD05, 4);
        glReadPixels(0, 0, w, h, 0x1908, 0x1401, to);
        if (glGetError() is var e && e != 0 && !told) { told = true; Console.Error.WriteLine($"screen: OpenGL {e:x}"); }
    }
    static bool told;
}
