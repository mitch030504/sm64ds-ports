// In the place of Avalonia.Desktop, which looks for Windows, macOS or Linux and does nothing on an iPhone: our screen (Screen.cs, called Avalonia.X11 as everywhere) with Skia
namespace Avalonia;

public static class AppBuilderDesktopExtensions
{
    public static AppBuilder UsePlatformDetect(this AppBuilder b) => b.UseX11().UseSkia().UseHarfBuzz();
}
