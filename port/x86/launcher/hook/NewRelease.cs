// A newer release of ours on GitHub: the launcher says so at its start and brings it. All four versions, by SM64DS_OURS="0.4.4 FILE", FILE the release's file for this device.
// Test: dotnet hook.dll test. SM64DS_RELEASES: another list, for tests; the files have to stand beside it then.
using System;
using System.IO;
using System.Linq;
using System.Net.Http;
using System.Reflection;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using static StartupHook;

internal static class NewRelease
{
    // not releases/latest: that leaves out pre-releases, and all of ours are
    const string Ours = "https://github.com/mitch030504/sm64ds-ports/releases/", Api = "https://api.github.com/repos/mitch030504/sm64ds-ports/releases?per_page=30";
    internal sealed record Release(Version Version, string Title, string Page, string Url, long Size, string Sha);
    static string? Env(string name) => Environment.GetEnvironmentVariable(name) is { Length: > 0 } v ? v : null;

    /// <summary>The newest release that is newer than HAVE and has FILE, from an address that begins with FROM, with its checksum; null: none.</summary>
    internal static Release? Pick(JsonElement all, Version have, string file, string from)
    {
        Release? best = null;
        foreach (var r in all.EnumerateArray())
        {
            if (r.GetProperty("draft").GetBoolean() || Regex.Match(r.GetProperty("tag_name").GetString() ?? "", @"^v(\d{1,4}\.\d{1,4}\.\d{1,4})$") is not { Success: true } m) continue;
            var v = Version.Parse(m.Groups[1].Value);
            if (v <= (best?.Version ?? have)) continue;
            foreach (var a in r.GetProperty("assets").EnumerateArray())
            {
                if (a.GetProperty("name").GetString() != file || a.GetProperty("browser_download_url").GetString() is not { } url || !url.StartsWith(from, StringComparison.Ordinal)) continue;
                if (!a.TryGetProperty("digest", out var d) || d.GetString() is not { } sha || !Regex.IsMatch(sha, "^sha256:[0-9a-f]{64}$")) continue;
                var title = Regex.Replace(r.GetProperty("name").GetString() ?? "", @"^v[\d.]+:?\s*", "");
                best = new(v, title, Ours + "tag/v" + v, url, a.GetProperty("size").GetInt64(), sha[7..]);
            }
        }
        return best;
    }

    /// <summary>URL as the file TO, whole and as the release says, or not at all.</summary>
    internal static async Task Fetch(HttpClient net, Release r, string to, Action<int> far)
    {
        var part = to + ".part";
        try
        {
            using var slow = new CancellationTokenSource(TimeSpan.FromSeconds(60));                      // without a byte
            using var answer = await net.GetAsync(r.Url, HttpCompletionOption.ResponseHeadersRead, slow.Token);
            answer.EnsureSuccessStatusCode();
            using var sum = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
            long got = 0;
            await using (var from = await answer.Content.ReadAsStreamAsync(slow.Token))
            await using (var file = File.Create(part))
            {
                var b = new byte[1 << 17];
                for (int n, was = -1; (n = await from.ReadAsync(b, slow.Token)) > 0;)
                {
                    slow.CancelAfter(TimeSpan.FromSeconds(60));
                    if ((got += n) > r.Size) break;
                    sum.AppendData(b, 0, n);
                    await file.WriteAsync(b.AsMemory(0, n));
                    if ((int)(got * 100 / r.Size) is var p && p != was) far(was = p);
                }
            }
            if (got != r.Size || !Convert.ToHexStringLower(sum.GetHashAndReset()).Equals(r.Sha)) throw new IOException("the download is not what it should be");
            File.Move(part, to, true);
        }
        finally { File.Delete(part); }
    }

