#!/usr/bin/env python3
"""nfsrun.py: jeden pomiar NFS3 w 1024x768 od startu gry do jej zamknięcia (docs-pl/44).

  python3 -I tools/tecra/nfs3/nfsrun.py NAZWA [-b 16|32] [-s SEK] [-d SEK] [-c] [-t] [-o z16=1 ...]

Wpisuje opcje -o do [new] w HAL.INI, uruchamia grę, w Options -> Graphics wybiera 1024x768x16 (przy -b 32 zostaje
1024x768x32, z którym gra startuje), rusza wyścig i mierzy d3dprof.py: NAZWA-stoi (auto na starcie) i, z -d,
NAZWA-jazda (gaz wciśnięty). Zrzut wyścigu: work/results/desk/NAZWA.png. Przy -c zapisuje
też listy komend (work/results/nfs3/NAZWA.cap, kilka klatek co 1 s; dla capdec.py, drawseq.py i mkframe.py); taki zapis zostaje włączony
do restartu Windows, więc robić go po pomiarach. Przy -t zamiast pomiaru: listy i pamięć karty
(FBDUMP.EXE przed i po zapisie list) na starcie i w dwóch miejscach jazdy, dla texalpha.py. Na koniec zamyka grę przez jej menu i
przywraca HAL.INI. Innych ustawień gry nie zmienia. Kroki menu zakładają stan z 25.12.2026 (Single Race, Hometown).
"""
import argparse
import os
import subprocess
import sys
HERE = os.path.dirname(os.path.abspath(__file__))
TECRA = os.path.dirname(HERE)
sys.path.insert(0, TECRA)
import tecractl as T

RES = os.path.join(os.path.dirname(os.path.dirname(TECRA)), "work", "results", "nfs3")
INI = "C:\\TRIDTEST\\HAL.INI"
GAME = ("C:\\Moje Dokumenty\\Need_for_Speed_III_Hot_Pursuit_Win_Preinstalled_EN\\"
        "Need_for_Speed_III_Hot_Pursuit_Win_Preinstalled_EN\\Game Files")
UP, DOWN, RIGHT, LEFT, ENTER, ESC = 38, 40, 39, 37, 13, 27


def agent(*call, **kw):
    conf = T.load_conf(argparse.Namespace(agent_timeout=30, port=None, conf=None))
    s = T.wait_agent(conf, 30, quiet=True)
    try:
        return s.call(*call, **kw)[1]
    finally:
        s.close()


def desk(*steps, name=None):
    cmd = [sys.executable, "-I", os.path.join(TECRA, "desk.py")] + (["-n", name] if name else ["-t"])
    return subprocess.run(cmd + list(steps), capture_output=True, text=True).stdout


def keys(*seq):
    out = ["only=NFS3.EXE"]
    for k, ms in seq:
        out += ["key=%d,160" % k, "pause=%d" % ms]
    return out


def with_opts(text, opts):
    names = {o.split("=")[0] for o in opts}
    out, done = [], False
    for line in text.replace("\r", "").split("\n"):
        if line.split("=")[0].strip() in names or not line.strip():
            continue
        out.append(line)
        if line.strip().lower() == "[new]":
            out += opts
            done = True
    return "\r\n".join(out + ([] if done or not opts else ["[new]"] + opts)) + "\r\n"


def capture(name, secs=4, then=None):
    """Listy komend z trwającego wyścigu: MARKTICK co sekundę zwalnia budżet zapisu na następne klatki."""
    d = "C:\\TRIDTEST\\"
    for cmd in ("CAPDUMP.EXE - r", "MARKTICK.EXE %sMT.TXT 1 %sGPUBUSY.EXE %sGPUBUSY.TXT %d" % (d, d, d, secs),
                "CAPDUMP.EXE %sNFSCAP.BIN" % d):
        agent("RUN", 40000, 0, "C:\\TRIDTEST", d + cmd, timeout=60)
    if then:
        then()
    data = agent("GET", d + "NFSCAP.BIN", timeout=120)
    agent("DEL", d + "NFSCAP.BIN")
    with open(os.path.join(RES, name + ".cap"), "wb") as f:
        f.write(data)
    print("zapis list: %s.cap, %d B" % (name, len(data)))


