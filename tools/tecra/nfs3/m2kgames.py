#!/usr/bin/env python3
"""m2kgames.py: same testy gier 3DMarka 2000 (Helicopter i Adventure, po trzy poziomy szczegółów), docs-pl/46.

  python3 -I tools/tecra/nfs3/m2kgames.py NAZWA [-o z16=1 ...]     pomiar, ok. 4 min
  python3 -I tools/tecra/nfs3/m2kgames.py NAZWA -r                 jeszcze raz wyniki z zebranych zdarzeń
  python3 -I tools/tecra/nfs3/m2kgames.py NAZWA -c                 nagranie klatek zamiast pomiaru

Wpisuje opcje do [new] w HAL.INI, uruchamia 3DMarka, wybiera w nim tylko dwie gry, bez plansz i muzyki, i mierzy: zdarzenia
HAL-a (NAZWA.udp) i próbki GPUBUSY (NAZWA.gpu.txt) w work/results/3dm/. fps każdego testu liczy ze zdarzeń i dopisuje do
gry.txt; zgadzają się z oknem szczegółów 3DMarka (zrzut 3dmg-NAZWA.png). Na koniec zamyka program i przywraca HAL.INI.
Z -c w środku każdego testu zapisuje listy kilku klatek i pamięć karty (NAZWA-1..6.cap i -1.fb, dla mkframe.py i
texalpha.py); zapis list zostaje włączony do restartu Windows, więc robić to po pomiarach.
"""
import argparse
import os
import sys
import time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import d3dprof as P
import nfsrun as N
import mark2000 as M
T = N.T
OUT = os.path.join(P.ROOT, "work", "results", "3dm")
TESTS = ["%s %s" % (g, d) for g in ("Helicopter", "Adventure") for d in ("Low", "Medium", "High")]


def setup():
    """3DMark z projektem: tylko gry, bez plansz między testami i bez muzyki."""
    if M.EXE not in N.desk("ps").upper():
        N.desk("start=%s|3DMark2000.exe" % M.DIR, "pause=3000")
        t0 = time.time()
        while "New Custom" not in N.desk() and time.time() - t0 < 60:
            time.sleep(1)
        N.desk("click=New Custom Benchmark", "pause=2500")
    if '"Yes (2 of 2)"' in N.desk():
        N.desk("at=224,361", "pause=1200", "click=Clear", "pause=300", "at=463,237", "pause=200", "at=459,260", "pause=300",
               "click=OK", "pause=800")
        N.desk("at=224,466", "pause=1200", "at=440,252", "pause=300", "at=433,424", "pause=300", "click=OK", "pause=700")
    t = N.desk()
    if t.count('"Yes (3 of 3)"') != 2 or '"Yes (2 of 2)"' in t:
        sys.exit("BŁĄD: nie udało się wybrać samych gier\n" + t)


def segments(path):
    """Zdarzenia CALL podzielone na testy: przerwa ponad 1,5 s bez Flipa kończy test."""
    ev, _ = T.read_udp_events(path)
    out, cur, prev = [], [], None
    for e in ev:
        if e[1] == 6 and e[3] & 0xFFFF == P.FLIP:
            if prev is not None and e[2] - prev > 1500 * P.MHZ * 1000:
                out.append(cur)
                cur = []
            prev = e[2]
        cur.append(e)
    return [s for s in out + [cur] if sum(1 for e in s if e[1] == 6 and e[3] & 0xFFFF == P.FLIP) > 150]


def profile(name):
    """Zbiera zdarzenia, dopóki działa test; zwraca treść okien na końcu."""
    base = os.path.join(OUT, name)
    conf = T.load_conf(argparse.Namespace(agent_timeout=30, port=None, conf=None))
    li = P.Listen(conf, base + ".udp")
    li.start()
    gpu, t0 = [], time.time()
    N.agent("HALEVENTS", 1)
    try:
        while time.time() - t0 < 600:
            t = time.time()
            N.agent("RUN", 20000, 0, "C:\\TRIDTEST", "C:\\TRIDTEST\\GPUBUSY.EXE C:\\TRIDTEST\\GPUBUSY.TXT 4", timeout=40)
            gpu.append("== %.1f\n%s" % (t, N.agent("GET", "C:\\TRIDTEST\\GPUBUSY.TXT", timeout=30).decode("utf-8", "replace")))
            if time.time() - t0 > 60 and "Details" in (text := N.desk()):
                break
    finally:
        N.agent("HALEVENTS", 0)
        time.sleep(0.5)
        li.stop = True
        li.join()
        open(base + ".gpu.txt", "w").write("".join(gpu))
    return text