    static object? home, window;
    static object? View(string name, params object?[] a) => Of("SM64DSLauncher.Ava.Home.IHomeView").GetMethod(name)!.Invoke(window, a);
    static void Status(string text, int percent = -1) => OnScreen(() => { View("SetStatus", text); View("SetProgress", percent >= 0, true, Math.Max(percent, 0)); });
    /// <summary>The launcher's own question; buttons as id, words, the last one is the usual answer. The launcher shows one after the other.</summary>
    static async Task<string> Ask(string title, string message, params (string id, string label)[] buttons)
    {
        var asked = new TaskCompletionSource<Task>();
        OnScreen(() =>
        {
            try
            {
                Type kind = Of("SM64DSLauncher.Ava.Home.DialogSpec"), button = Of("SM64DSLauncher.Ava.Home.DialogButton");
                var spec = kind.GetMethod("YesNo")!.Invoke(null, new object[] { title, message })!;
                var all = Array.CreateInstance(button, buttons.Length);
                for (var i = 0; i < buttons.Length; i++) all.SetValue(Activator.CreateInstance(button, buttons[i].id, buttons[i].label, i == buttons.Length - 1, i == 0), i);
                kind.GetProperty("Buttons")!.SetValue(spec, all);
                asked.SetResult((Task)View("AskAsync", spec)!);
            }
            catch (Exception e) { asked.SetException(e); }
        });
        var answer = await asked.Task;
        await answer;
        return (string)Get(Get(answer, "Result")!, "Button")!;
    }

    internal static async Task Run()
    {
        try
        {
            if (Env("SM64DS_OURS")?.Split(' ') is not { Length: 2 } ours || !Version.TryParse(ours[0], out var have) || have < new Version(0, 1)) return;       // 0.0.x: made for a test
            string file = ours[1], inside = Path.GetDirectoryName(Env("SM64DS_KIT")!.TrimEnd('/'))!, list = Env("SM64DS_RELEASES") ?? Api, apk = inside + "/update.apk";
            File.Delete(apk);                                                                            // the last one: it is installed, or was not wanted
            if ((window = await MainWindow()) == null) return;
            home = Get(window, "_home")!;
            if (Get(Get(Get(home, "_l")!, "Settings")!, "AutoUpdate") is not true) return;
            using var net = new HttpClient { Timeout = TimeSpan.FromSeconds(30) };
            net.DefaultRequestHeaders.UserAgent.ParseAdd("sm64ds-ports");                                // GitHub answers nobody without a name
            using var said = JsonDocument.Parse(await net.GetStringAsync(list));
            if (Pick(said.RootElement, have, file, list == Api ? Ours + "download/" : list[..(list.LastIndexOf('/') + 1)]) is not { } r) return;
            Console.Error.WriteLine($"new release: {r.Version}, this is {have}");
            for (string a; (a = await Ask("New version", $"Version {r.Version} of this port is out. You have {have}." + (r.Title == "" ? "" : "\n\n" + char.ToUpperInvariant(r.Title[0]) + r.Title[1..] + ".") + (file.EndsWith(".apk") ? "\n\nThe app closes for the update. Open it again afterwards." : ""),
                ("later", "Later"), ("new", "What's new"), ("update", "Update"))) != "update";)
            {
                if (a != "new") return;
                Of("SM64DSLauncher.Links").GetMethod("TryOpenInBrowser")!.Invoke(null, new object?[] { r.Page, null });
            }
            try { await Bring(net, r, file, inside, apk); }
            catch (Exception e)
            {
                Console.Error.WriteLine("new release: " + e);
                Status("Version " + r.Version + " was not installed.");
                await Ask("New version", "That did not work, and nothing was changed: " + e.Message + "\n\nYou can also get it yourself: " + r.Page, ("ok", "OK"));
            }
        }
        catch (Exception e) { Console.Error.WriteLine("new release: " + e.Message); }                    // no connection: the next start asks again
    }

    static async Task Bring(HttpClient net, Release r, string file, string inside, string apk)
    {
        void Far(int p) => Status($"Version {r.Version}: {p} %", p);
        if (file.EndsWith(".apk"))
        {
            await Fetch(net, r, apk, Far);
            var ask = Env("SM64DS_SCREEN") + "/open";                                                    // app.c, main.c: Install.java
            File.WriteAllText(ask + ".part", "update"); File.Move(ask + ".part", ask, true);
            Status("Android asks whether to install version " + r.Version + ".");
            return;
        }
        var to = inside + "/cache/update.AppImage";                                                      // the headset: start.sh installs it
        if (Env("APPIMAGE") is { } me && Env("SM64DS_VR_ROOT") == null)
        {
            to = me;
            try { File.Create(me + ".part").Dispose(); }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { to = Env("SM64DS_REPORTS") + "/" + file; }
        }
        await Fetch(net, r, to, Far);
        File.SetUnixFileMode(to, UnixFileMode.UserRead | UnixFileMode.UserWrite | UnixFileMode.UserExecute | UnixFileMode.GroupRead | UnixFileMode.GroupExecute | UnixFileMode.OtherRead | UnixFileMode.OtherExecute);
        Status("Version " + r.Version + " is ready.");
        if (Env("SM64DS_VR_ROOT") == null && to != Env("APPIMAGE"))
        {
            await Ask("New version", $"Version {r.Version} is in {Path.GetDirectoryName(to)}. The file you started stands where it cannot be replaced: use the new one from now on.", ("ok", "OK"));
            return;
        }
        if (await Ask("New version", $"Version {r.Version} is ready. Restart now? Otherwise it is there at the next start.", ("later", "Later"), ("now", "Restart now")) != "now") return;
        File.WriteAllText(inside + "/cache/restart", "");
        OnScreen(() => View("ExitApp"));
    }

