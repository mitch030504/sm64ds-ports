// System.Diagnostics.Process for an iPhone, where no program may start another one. What Tango's launcher starts are web pages, which the app shows, and
// the game, which the app runs beside the launcher in the same process. Only what the launcher, Avalonia and our hook ask for is here.
using System.Collections;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.ComponentModel;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;

namespace System.Diagnostics;

public delegate void DataReceivedEventHandler(object sender, DataReceivedEventArgs e);
public class DataReceivedEventArgs : EventArgs { public string? Data => null; }
public enum ThreadState { Initialized, Ready, Running, Standby, Terminated, Wait, Transition, Unknown }
public enum ThreadWaitReason { Executive, FreePage, PageIn, SystemAllocation, ExecutionDelay, Suspended, UserRequest, EventPairHigh, EventPairLow, LpcReceive, LpcReply, VirtualMemory, PageOut, Unknown }
public class ProcessThread { public ThreadState ThreadState => ThreadState.Running; public ThreadWaitReason WaitReason => ThreadWaitReason.Unknown; }
public class ProcessThreadCollection : ReadOnlyCollectionBase { }
public class ProcessModule(string file) { public string FileName => file; }

public sealed class ProcessStartInfo
{
    public ProcessStartInfo() { }
    public ProcessStartInfo(string fileName) => FileName = fileName;
    public ProcessStartInfo(string fileName, string arguments) { FileName = fileName; Arguments = arguments; }
    public string FileName { get; set; } = "";
    public string Arguments { get; set; } = "";
    public string WorkingDirectory { get; set; } = "";
    public Collection<string> ArgumentList { get; } = new();
    public bool CreateNoWindow { get; set; }
    public bool UseShellExecute { get; set; }
    public bool RedirectStandardError { get; set; }
    public bool RedirectStandardInput { get; set; }
    public bool RedirectStandardOutput { get; set; }
    IDictionary<string, string?>? environment;
    public IDictionary<string, string?> Environment => environment ??= System.Environment.GetEnvironmentVariables().Cast<DictionaryEntry>().ToDictionary(e => (string)e.Key, e => (string?)e.Value);
}

public class Process : Component
{
    // in the app: show a page; run the game with these variables (NAME=VALUE, a zero between, two at the end), its number or 0; does that one run (-1), else what it ended with
    [DllImport("__Internal")] static extern int launcher_page(string url);
    [DllImport("__Internal")] static extern int launcher_play(byte[] variables);
    [DllImport("__Internal")] static extern int launcher_ended(int game);
    const string Game = "walk_window.exe";
    static string at = "";
    static Process? playing;
    readonly int id; readonly string name;
    Process(int id, string name) { this.id = id; this.name = name; }
    public Process() : this(0, "") { }

    public static Process? Start(ProcessStartInfo i)
    {
        var page = i.ArgumentList.Prepend(i.FileName).Append(i.Arguments).FirstOrDefault(a => a.StartsWith("http://") || a.StartsWith("https://"));
        if (page != null) return launcher_page(page) != 0 ? null : throw new Win32Exception("The page could not be opened.");
        if (Path.GetFileName(i.FileName) != Game) throw new Win32Exception("An iPhone cannot start " + Path.GetFileName(i.FileName) + ".");
        var all = System.Text.Encoding.UTF8.GetBytes(string.Concat(i.Environment.Select(v => v.Key + "=" + v.Value + "\0")) + "\0");
        var n = launcher_play(all);
        if (n == 0) throw new Win32Exception("The game could not be started.");
        at = i.FileName; return playing = new Process(n, Path.GetFileNameWithoutExtension(Game));
    }
    public static Process? Start(string file) => Start(new ProcessStartInfo(file));
    public ProcessStartInfo StartInfo { get; set; } = new();
    public bool Start() => throw new Win32Exception("An iPhone cannot start " + Path.GetFileName(StartInfo.FileName) + ".");

    public static Process GetCurrentProcess() => new(System.Environment.ProcessId, "SM64DSLauncher");
    public static Process GetProcessById(int id) => playing is { } p && p.id == id && !p.HasExited ? p : throw new ArgumentException("no such process: " + id);
    public static Process[] GetProcessesByName(string? name) => playing is { } p && p.name == name && !p.HasExited ? [p] : [];

    public int Id => id;
    public string ProcessName => name;
    public bool HasExited => playing == this && launcher_ended(id) != -1;
    public int ExitCode => playing == this && launcher_ended(id) is var e && e != -1 ? e : throw new InvalidOperationException("it still runs");
    public bool Responding => true;
    public nint MainWindowHandle => 0;
    public string MainWindowTitle => "";
    public ProcessModule? MainModule => new(at);
    public ProcessThreadCollection Threads => new();
    public StreamWriter StandardInput => throw new InvalidOperationException();
    public StreamReader StandardOutput => throw new InvalidOperationException();
    public event DataReceivedEventHandler? OutputDataReceived;
    public event DataReceivedEventHandler? ErrorDataReceived;
    public void BeginOutputReadLine() { }
    public void BeginErrorReadLine() { }
    public void Refresh() { }
    public void Kill() => throw new Win32Exception("The game closes itself: its menu, Quit.");
    public void Kill(bool entireProcessTree) => Kill();
    public void WaitForExit() => WaitForExit(-1);
    public bool WaitForExit(int milliseconds) { var from = System.Environment.TickCount64; while (!HasExited) { if (milliseconds >= 0 && System.Environment.TickCount64 - from >= milliseconds) return false; Thread.Sleep(50); } return true; }
    public async Task WaitForExitAsync(CancellationToken cancellationToken = default) { while (!HasExited) await Task.Delay(100, cancellationToken).ConfigureAwait(false); }
}
