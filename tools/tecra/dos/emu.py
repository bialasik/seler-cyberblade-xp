#!/usr/bin/env python3
"""emu.py: DOS w QEMU na Macu, do prób DAGENT.COM, dos.py i glide/dos bez Tecry (docs-pl/05).

  emu.py boot FD14-FloppyEdition.zip    raz: dyskietka startowa z FreeDOS 1.4 (https://www.freedos.org/download/)
  emu.py disk                           dysk C: z katalogu work/dos/qemu/c; powtórzyć po każdej zmianie w nim.
                                        HIMEMX.EXE w nim daje pamięć XMS jak HIMEM.SYS na Tecrze
                                        (https://github.com/Baron-von-Riedesel/HimemX/releases)
  emu.py start [PROCESOR] | stop        maszyna działa w tle, a zmiany na jej dysku znikają po wyłączeniu; procesor
                                        jak w QEMU: pentium3 (bez podania) albo pentium2 (bez SSE)
  emu.py shot PLIK.png                  ekran z samego emulatora, także w trybach VESA, których dos.py tu nie czyta
  emu.py mon 'info registers'           polecenie monitora QEMU
  emu.py krok ...                       wszystko inne wykonuje dos.py: emu.py 'run=C:\\DOOMSW|DOOM.EXE' pause=5

Układu CyberBlade XP emulator nie ma. Biblioteka z `make -C glide/dos fake` trzyma jego rejestry w pamięci i pokazuje
obraz na karcie VGA z QEMU. Sprawdza więc wywołania gier i to, co same wpiszą do pamięci ekranu, a nie rysowanie.
Testy zgodności: DOSHOST='--host 127.0.0.1:17098 --token 0102030405060708' glide/dos/run.sh NAZWA t01 ...
"""
import os
import shutil
import socket
import struct
import subprocess
import sys
import time
import zipfile
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import dos

Q = os.path.join(dos.ROOT, "work", "dos", "qemu")
C, BOOT, DISK, MON = (os.path.join(Q, x) for x in ("c", "boot.img", "disk.dmg", "mon"))
HOST, PORT, TOKEN = "127.0.0.1", 17098, "0102030405060708"
CONFIG = ("LASTDRIVE=Z\nFILES=40\nBUFFERS=20\nDEVICE=C:\\HIMEMX.EXE\n"
          "SHELL=\\FREEDOS\\BIN\\COMMAND.COM \\FREEDOS\\BIN /E:1024 /P=\\FDAUTO.BAT\n")
AUTO = ("@echo off\nset PATH=A:\\FREEDOS\\BIN\nset COMSPEC=A:\\FREEDOS\\BIN\\COMMAND.COM\nC:\n"
        "CALL C:\\TRIDTEST\\DOS\\DOSRUN.BAT\necho PO AGENCIE\n")


