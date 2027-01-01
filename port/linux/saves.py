"""port/linux/saves.py: the game's folder "save" as one .zip and back, in the format of the phone's (android/java/.../Saves.java); also a zipped "save" folder of the Windows version, or its sm64ds.sav alone.
saves.py KIT: the window behind the launcher's button. saves.py --test: checks itself."""
import contextlib, datetime, os, shutil, sys, zipfile

OWN = "account.dat", "lobby_install.txt"                                   # who this computer is for Tango's server: neither in a backup, which may be given away, nor taken from one
MOST, FILES = 64 << 20, 5000


class Bad(Exception): pass


def paths(kit): return (kit + "/save" + end for end in ("", ".new", ".before"))


def clear_staging(kit):
    shutil.rmtree(kit + "/save.new", ignore_errors=True)
    try: os.remove(kit + "/save.read")
    except OSError: pass


@contextlib.contextmanager
def locked(kit):
    """Exclude Play and setup, which take the same per-root lock."""
    import fcntl
    with open(os.path.dirname(os.path.abspath(kit)) + "/.setup.lock", "a") as f:
        try: fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError: raise Bad("Another game or setup is already running. Wait for it to finish.")
        yield


def recover(kit):
    """Finish an interrupted restore or Undo without discarding an ambiguous generation."""
    save, new, before = paths(kit); putting, undoing = kit + "/save.put", kit + "/save.undo"
    if os.path.isdir(putting) and os.path.isdir(undoing):
        raise Bad("Save recovery is ambiguous; save.put and save.undo both exist.")
    if os.path.isdir(putting):
        if os.path.exists(save) and os.path.exists(before) and os.path.exists(new):
            raise Bad("Save recovery is ambiguous; save, save.new and save.before all exist during a restore.")
        if not os.path.exists(save):
            if not os.path.isdir(before) and os.path.exists(new):
                raise Bad("Save recovery cannot identify the current generation.")
            os.rename(putting, save); clear_staging(kit)
            return
        if os.path.isdir(before): os.rename(before, new)
        os.rename(save, before); os.rename(putting, save); clear_staging(kit)
        return
    if os.path.isdir(undoing):
        if not os.path.exists(save):
            if not os.path.isdir(before): raise Bad("Save recovery cannot find either generation.")
            os.rename(before, save)
        if not os.path.exists(before): os.rename(undoing, before)
        if os.path.isdir(undoing): raise Bad("Save recovery is ambiguous; save, save.before and save.undo all exist.")
        return
    if os.path.exists(new) and not os.path.exists(kit + "/save.read") and not (os.path.isdir(save) and os.path.isdir(before)):
        raise Bad("Save recovery is ambiguous; save.new may contain the current generation.")
    if not os.path.exists(save) and os.path.isdir(before): os.rename(before, save)


def files(kit):
    save = next(paths(kit))
    return sorted(os.path.relpath(os.path.join(d, f), save) for d, _, fs in os.walk(save) for f in fs if f not in OWN and not os.path.islink(os.path.join(d, f)))


def write(kit, to):
    save, part = next(paths(kit)), to + ".part"
    recover(kit)
    try:
        with zipfile.ZipFile(part, "w", zipfile.ZIP_DEFLATED, strict_timestamps=False) as z:
            for f in files(kit): z.write(save + "/" + f, "save/" + f)
        os.replace(part, to)
    finally:
        if os.path.exists(part): os.remove(part)