def textures(name):
    """Listy klatek i pamięć karty przed nimi i po nich: NAZWA.cap, NAZWA-1.fb, NAZWA-2.fb."""
    d = "C:\\TRIDTEST\\"
    dump = lambda i: agent("RUN", 40000, 0, "C:\\TRIDTEST", d + "FBDUMP.EXE %sFB%d.BIN" % (d, i), timeout=60)
    dump(1)
    capture(name, 2, lambda: dump(2))
    for i in (1, 2):
        data = agent("GET", d + "FB%d.BIN" % i, timeout=120)
        agent("DEL", d + "FB%d.BIN" % i)
        with open(os.path.join(RES, "%s-%d.fb" % (name, i)), "wb") as f:
            f.write(data)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("name")
    a.add_argument("-b", "--bpp", type=int, choices=(16, 32), default=16)
    a.add_argument("-s", "--stand", type=int, default=6)
    a.add_argument("-d", "--drive", type=int, default=0)
    a.add_argument("-c", "--capture", action="store_true")
    a.add_argument("-t", "--textures", action="store_true")
    a.add_argument("-o", "--opt", action="append", default=[])
    a = a.parse_args()
    if "NFS3.EXE" in desk("ps"):
        sys.exit("NFS3 już działa: najpierw ją zamknij")
    old = agent("GET", INI, timeout=30)
    new = with_opts(old.decode("latin-1"), a.opt)
    if a.capture or a.textures:
        new = new.replace("[hal]\r\n", "[hal]\r\ncapture=2048\r\n", 1)
    agent("PUT", INI, data=new.encode("latin-1"), timeout=30)
    try:
        desk("start=%s|nfs3.exe -nomovies" % GAME, "pause=10000", *keys((ENTER, 3000), (ENTER, 3500), (RIGHT, 350)))
        nav = [(RIGHT, 350), (UP, 350), (UP, 350), (UP, 350), (ENTER, 2500)]                    # Options
        if a.bpp == 16:
            nav += [(DOWN, 350), (DOWN, 350), (ENTER, 2500), (UP, 350), (UP, 350), (UP, 350),
                    (ENTER, 1200), (UP, 350), (ENTER, 1200)] + [(UP, 350)] * 7                  # x16, Done
            desk(*keys(*nav), name=a.name + "-menu")
            nav = [(ENTER, 2500)]
            desk(*keys(*nav, (UP, 350), (UP, 350), (UP, 600)), name=a.name + "-race")
        else:
            desk(*keys(*nav, (UP, 600)), name=a.name + "-race")
        text = desk(*keys((ENTER, 13000)), name=a.name)
        mode = [x for x in text.splitlines() if x.startswith("ekran")]
        print(a.name, " ".join(a.opt) or "bez opcji", "|", mode[-1] if mode else "?")
        prof = [sys.executable, "-I", os.path.join(HERE, "d3dprof.py")]
        for tag, secs in (("stoi", a.stand), ("jazda", a.drive)):
            if not secs or a.textures:
                continue
            if tag == "jazda":
                desk("only=NFS3.EXE", "down=38")
            r = subprocess.run(prof + ["%s-%s" % (a.name, tag), str(secs)], capture_output=True, text=True).stdout
            if tag == "jazda":
                desk("up=38")
            want = ("klatek", "Surf.Flip", "D3D3.Draw", "poza HAL", "próbek", "listy D3D", "ścinki")
            print(tag, *[x for x in dict.fromkeys(r.splitlines()) if any(w in x for w in want) and "wywołań" not in x],
                  sep="\n  ")
        if a.textures:
            textures(a.name + "-stoi")
            for i, secs in ((1, 6), (2, 15)):
                desk("only=NFS3.EXE", "down=38", "pause=%d000" % secs)
                textures("%s-jazda%d" % (a.name, i))
            desk("up=38", name=a.name + "-jazda")
        elif a.capture:
            capture(a.name)
        desk(*keys((ESC, 1800), (UP, 450), (DOWN, 450), (DOWN, 450), (DOWN, 450), (ENTER, 1500), (UP, 600),
                   (ENTER, 1500), (LEFT, 350), (ENTER, 4000)))
        if "NFS3.EXE" in desk("ps"):
            desk(name=a.name + "-koniec")
            print("UWAGA: gra nadal działa, zrzut %s-koniec.png" % a.name)
    finally:
        agent("PUT", INI, data=old, timeout=30)


if __name__ == "__main__":
    main()