def replace(d, name, text):
    """Podmienia w miejscu plik z katalogu głównego obrazu FAT12 (nie dłuższy niż jego klastry)."""
    bps, spc, res, nf, ne, _, _, spf = struct.unpack_from("<HBHBHHBH", d, 11)
    root = (res + nf * spf) * bps
    for e in range(root, root + ne * 32, 32):
        if d[e + 11] == 15 or d[e:e + 11] != name:
            continue
        c, at = struct.unpack_from("<H", d, e + 26)[0], []
        while 2 <= c < 0xFF0:
            at.append(root + ne * 32 + (c - 2) * spc * bps)
            v = struct.unpack_from("<H", d, res * bps + c * 3 // 2)[0]
            c = v >> 4 if c & 1 else v & 0xFFF
        new = text.replace("\n", "\r\n").encode("ascii")
        if len(new) > len(at) * spc * bps:
            sys.exit("za długi " + name.decode())
        for k, o in enumerate(at):
            d[o:o + spc * bps] = new[k * spc * bps:(k + 1) * spc * bps].ljust(spc * bps, b"\0")
        struct.pack_into("<I", d, e + 28, len(new))
        return
    sys.exit("nie ma %s na dyskietce" % name.decode())


def boot(path):
    d = bytearray(zipfile.ZipFile(path).read("144m/x86BOOT.img"))
    replace(d, b"FDCONFIGSYS", CONFIG)
    replace(d, b"FDAUTO  BAT", AUTO)
    os.makedirs(Q, exist_ok=True)
    open(BOOT, "wb").write(d)


def disk():
    """Obraz FAT16 z katalogu c; QEMU umie wystawić katalog wprost, ale przy zapisach się wywracał."""
    to = os.path.join(C, "TRIDTEST", "DOS")
    os.makedirs(to, exist_ok=True)
    for f in ("DAGENT.COM", "DMOUSE.COM", "DOSRUN.BAT"):
        shutil.copy(os.path.join(HERE, "build", f), to)
    open(os.path.join(to, "DAGENT.CFG"), "wb").write(bytes.fromhex(TOKEN) + bytes((10, 0, 2, 15))
                                                     + struct.pack("<HHB", dos.PORT, 0, 0))
    open(os.path.join(to, "GO.FLG"), "w").write("1\r\n")
    subprocess.run(["hdiutil", "create", "-quiet", "-ov", "-size", "400m", "-fs", "MS-DOS FAT16", "-layout", "MBRSPUD",
                    "-volname", "QDOS", "-srcfolder", C, "-format", "UDRW", "-o", DISK], check=True)


def mon(cmd):
    s = socket.socket(socket.AF_UNIX)
    s.settimeout(5)
    s.connect(MON)
    b = b""
    while not b.endswith(b"(qemu) "):
        b += s.recv(65536)
    s.sendall(cmd.encode() + b"\n")
    b = b""
    while not (b.endswith(b"(qemu) ") and b"\n" in b):
        d = s.recv(65536)
        if not d:                               # quit
            return ""
        b += d
    return b.decode("latin-1").replace("\r", "").split("\n", 1)[1][:-7]


def stop():
    try:
        mon("quit")
    except OSError:
        pass


def start(cpu="pentium3"):
    stop()
    try:
        os.remove(MON)
    except FileNotFoundError:                   # QEMU usuwa je sam, czasem dopiero teraz
        pass
    subprocess.Popen(["qemu-system-i386", "-snapshot", "-M", "pc", "-cpu", cpu, "-m", "64", "-display", "none",
                      "-serial", "none", "-parallel", "none", "-drive", "file=%s,format=raw,if=floppy" % BOOT,
                      "-boot", "a", "-drive", "file=%s,format=raw" % DISK, "-nic", "none",
                      "-netdev", "user,id=n0,hostfwd=udp:%s:%d-:%d" % (HOST, PORT, dos.PORT),
                      "-device", "i82801,netdev=n0", "-monitor", "unix:%s,server,nowait" % MON],
                     stdin=subprocess.DEVNULL, stdout=open(os.path.join(Q, "qemu.log"), "w"), stderr=subprocess.STDOUT,
                     start_new_session=True)
    t0, d = time.monotonic(), dos.Dos(HOST, PORT, bytes.fromhex(TOKEN))
    while time.monotonic() - t0 < 40:
        if dos.in_dos(d, 1):
            print("DOS po %d s" % (time.monotonic() - t0))
            return
    sys.exit("DOS nie odpowiada, patrz work/dos/qemu/qemu.log")


def shot(path):
    ppm = os.path.join(Q, "shot.ppm")
    mon("screendump " + ppm)
    time.sleep(0.2)
    b = open(ppm, "rb").read()
    head = b.split(None, 4)[:4]                 # P6, szerokość, wysokość, 255
    w, h = int(head[1]), int(head[2])
    dos.png(path, w, h, b[len(b) - w * h * 3:])
    print("%s: %d×%d" % (path, w, h))


def main(a):
    cmds = {"boot": boot, "disk": disk, "start": start, "stop": stop, "shot": shot}
    if a[:1] == ["mon"]:
        print(mon(a[1]), end="")
    elif a and a[0] in cmds:
        cmds[a[0]](*a[1:])
    elif a and a[0] not in ("-h", "--help"):
        return dos.main(["--host", "%s:%d" % (HOST, PORT), "--token", TOKEN] + a)
    else:
        print(__doc__)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