def record(name, t0):
    """W środku każdego testu: pamięć karty i listy klatek. Pliki zostają na Tecrze do końca, żeby nie opóźniać testów."""
    d = "C:\\TRIDTEST\\"
    for i, at in enumerate((12, 46, 80, 114, 147, 180), 1):
        time.sleep(max(0, t0 + at - time.time()))
        for cmd in ("FBDUMP.EXE %sM2K%d.FB" % (d, i), "CAPDUMP.EXE - r",
                    "MARKTICK.EXE %sMT.TXT 1 %sGPUBUSY.EXE %sGPUBUSY.TXT 2" % (d, d, d), "CAPDUMP.EXE %sM2K%d.CAP" % (d, i)):
            N.agent("RUN", 40000, 0, "C:\\TRIDTEST", d + cmd, timeout=60)
        print("test %d: zapis od %.0f do %.0f s" % (i, at, time.time() - t0), flush=True)


def fetch(name):
    for i in range(1, 7):
        for ext, out in (("CAP", ".cap"), ("FB", "-1.fb")):
            f = "C:\\TRIDTEST\\M2K%d.%s" % (i, ext)
            data = N.agent("GET", f, timeout=120)
            N.agent("DEL", f)
            open(os.path.join(OUT, "%s-%d%s" % (name, i, out)), "wb").write(data)


def quit_mark():
    if M.EXE in N.desk("ps").upper():
        N.desk("close=3DMark2000.exe", "pause=1500")
        if "Zapisa" in N.desk():
            N.desk("click=Nie", "pause=1500")
    if M.EXE in N.desk("ps").upper():
        sys.exit("BŁĄD: 3DMark nie dał się zamknąć")


def report(name):
    """Czas klatki i fps każdego testu ze zdarzeń HAL-a (bez pierwszych i ostatnich klatek)."""
    segs = segments(os.path.join(OUT, name + ".udp"))
    lines, lost = [], 0
    for t, s in zip(TESTS, segs):
        fl = [e for e in s if e[1] == 6 and e[3] & 0xFFFF == P.FLIP and e[6] == 0]
        fl = [e for e in fl if e[2] - fl[0][2] < 29 * P.MHZ * 1000000][5:]
        ms = [(b[2] - a[2]) / P.MHZ / 1000 for a, b in zip(fl, fl[1:])]
        flip = sum(e[4] for e in fl[1:]) / P.MHZ / 1000
        dp2 = sum(e[4] for e in s if e[1] == 6 and e[3] & 0xFFFF == P.DP2 and fl[0][2] < e[2] < fl[-1][2]) / P.MHZ / 1000
        n = len(ms)
        lost += sum(b[0] - a[0] - 1 for a, b in zip(s, s[1:]) if fl[0][2] <= a[2] < fl[-1][2])
        lines.append("%-18s %6.2f fps  %6.2f ms  (95%% %.1f, Flip %.2f, DP2 %.2f, reszta %.2f)" % (
            t, 1000 * n / sum(ms), sum(ms) / n, P.pct(ms, .95), flip / n, dp2 / n, (sum(ms) - flip - dp2) / n))
        thin = [e[3:7] for e in s if e[1] == 21 and fl[0][2] < e[2] < fl[-1][2]]
        if len(thin) > 1:
            lines.append("%18s dropempty %s" % ("", P.empties(thin)))
    return "\n".join(lines) + ("" if not lost else "\n(zgubionych zdarzeń w mierzonych odcinkach: %d)" % lost)


def run(name, opts, cap):
    """Opcje HAL czyta przy starcie programu, więc 3DMark zawsze rusza od nowa."""
    quit_mark()
    old = N.agent("GET", N.INI, timeout=30)
    new = N.with_opts(old.decode("latin-1"), opts)
    if cap:
        new = new.replace("[hal]\r\n", "[hal]\r\ncapture=4000\r\n", 1)
    N.agent("PUT", N.INI, data=new.encode("latin-1"), timeout=30)
    try:
        setup()
        N.desk("click=Benchmark", "pause=1500")
        t0 = time.time()
        if cap:
            record(name, t0)
            while "Details" not in N.desk() and time.time() - t0 < 300:
                time.sleep(3)
        else:
            profile(name)
        N.desk("click=Show Details", "pause=1200", "at=400,300", "pause=200", "key=34", "pause=300", "key=34", "pause=300",
               name="3dmg-" + name)
        quit_mark()
    finally:
        N.agent("PUT", N.INI, data=old, timeout=30)
    if cap:
        return fetch(name)
    text = "== %s %s\n%s" % (name, " ".join(opts), report(name))
    with open(os.path.join(OUT, "gry.txt"), "a") as f:
        f.write(text + "\n")
    return text


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("name")
    a.add_argument("-r", "--report", action="store_true", help="tylko wyniki z zebranego NAZWA.udp")
    a.add_argument("-c", "--capture", action="store_true")
    a.add_argument("-o", "--opt", action="append", default=[])
    a = a.parse_args()
    os.makedirs(OUT, exist_ok=True)
    print(report(a.name) if a.report else run(a.name, a.opt, a.capture), flush=True)


if __name__ == "__main__":
    main()