    internal static int Test()
    {
        var bad = 0;
        void Is(bool ok, string what) { if (!ok) { bad++; Console.WriteLine("WRONG: " + what); } }
        string sha = new('a', 64);
        string One(string tag, string file = "x.apk", string from = Ours + "download/", bool draft = false, string? digest = "sha256") =>
            $$"""{"tag_name":"{{tag}}","name":"{{tag}}: a title","draft":{{(draft ? "true" : "false")}},"assets":[{"name":"{{file}}","browser_download_url":"{{from}}{{tag}}/{{file}}","size":5{{(digest == null ? "" : $",\"digest\":\"{digest}:{sha}\"")}}}]}""";
        string? Best(string have, params string[] all) { using var d = JsonDocument.Parse("[" + string.Join(",", all) + "]"); return Pick(d.RootElement, Version.Parse(have), "x.apk", Ours + "download/")?.Version.ToString(); }
        Is(Best("0.4.4", One("v0.4.5")) == "0.4.5", "a newer one");
        Is(Best("0.4.9", One("v0.4.10"), One("v0.4.9")) == "0.4.10", "10 is more than 9");
        Is(Best("0.4.4", One("v0.4.5"), One("v0.5.0"), One("v0.4.9")) == "0.5.0", "the newest of them, in any order");
        Is(Best("0.4.4", One("v0.4.4"), One("v0.4.3")) == null, "the same or older");
        Is(Best("0.4.4", One("android-v0.5.0"), One("v0.5"), One("v0.5.0-rc1")) == null, "other tags");
        Is(Best("0.4.4", One("v0.5.0", "y.apk"), One("v0.4.5")) == "0.4.5", "without this version's file");
        Is(Best("0.4.4", One("v0.5.0", draft: true)) == null, "a draft");
        Is(Best("0.4.4", One("v0.5.0", from: "https://example.com/")) == null, "from elsewhere");
        Is(Best("0.4.4", One("v0.5.0", digest: null), One("v0.5.1", digest: "md5")) == null, "without a checksum");
        Is(Best("0.4.4") == null, "none");

        var dir = Directory.CreateTempSubdirectory().FullName;
        using var web = new System.Net.HttpListener(); var port = 20000 + Environment.ProcessId % 20000; web.Prefixes.Add($"http://127.0.0.1:{port}/"); web.Start();
        _ = Task.Run(async () => { while (true) { var c = await web.GetContextAsync(); if (c.Request.RawUrl == "/no") c.Response.StatusCode = 404; else c.Response.OutputStream.Write("hello"u8); c.Response.Close(); } });
        string right = Convert.ToHexStringLower(SHA256.HashData("hello"u8)), to = dir + "/new";
        bool Got(string path, long size, string sum) { try { Fetch(new HttpClient(), new(have0, "", "", $"http://127.0.0.1:{port}{path}", size, sum), to, _ => { }).Wait(); return true; } catch (AggregateException) { return false; } }
        File.WriteAllText(to, "old");
        Is(!Got("/a", 5, sha) && !Got("/a", 9, right) && !Got("/a", 3, right) && !Got("/no", 5, right) && File.ReadAllText(to) == "old", "a wrong download leaves the old file");
        Is(Got("/a", 5, right) && File.ReadAllText(to) == "hello", "a right one");
        Is(Directory.GetFiles(dir).Length == 1, "nothing is left over");
        Directory.Delete(dir, true);
        Console.WriteLine(bad == 0 ? "new release: ok" : bad + " wrong");
        return bad == 0 ? 0 : 1;
    }
    static readonly Version have0 = new(0, 0);
}
