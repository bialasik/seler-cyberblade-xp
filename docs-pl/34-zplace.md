# Położenie Z16, Clear i koszt odczytu Z przy mieszaniu

20.12.2026 · Tecra 8200 · 9910 rev. 63h · Windows 98 SE · HAL new · [plan D0.1 i D0.4](33-plan-d3d.md)

**Decyzja.** Zachować alokator i Clear 2D w 16 bpp. Największą oszczędność dało
pominięcie odczytu Z w przypadku, w którym wszystkie piksele przechodzą test.
To uzasadnia dalsze pomiary [pasów Z16](32-pasy-z16.md) z uwzględnieniem kosztu CPU.

## Pomiar

[ZPLACE](../tools/tecra/bench/zplace.c) pożycza bufor AGP przez
[agplist.h](../tools/tecra/bench/agplist.h). DirectDraw przydziela poza ekranem
1920×1920 RGB565. Z tego obszaru wydzielamy kolor, przerwę, Z16 i dwie tekstury
64×64 na końcu. Kolor we wszystkich seriach zaczynał się pod 0x001C0C00.
Pitch obu buforów wynosił 1280 albo 2048 B. Z zaczyna się za kolorem plus
0 lub kolejne potęgi dwójki od 256 B do 4 MiB. Zero występuje dwa razy w serii.

Jedna próbka obejmuje uruchomienie własnej listy i oczekiwanie do bezczynności GPU.
Przygotowanie powierzchni przez CPU, budowa listy i odczyt wyniku są poza pomiarem.
Każdy tryb pokrywa cały cel. Zapis używa LEQUAL i Z=0,5 przy początkowym Z=1,
odrzucanie tego samego trójkąta zaczyna od Z=0. Dwie tekstury dają po modulacji
zielony. Mieszanie SRCALPHA/INVSRCALPHA odbywa się bez zapisu Z. Dithering wyłączony.

Mediany w µs ze wszystkich odstępów. A–F to sześć serii po 17 pomiarów na rozdzielczość.
C–F zawierają też Clear 32 bpp, E–F dodatkowo mieszanie bez testu Z.

| Operacja | 640×480 | 1024×768 |
| --- | ---: | ---: |
| Test i zapis Z | 2522 | 6442,5 |
| Odrzucenie przez Z | 759 | 1901 |
| Dwie tekstury z Z | 3548,5 | 8281 |
| Mieszanie z Z | 2840 | 7178 |
| Clear koloru i Z, czworokąt 3D | 1667 | 4266 |
| Clear 2D, 16 bpp | 1421 | 3627 |
| Clear 2D, po dwa piksele | 1421 | 3627,5 |
| Mieszanie bez Z | 1797 | 4582 |

## Interpretacja

- **Położenie.** Dla każdego odstępu liczymy skrócenie czasu względem średniej
  obu kontroli 0 w tej samej serii, potem medianę tych procentów. Przy 640×480
  przerwa 32 KiB dała w A i B 2380 i 2379 µs zapisu Z, w obu próbach w środku
  serii. Po permutacji C i D było po 2524 µs. Przy 1024×768 przerwa 4 MiB dała
  medianę poprawy 3,40% w zapisie Z (najmniej 0,48%), 1,40% z teksturami
  i 1,74% przy mieszaniu. Clear 3D zyskał 5,32% w medianie, ale w jednej serii
  0%, a 2D jest szybsze. Wahania widać nawet przy wyłączonym teście Z.
  Nie znamy mapowania banków. Zbadaliśmy jeden adres koloru i wybrane odstępy.
- **Clear.** W zapisie oryginału dla znacznika 1 widać dwa wypełnienia 640×480
  z komendą 0xF0010102 i domknięciami 1×1. [D3DBENCH](../tools/tecra/bench/d3dbench.c)
  mierzy 1,84 ms dla pustej klatki z prezentacją. Różnicy względem 1,421 ms
  nie można przypisać samemu Flipowi, bo zmienia się też tryb pracy.
- **Mieszanie.** Tylko E i F, z Z i bez Z odpowiednio 2840 i 1797 µs (−36,7%)
  oraz 7196,5 i 4582 µs (−36,3%). Kolor 0400 i Z FFFF w obu wariantach.
  Daje to ok. 3,3 ns oszczędności na pikselu w tym obciążeniu. Przy ocenie
  podziału na pasy warto porównać ten budżet z kosztem śledzenia i dodatkowych
  emisji. W grze część pikseli odpada i dochodzą tekstury, więc potrzebny jest
  osobny pomiar całej klatki.

Wszystkie serie przeszły kontrolę próbek koloru i Z. Dodatkowo ZPU przy 640×480
i przerwie 0 sprawdził każdy piksel we wszystkich ośmiu wariantach. Po testach
agent zgłosił crashed=0 i lost_total=0.

## Odtworzenie

Na Macu zbudować program i wysłać do katalogu testowego. Przykład kontroli i serii A.

```sh
make -C tools/tecra/bench check
python3 -I tools/tecra/tecractl.py put tools/tecra/bench/build/zplace.exe 'C:\TRIDTEST\ZPLACE.EXE'
python3 -I tools/tecra/tecractl.py run --timeout 35 --guard 'C:\TRIDTEST\ZPLACE.EXE' 'C:\TRIDTEST\ZPU.TXT' 6sf
python3 -I tools/tecra/tecractl.py run --timeout 35 --guard 'C:\TRIDTEST\ZPLACE.EXE' 'C:\TRIDTEST\ZP6A.TXT' 6
python3 -I tools/tecra/tecractl.py get 'C:\TRIDTEST\ZP6A.TXT' work/results/d3d/zp6A.txt
```

Pierwszy znak 6 lub 1 wybiera 640×480 albo 1024×768. A i E idą kolejno, B ma
przyrostek r (od końca), C ma p (permutacja), D i F mają pr. Obecna wersja
wykonuje osiem wariantów w każdej serii. Opcja s ogranicza próbę do przerwy 0,
f sprawdza cały obraz. Wyniki lokalne w work/results/d3d.

```sh
python3 -I tools/tecra/zplace.py work/results/d3d/zp[16][A-F].txt
python3 -I tools/tecra/zplace.py work/results/d3d/zp[16][EF].txt
python3 -I tools/tecra/capdec.py work/results/cap-d3d.bin --dump 1 --n 25
```
