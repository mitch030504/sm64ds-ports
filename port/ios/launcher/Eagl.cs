// OpenGL ES on an iPhone, where Apple's EAGLContext stands in the place of EGL (Chip.cs)
using System;
using System.Reflection;
using System.Runtime.InteropServices;
using Avalonia.OpenGL;
using Avalonia.Platform;

namespace Avalonia;

sealed unsafe class Eagl : IPlatformGraphics
{
    const string ObjC = "/usr/lib/libobjc.A.dylib", Lib = "/System/Library/Frameworks/OpenGLES.framework/OpenGLES";
    [DllImport(ObjC)] static extern nint objc_getClass(string name);
    [DllImport(ObjC)] static extern nint sel_registerName(string name);
    [DllImport(ObjC, EntryPoint = "objc_msgSend")] static extern nint Send(nint to, nint what);
    [DllImport(ObjC, EntryPoint = "objc_msgSend")] static extern nint Send(nint to, nint what, nint a);
    [DllImport(ObjC, EntryPoint = "objc_msgSend")] static extern nint Send(nint to, nint what, nint a, nint b);
    static readonly nint gl = NativeLibrary.Load(Lib), kind = objc_getClass("EAGLContext"), set = sel_registerName("setCurrentContext:"), now = sel_registerName("currentContext");

    static Eagl() => NativeLibrary.SetDllImportResolver(typeof(Chip).Assembly, (name, _, _) => name == "libGLESv3.so" ? gl : 0);
    public bool UsesSharedContext => false;
    public IPlatformGraphicsContext CreateContext() => new Context(null);
    public IPlatformGraphicsContext GetSharedContext() => throw new NotSupportedException();

    sealed class Context : IGlContext
    {
        readonly nint me; readonly nint group;
        internal Context(Context? with)
        {
            me = Send(kind, sel_registerName("alloc"));
            me = with == null ? Send(me, sel_registerName("initWithAPI:"), 3) : Send(me, sel_registerName("initWithAPI:sharegroup:"), 3, with.group);
            if (me == 0) throw new NotSupportedException("no OpenGL ES 3");
            group = Send(me, sel_registerName("sharegroup"));
            using (MakeCurrent()) GlInterface = new GlInterface(Version, name => NativeLibrary.TryGetExport(gl, name, out var at) ? at : 0);
        }
        public GlVersion Version { get; } = new(GlProfileType.OpenGLES, 3, 0);
        public GlInterface GlInterface { get; }
        public int SampleCount => 0;
        public int StencilSize => 8;
        public bool IsLost => false;
        public bool CanCreateSharedContext => true;
        public IGlContext CreateSharedContext(System.Collections.Generic.IEnumerable<GlVersion>? preferred = null) => new Context(this);
        public bool IsSharedWith(IGlContext other) => other is Context c && c.group == group;
        public object? TryGetFeature(Type type) => null;
        public IDisposable MakeCurrent() { var was = Send(kind, now); if (was != me) Send(kind, set, me); return new Back(was, me); }
        public IDisposable EnsureCurrent() => MakeCurrent();
        public void Dispose() { if (Send(kind, now) == me) Send(kind, set, 0); Send(me, sel_registerName("release")); }
    }
    sealed class Back(nint was, nint me) : IDisposable { public void Dispose() { if (was != me) Send(kind, set, was); } }
}