def read(kit, path):
    """what is in the file, as save.new: how many files. Changes nothing yet"""
    save, new, _ = paths(kit); recover(kit); shutil.rmtree(new, ignore_errors=True)
    open(kit + "/save.read", "w").close()                                  # distinguishes new staging from an old interrupted Undo
    try:
        if not zipfile.is_zipfile(path):
            with open(path, "rb") as f: b = f.read(8193)
            if b"ds coop!" in b: raise Bad("That is the save of a co-op room. Restore those with a .zip of the whole save folder.")
            if len(b) != 8192 or b[2:10] != b"ds mario": raise Bad("That is not a save of this game.")
            if os.path.isdir(save): shutil.copytree(save, new, symlinks=True)        # only this one changes
            os.makedirs(new, exist_ok=True)
            with open(new + "/sm64ds.sav", "wb") as f: f.write(b)
            return 1
        n, room = 0, MOST
        with zipfile.ZipFile(path) as z:
            all = [(i, i.filename.replace("\\", "/")) for i in z.infolist() if not i.is_dir()]
            top = "save/" if any(name.startswith("save/") for _, name in all) else "" if any(name == "sm64ds.sav" for _, name in all) else None
            if top is None: raise Bad("There are no saves of this game in that file.")
            for i, name in all:
                parts = name[len(top):].split("/")
                if not name.startswith(top) or parts[-1] in OWN: continue
                if any(p in ("", ".", "..") for p in parts): raise Bad("That is not a backup of this game.")
                n += 1; to = os.path.join(new, *parts); os.makedirs(os.path.dirname(to), exist_ok=True)
                with z.open(i) as f: b = f.read(room + 1)
                room -= len(b)
                if n > FILES or room < 0: raise Bad("That backup is too large.")
                with open(to, "wb") as f: f.write(b)
        if not n: raise Bad("There are no saves of this game in that file.")
        return n
    except (OSError, zipfile.BadZipFile, RuntimeError, NotImplementedError, EOFError, ValueError, zipfile.zlib.error) as e:
        clear_staging(kit); raise Bad("That file can't be read: %s" % e)
    except Bad: clear_staging(kit); raise


def put(kit):
    """what read() read takes the place of the saves, which stay as save.before"""
    save, new, before = paths(kit); putting = kit + "/save.put"
    recover(kit)
    for f in OWN:
        if os.path.isfile(save + "/" + f): shutil.copy2(save + "/" + f, new + "/" + f)
    try:
        os.rename(new, putting)                                           # a confirmed restore, distinct from read() staging
        if os.path.isdir(before): os.rename(before, new)                   # keep the old Undo generation until the new one is published
        if os.path.isdir(save): os.rename(save, before)
        os.rename(putting, save)
        clear_staging(kit)
    except OSError:
        if os.path.isdir(putting):
            if not os.path.exists(save) and os.path.isdir(before): os.rename(before, save)
            if os.path.isdir(new) and not os.path.exists(before): os.rename(new, before)
            if not os.path.exists(new): os.rename(putting, new)
        raise


def swap(kit):
    """the saves and those from before the last restore change places"""
    save, new, before = paths(kit); undoing = kit + "/save.undo"; moved = False
    recover(kit)
    if not os.path.isdir(before): raise Bad("There is no earlier save to undo.")
    clear_staging(kit)
    try:
        if os.path.isdir(save): os.rename(save, undoing); moved = True
        os.rename(before, save)
        if moved: os.rename(undoing, before)
    except OSError:
        if moved:
            if os.path.exists(save) and not os.path.exists(before): os.rename(save, before)
            if not os.path.exists(save) and os.path.isdir(undoing): os.rename(undoing, save)
        raise


def playing(kit):
    """the game would write its own over them"""
    game = os.path.realpath(os.path.dirname(os.path.abspath(kit)) + "/game/walk_window")
    for p in filter(str.isdigit, os.listdir("/proc")):
        try:
            if os.readlink("/proc/%s/exe" % p).removesuffix(" (deleted)") == game: return True
        except OSError: pass
    return False


