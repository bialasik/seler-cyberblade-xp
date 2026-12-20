# Rozbryzgi i koszt mieszania na CyberBlade XP

## Co obciąża kartę

W zapisanym demo001 przy 1024×768 równoczesna zmiana `com_blood` i `cg_gibs` z 1 na 0
dała 25,2 → 26,7 FPS. W tych samych 68 najwolniejszych odstępach przebiegu bazowego
średnia spadła z 72,23 do 55,04 ms. Porównanie obejmuje też szczątki.
Dane lokalne są w `work/results/fx36/{list,off}.LOG` i odpowiadających plikach qcon.


Lista tekstur dema i rozkład alfy pozwalają przypisać obiekt 1233 z docs/09 do
`gfx/damage/blood_spurt.tga`, a 1229 do dymu. Dla 1233 pole trójkątów przed
testem Z w odstępach 937–942 wynosi 48,83 mln pikseli. Z 4096 tekseli 2215 ma
zerową alfę po konwersji do RGBA4444. Drobne krople blisko brzegów ograniczają
skuteczność jednego prostokąta. Filtracja i wzajemne przesłanianie sprawiają,
że udział pustych tekseli nie określa wprost możliwej oszczędności.

## Opcja eksperymentalna

`alphaclip=3` zaczyna od obrysu trybu 2. Dla kwalifikujących się tekstur 64×64
liczy przy wysłaniu poziomu bazowego sumy prefiksowe niezerowych alf (8450 B RAM).
Działa po sprawdzeniach alphazero, ze stałym 1/w, UV w [0,1], przy powiększeniu,
bez frontsort dla trójkąta i z `zskip=0`. Minimalne pole to 32 768 px².
W maksymalnie 16 poziomych pasach zwęża nożyczki od obu brzegów krokami po 8 px.
Każdy krok wymaga pustego prostokąta w UV z zapasem jednego teksela.
Pozostają oryginalne wierzchołki, kolejność mieszania, test Z i próg alfa.
Brak maski lub mały zysk pozostawia tryb 2. Sterownik nie sprawdza nazwy tekstury ani gry.

W pierwszej próbie krok 16 px i próg 8192 + 1500 × liczba pasów dały 0 trafień na 901.
Przy kroku 8 i progu 2048 + 350 × liczba pasów uzyskaliśmy 715 trafień i 10 975 pasów.
Licznik `cut_kpx` sumuje pole odciętych prostokątów, również poza trójkątem.
To heurystyka opłacalności. Koszt dodatkowych poleceń ogranicza zysk.

## GLBENCH u, Tecra 8200, 20.12.2026

W prywatnym katalogu programu umieścić ALPHA.BIN, 4096 bajtów alfy w kolejności
wierszy tekstury. Dla lokalnej kopii dema z nieskompresowanym TGA 64×64 BGRA
można odtworzyć wejście z katalogu repozytorium poleceniem

```sh
mkdir -p work/results/ab36
python3 -I - <<'PY'
from zipfile import ZipFile
with ZipFile("work/tecra/q3demo/pak0.pk3") as pak:
    a = pak.read("gfx/damage/blood_spurt.tga")[21:16402:4]
assert len(a) == 4096 and sum(x < 16 for x in a) == 2215
open("work/results/ab36/alpha.bin", "wb").write(a)
PY
```

`GLBENCH.EXE AB.TXT ur` w oknie 640×480, RGB565/Z16, `dither=0`, `cmdreuse=0`,
`zskip=0`, `alphacut=0`. Kolory syntetyczne. Odczyty obrazu i Z dla jednego
i 12 sprite’ów przed pomiarem. Następnie 30 identycznych klatek z 12 obróconymi
warstwami, Clear i SwapBuffers. Kolejność 2, 3, 3, 2.

| alphaclip | µs/klatkę | Średnia |
|---|---|---|
| 2 | 25 248 i 25 226 | 25,237 ms |
| 3 | 24 064 i 24 075 | 24,070 ms |

Czas klatki krótszy o 4,6% w tej scenie. Suma Z f539fdc5 w obu obrazach i obu
trybach. Zmiany RGB względem 2 dotyczą 109 pikseli z jednym rozbryzgiem i 435
z dwunastoma na 307 200, maksymalnie 9/255 na kanał. W prywatnym wariancie
kontrolnym po każdym podzielonym trójkącie dorysowaliśmy wszystkie pominięte
fragmenty jego pierwotnych nożyczek. Oba BMP identyczne bajtowo z trybem 3.
Wskazuje to na zaokrąglenia interpolacji przy zmianie nożyczek (docs/27).
Dane lokalne w `work/results/ab36/` (2c, 3c, 3cb, 2cb, full).

Test CPU `tools/tecra/tests/alphaband.c` sprawdza rozłączność i pokrycie
wszystkich próbek z niezerowym sąsiadem w filtrze dwuliniowym na losowych maskach.
Na 200 trójkątach zachował 623 723 takie piksele. Nie symuluje zaokrągleń karty.
Domyślnie pozostaje tryb 2.

## Quake III demo001, 1024×768, pełne efekty

Jeden przebieg trybu 3 z `com_blood=1`, `cg_gibs=1`, `r_dynamiclight=1`, `flip=1`
i `lazyfinish=0` dał 25,3 FPS wobec wcześniejszych 25,2 FPS w trybie 2.
Suma 1345 odstępów spadła z 53,30 do 53,18 s, a średni czas tych samych 68
najwolniejszych odstępów bazowych z 72,23 do 71,52 ms. Log potwierdza użycie
pasów dla 932 z 1404 sprawdzonych trójkątów (13 637 pasów). Tak mała różnica
w jednym porównaniu nie potwierdza powtarzalnego zysku. Logi lokalne
`work/results/fx36/list.LOG` i `work/results/ab36/q3/run.LOG`.