def window(kit):
    import tkinter as tk
    from tkinter import filedialog, messagebox, ttk
    w = tk.Tk(className="sm64ds-ports"); w.title("Saves"); w.resizable(False, False)
    try: w.tk.call("tk_getOpenFile", "-none")                              # loads Tk's file window, which then can leave out the hidden folders
    except tk.TclError: w.tk.call("set", "::tk::dialog::file::showHiddenVar", "0")
    f = ttk.Frame(w, padding=24); f.grid()
    ttk.Label(f, wraplength=420, justify="left", text="A backup is one .zip with all your saves. It also fits the Android version. From Windows, take a .zip of the game's \"save\" folder, or just its sm64ds.sav.\n\n"
              "Your progress in Adventure Online is not in it: Tango's server keeps that.").grid(sticky="w")
    said = ttk.Label(f, wraplength=420, justify="left")
    home = os.path.expanduser("~")

    def do(what):
        try:
            with locked(kit):
                recover(kit)
                said.configure(text=what() or said.cget("text"))
                undo.configure(state="normal" if os.path.isdir(kit + "/save.before") else "disabled")
        except (Bad, OSError) as e: said.configure(text=str(e))

    def free():
        if playing(kit): raise Bad("Close the game first.")

    def out():
        if not files(kit): raise Bad("There are no saves yet.")
        p = filedialog.asksaveasfilename(parent=w, title="Back up the saves", initialdir=home, initialfile="SM64DS-saves-%s.zip" % datetime.date.today(), defaultextension=".zip", filetypes=[("Backup", "*.zip")])
        if p: write(kit, p); return "Backed up: " + p

    def back():
        free(); p = filedialog.askopenfilename(parent=w, title="Restore saves", initialdir=home, filetypes=[("Backup or save", "*.zip *.sav *.ZIP *.SAV"), ("All files", "*")])
        if not p: return
        n = read(kit, p)
        if not messagebox.askokcancel("Restore saves", "Replace your saves on this computer by the ones in this file (%d %s)? You can undo it here." % (n, "file" if n == 1 else "files"), parent=w):
            clear_staging(kit); return
        free(); put(kit); return "The saves are restored."

    def again(): free(); swap(kit); return "The saves from before are back."
    for text, what in ("Back up the saves", out), ("Restore saves", back), ("Undo the last restore", again):
        undo = ttk.Button(f, text=text, command=lambda what=what: do(what)); undo.grid(sticky="we", pady=(12, 0))
    said.grid(sticky="w", pady=(16, 0)); do(lambda: None); w.mainloop()


def test():
    import tempfile
    with tempfile.TemporaryDirectory() as t:
        kit = t + "/kit"; save = kit + "/save/"; sav = lambda c, kind=b"ds mario": b"\1\2" + kind + c * 8182
        def text(p, b): os.makedirs(os.path.dirname(p), exist_ok=True); open(p, "wb").write(b)
        def get(p): return open(p, "rb").read()
        def zipped(*names):
            with zipfile.ZipFile(t + "/x.zip", "w") as z: [z.writestr(n, sav(b"w")) for n in names]
            return t + "/x.zip"
        text(save + "coop/a.coopsav", b"1"); text(save + "sm64ds.sav", sav(b"a")); text(save + "account.dat", b"secret")
        write(kit, t + "/b.zip"); assert sorted(zipfile.ZipFile(t + "/b.zip").namelist()) == ["save/coop/a.coopsav", "save/sm64ds.sav"]
        text(save + "sm64ds.sav", sav(b"b")); assert read(kit, t + "/b.zip") == 2 and get(save + "sm64ds.sav") == sav(b"b")
        put(kit); assert get(save + "sm64ds.sav") == sav(b"a") and get(save + "coop/a.coopsav") == b"1" and get(save + "account.dat") == b"secret"
        swap(kit); assert get(save + "sm64ds.sav") == sav(b"b"); swap(kit); assert get(save + "sm64ds.sav") == sav(b"a")
        text(t + "/one.sav", sav(b"c")); assert read(kit, t + "/one.sav") == 1; put(kit); assert get(save + "sm64ds.sav") == sav(b"c") and get(save + "coop/a.coopsav") == b"1"
        assert read(kit, zipped("sm64ds.sav", "coop\\q.coopsav", "account.dat")) == 2; put(kit); assert get(save + "coop/q.coopsav") == sav(b"w") and get(save + "account.dat") == b"secret"      # what Windows zips
        for bad in "save/../../out", "save//etc/x", "other/file", "save/account.dat":
            try: read(kit, zipped(bad)); assert False, bad
            except Bad: assert not os.path.exists(kit + "/save.new") and not os.path.exists(t + "/out")
        for b in sav(b"x", b"ds coop!"), sav(b"ds coop!")[:8192], b"short", b"PK\3\4 broken":
            text(t + "/bad.sav", b)
            try: read(kit, t + "/bad.sav"); assert False, b[:12]
            except Bad: assert get(save + "sm64ds.sav") == sav(b"w") and not os.path.exists(kit + "/save.new")
        shutil.rmtree(kit); os.makedirs(kit); assert read(kit, t + "/b.zip") == 2; put(kit); assert get(save + "sm64ds.sav") == sav(b"a") and not os.path.exists(kit + "/save.before")          # nothing played yet
    print("saves.py: ok")


if __name__ == "__main__": test() if sys.argv[1:] == ["--test"] else window(sys.argv[1])
