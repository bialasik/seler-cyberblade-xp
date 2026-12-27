# Szybszy sterownik Windows 98 dla Trident CyberBlade XP (Toshiba Tecra 8200)

Kontekst dla Claude Code. Rozmowa po polsku. Dokumentacja polska w `docs-pl/`, angielska w `docs/`. Numery dokumentów są wspólne.

## Cel

Nowy sterownik grafiki dla Windows 98, szybszy w 2D i 3D niż oryginalny sterownik
Tridenta/Toshiby. Kod piszemy od zera; oryginał analizujemy tylko po to, żeby
zrozumieć sprzęt (interoperacyjność).

## Sprzęt docelowy

- Toshiba Tecra 8200, Trident CyberBlade XP: PCI `1023:9910`, rewizja 0x63,
  subsystem `1179:0001`.
- 16 MB zewnętrznej SDRAM, AGP 4x, chipset Intel 815EM.
- Desktopowe Blade XP/T16/T64 mają ten sam ID 0x9910 (X.org rozróżnia je po
  subsystemie, bicie 0 SR5D i CR1F/CRC1).
- Trident deklaruje podział T&L z CPU dla osobnego CyberBlade XP. Badane
  HAL-e 9910 nie wystawiają HW T&L. Zakres sprzętowy w rewizji 0x63
  pozostaje otwarty (docs/12 i docs/17).

## Zasady prawne (obowiązkowe)

- Dekompilacja wyłącznie w celu interoperacyjności (pr. autorskie art. 75 ust. 2
  pkt 3; ograniczenia z ust. 3).
- **Nie kopiujemy kodu Tridenta** do nowego sterownika, nawet przepisanego 1:1.
  Opisujemy rejestry i zachowanie własnymi słowami, potem implementujemy od zera.
- **Nie commitujemy** binariów Tridenta/Toshiby ani wyników dekompilacji.
  `vendor/` i `work/` są w `.gitignore`. Nie publikujemy ich nigdzie.
  Jedyny wyjątek (decyzja użytkownika z 22.12.2026) to oryginalny instalator Toshiby
  `vendor/t820vid8.exe` (SHA-256 niżej). Jest śledzony w repozytorium, a `scripts/package.sh`
  dołącza go bez zmian do paczki wydania obok `SETUP.EXE`. Rozpakowanych plików, pojedynczych
  binariów Tridenta, list komend i wyników dekompilacji to nie dotyczy.

## Bezpieczeństwo

- **Nie zmieniamy taktowania pamięci ani układu graficznego** (MCLK, zegar silnika,
  timingi SDRAM) w ramach tego projektu, także na próbę. Wydajność szukamy wyłącznie
  w sterowniku (decyzja z 13.12.2026).

- Pliki z pakietu sterownika to dane niezaufane: nie uruchamiać ich
  (`install.exe`, `*.exe` z pakietu), rozpakowywać do osobnego katalogu.
- Skrypty Pythona czytające te pliki uruchamiać z `python3 -I`, z katalogu
  repozytorium, podając ścieżki jako argumenty.

## Układ repozytorium

| Ścieżka | Zawartość |
| --- | --- |
| `docs-pl/01-dossier-cyberblade-xp.md` | wszystko o układzie ze źródeł publicznych |
| `docs-pl/02-plan-windows-98.md` | plan prac dla Windows 98 |
| `docs-pl/03-analiza-sterownika-win98.md` | wyniki analizy oryginalnego sterownika (główny dokument techniczny) |
| `docs-pl/04-budowanie-win98.md` | jak budować nowy HAL pod Win98: wymagania PE, narzędzia, test na Tecrze |
| `docs-pl/05-testy-na-tecrze.md` | stanowisko testowe: agent na Tecrze w sieci lokalnej, `tecractl.py` na Macu, tryby HAL-a, zawieszenia, pomiary |
| `docs-pl/06-tryb-new.md` | projekt trybu `new`: co zostaje w oryginale, jeden właściciel silnika, etapy N0–N3, testy i kryteria |
| `docs-pl/07-opengl.md` | OpenGL: własny ICD `tridgl.dll` na rdzeniu Mesy 7.8.2 z układem programowanym wprost, etapy G0–G6, cel Quake 3; budowanie, instalacja na Tecrze, wyniki G0 |
| `docs-pl/08-rejestry-3d.md` | rejestry silnika 3D z przemiatania stanów D3D (G1): wierzchołek, komenda trójkąta, Z, szablon, mieszanie, mgła, tekstury i gniazda mipmap, kombinery |
| `docs-pl/09-wydajnosc-opengl-16bpp.md` | G5 w 16 bpp, plan, profil tekstur i synchronizacji, wyniki na Tecrze |
| `docs-pl/10-przekazanie.md` | **zacząć tutaj**: stan stanowiska i Tecry, sposób pracy z użytkownikiem, wyniki, odrzucone próby, otwarte tematy |
| `docs-pl/42-opengl-32bpp.md` | OpenGL w 32 bpp: formaty, Clear Z24S8, tekstury najpierw w AGP, gdzie idzie czas, plastry Z (`zslice`), wpływ górnej krawędzi nożyczek na Z, opcje `z16` i `zslice`, wyniki |
| `gl/` | `tridgl.dll` (ICD OpenGL): `icd.c` (eksporty `Drv*`, formaty pikseli), `swctx.c` (kontekst Mesy, rysowanie programowe, tryb null), `surf.c` (bufory okna jako powierzchnie DirectDraw w pamięci karty, SwapBuffers przez Blt), `hw.c` (dostęp do układu przez blok HAL-a pod Win16Mutex), `hang.c` (układ, który stanął: rozpoznanie i reset, opcja `hangreset`, docs/07), `lcheck.h` (`make LISTCHECK=1`: wersja próbna, która sprawdza kolejność 2D i 3D w każdej liście; uruchomić po każdej zmianie w wysyłaniu list), `texstrip.h` (pasy pionowe dla obróconych tekstur, opcja `texstrip`, docs/41), `sqband.h` (pasy nożyczek dla świateł przy Z24S8, docs/42), `crt9x.c`, `glsl_stub.c`, `mesa-patches/`, `gen_matypes.py`; `make` w tym katalogu (źródła Mesy z `scripts/fetch-mesa.sh`) |
| `docs-pl/43-plan-glide.md` | natywne Glide (gry dla kart 3dfx): analiza, decyzje, etapy V0–V7, stan i wyniki testów |
| `docs-pl/46-plan-direct3d.md` | Direct3D: co ogranicza NFS3, 3DMark 2000, GTA III, Carmageddon 2 i Half-Life, gdzie sterownik traci czas, plan etapów 1–6, odrzucone próby |
| `docs-pl/47-unreal-tournament.md` | Unreal Tournament w Direct3D: kwadrat wokół celownika (`blendfix`), ramka 1 piksela przy krawędzi ekranu (`edgefix`), wolne intro przez blokowanie stron pamięci przy każdym `Blt` (`nopagelock`) |
| `docs-pl/48-plan-helicopter.md` | 3DMark 2000 Helicopter High: na co idzie czas układu, pomijanie pustych trójkątów (`dropempty`), odrzucone pomysły z pomiarami |
| `glide/` | `glide2x.dll`, `glide3x.dll` (`glide3.c`: układ wierzchołka, współrzędne przycinania, rozszerzenia Voodoo 3) i `glide.dll` (`glide1.c`: Glide 2.1.1 dla najstarszych gier): Glide wprost na układzie (część API z RetroGPU, MIT), warstwa układu to `gl/hw.c` bez zmian; `make` w tym katalogu; `tests/`: `run.sh` (testy zgodności na Tecrze ze wzorcami, źródła z `scripts/fetch-retrogpu.sh`; `--v3`, `--v3clip` i `--v1` puszczają te same sceny przez pozostałe biblioteki, `ct3.c` i `ct1.c`), `sdk.sh` i `sdkcmp.py` (programy testowe 3dfx przez Glide 2.x i 3.x, pary obrazów), `scan.c` (na Macu: jakie silniki znajdzie w plikach gry `apiscan.h`), `ofgl.sh` (Opposing Force Demo przez `3dfxgl.dll`), `rules.sh` (komu pokazuje się Glide), `deploy.sh` (nowe wersje do `SYSTEM\SELER`, skąd bierze je Windows przez `KnownDLLs`; kopia w katalogu gry nic nie zmienia), `game.sh` (dowolna gra z naszą biblioteką, kroki przez menu w `STEER`), `replay.sh` i `hangdec.py` (odtwarzanie i odczyt listy zapisanej przy zawieszeniu układu, `hang.c` i `replay.c`), `voodoo.py` (klatka gry zapisana opcją `trace=N` narysowana według wzorów Voodoo i porównana z naszym zrzutem), `keyinj.s` (VxD naciskający klawisze widoczne dla DirectInput); `dos/`: `GLIDE2X.OVL` dla gier DOS-owych (V7): te same pliki z warstwą dla DOS-u (`hw.c` układ bez Windows, `win.c` tryby VESA, `w32.c` Win32 na DPMI), `make fake` buduje wersję do emulatora, `run.sh` puszcza testy zgodności w DOS-ie na Tecrze, `prof.py` (z `make prof`) mierzy z Maca czas każdej funkcji Glide w trakcie gry |
| `hal/` | nowy `trid9910.dll`: pośrednik ładujący oryginał, tryby `orig`, `measure` i `new` (`newhal.c`, etapy N0–N1 z `docs/06`), `make` w tym katalogu; `dp2.c` (opcja `opaque`: polecenia Direct3D bez zbędnego mieszania, docs/44; opcja `alphazero`: bez całkiem przezroczystych pikseli, docs/46; opcja `texopaque`, domyślnie wyłączona: nieprzezroczyste tekstury bez mieszania, rozpoznaje je `texalpha.c`, docs/46; opcja `guard`: przycinanie trójkątów XYZRHW, na których układ staje, docs/45; opcje `blendfix` i `edgefix`: poprawki obrazu, docs/47), `texup.c` (opcja `texup`: tekstury dogrywane w trakcie gry bez zatrzymywania układu, docs/45; `make -j8 test` sprawdza na Macu wszystkie cztery i `kick`), `empty.c` (opcja `dropempty`: bez trójkątów, które nie zakrywają żadnego piksela, docs/48), `kick.c` (opcja `kick`: układ rusza w trakcie klatki, gdy gra na niego czeka; `maxq` w grach pokazujących klatki przez `Blt`, docs/46), `texblt.c` (opcja `texblt`: tekstury wgrywane przez `Blt` bez zatrzymywania układu, docs/46), `w16lock.h` (Win16Mutex), `tridicd.h` (blok `TridHalIcd`: interfejs HAL → ICD i protokół `owner`) |
| `cfg/` | `TRIDCFG.DLL`: zakładki we właściwościach ekranu (`docs/29` p. 6): „3D Driver” (`tridcfg.c`, pola wyboru dla `TRIDGL.INI` i `HAL.INI`) i „Glide” (`glidepg.c`, `GLIDE.INI`: kto widzi Glide, wybór dla gry, opcje), `tridcfg.reg`/`untridcfg.reg`; `make` w tym katalogu; `tests/uidrive.c`: `UIDRIVE.EXE` obsługuje okna Windows w próbach zakładki i instalatora (przyciski, strony, zrzuty); `cfghost.c`: `CFGHOST.EXE` otwiera zakładki z podanego pliku bez instalowania |
| `setup/` | `SETUP.EXE` paczki wydania i jej `README.TXT`: sterownik Toshiby, HAL, ICD, zakładki, Glide (`SYSTEM\SELER` i `KnownDLLs`); nadaje karcie nazwę „Seler Driver v0.2.0 for Cyberblade XP” z numerem wersji; `/u` odinstalowuje; `make VERSION=v0.2.0` w tym katalogu (bez `VERSION` nazwa jest bez numeru), paczkę składa `scripts/package.sh` |
| `tools/tecra/` | stanowisko testowe: `agent/` (`TAGENT.EXE` dla Win98, `make`), `bench/` (programy testowe `DDTEST.EXE`, `D3DBENCH.EXE`, `ENGTEST.EXE`, `FLIPTEST.EXE`, `GDISTRES.EXE`, `LISTTEST.EXE`, `CAPDUMP.EXE`, `GLBENCH.EXE`, `STATESWP.EXE`, `W16TEST.EXE`, `LOGWAIT.EXE`, `MKLINK.EXE`, `FPART.EXE` (fragment pliku), `PSLIST.EXE` (lista procesów, z nazwą programu kończy procesy o tej nazwie), `AGPINFO.EXE` (konfiguracja AGP), `PCIHDR.EXE` (zrzut konfiguracji PCI, tylko odczyt), `PCIW.EXE` (zapis bajtu konfiguracji PCI), `WCTEST.EXE` (zapis procesora do pamięci karty, write-combining), `MTRRRD.EXE` z `TRIDMSR.VXD` (odczyt MTRR, PAT i tablic stron przez własny dynamiczny VxD; tryby `wc` i `uc` zmieniają typ MTRR1, docs/33 D7), `VGAREGS.EXE` (zrzut SR/CR/GR i części MMIO, tylko odczyt), `BUS128.EXE` i `AGP128.EXE` (próby trybu 0x2126 bit 1, docs/33), `AGPCTL.EXE` (pola 0x236C a pobieranie listy), `LISTFB.EXE` (próba listy w pamięci karty), `ARBTEST.EXE` (CR1A–CR1C i CR62; według VBIOS-u CR1B–CR1D to timingi SDRAM, nie uruchamiać), `TRICOST.EXE` (koszt trójkąta a format wierzchołka), `PIPETEST.EXE` (piksele na takt w każdym stopniu silnika 3D) i `TEXCACHE.EXE` (pamięć podręczna tekstur, pasy pionowe, bufor Z przy pasach; docs/40, docs/41), `MARKTICK.EXE` (znacznik w zapisie co N sekund), `W2DTEST.EXE` (DirectDraw przy kontekście D3D w oknie jak w Tibii 7.6, z kontrolą obrazu), `T76GO.EXE` (Tibia 7.6 z serwerem YurOTS: start, adres serwera w pamięci klienta, logowanie, kursor, FPS, zrzuty), `SCLTEST.EXE` (koszt skalowania DirectDraw i jego części, docs/11), `FBDUMP.EXE` (kopia pamięci karty do pliku w trakcie gry, tylko odczyt), `GPUBUSY.EXE` (zajętość układu, zapełnienie kolejki i listy D3D czekające na układ, próbki co 1 ms), `ZCAPS.EXE` (bufory Z podawane grom przez DirectX), `OPPROBE.EXE` (kody operacji i bity flag silnika 2D, szukanie skalowania, docs/11), `TEXSCALE.EXE` (skalowanie teksturowanym trójkątem silnika 3D, zgodność z HEL i czas, docs/11), `GAMMATST.EXE` (rampa gammy, SR99, tablica DAC i flagi G; tryb `c` próbkuje je w trakcie działania programu, docs/09), `GLTEXCP.EXE` (podmiany tekstur w trakcie klatki przez OpenGL: złe trójkąty i zawieszenia układu, opcja `sync2d`, docs/07), `BLTTEX.EXE` (tekstury wgrywane przez `Blt` w trakcie klatki, z kontrolą obrazu i czasem klatki; opcja `l` odtwarza utracone powierzchnie, docs/46), `ALPHA0.EXE` (losowe klatki z mieszaniem przy opcji `alphazero` albo `texopaque` i bez niej, porównanie obrazu i bufora Z, docs/46), `BLTLAG.EXE` (opóźnienie obrazu w grze pokazującej klatki przez `Blt`, docs/46), `BLENDTST.EXE` (dokładność mieszania w układzie, docs/47), `EDGETST.EXE` (od jakiego ułamka piksela układ gubi krawędź, docs/47), `EMPTYTST.EXE` (czy trójkąty opuszczane przez `dropempty` naprawdę nic nie rysują i czy obraz z opcją jest ten sam, docs/48), `PAGELOCK.EXE` (koszt blokowania stron pamięci przez DirectDraw przy `Blt`; tryb `h` przełącza je na czas działania gry, docs/47), `TRIBENCH.EXE` (zapis trójkątów i palet do listy: procedura oryginału obok próbnej pętli `tri.c`, układ nic nie dostaje, docs/46), `EIPPROF.EXE` (co 1 ms zapisuje, w której funkcji jest procesor w działającym programie; zostaje przy nim do końca, docs/46), `GPUWD.EXE` (strażnik: resetuje układ, gdy lista stanie; każda próba grożąca zawieszeniem idzie pod nim, docs/05)), `tecractl.py` (sterowanie z Maca), `capdec.py` (dekoder zapisu list komend), `tristat.py` (trójkąty i słowa na znacznik w zapisie list), `flipflags.py` (flagi Flipa z zapisu zdarzeń), `g1map.py` (mapa stan D3D → rejestry z przemiatania), `fakeagent.py` (atrapa do testów), `tridev.h` i `tridcap.h` (liczniki, pierścień zdarzeń i zapis list HAL-a) |
| `tools/tecra/desk.py`, `tools/tecra/desk/` | ekran Tecry na żywo (`docs/05`): `DESK.EXE` uruchamiany na chwilę wypisuje okna z treścią, robi zrzut, klika i pisze, a oglądany program działa dalej. Instalatory i gry prowadzić nim, odpowiadając na komunikaty, bez zabijania programu i zaczynania od nowa |
| `tools/tecra/dos.py`, `tools/tecra/dos/` | Tecra w trybie MS-DOS (`docs/05`): `enter` przechodzi z Windows bez restartu, `quit` wraca. `DAGENT.COM` zostaje w pamięci pod grą i odpowiada w sieci, `dos.py` uruchamia programy, naciska klawisze, rusza myszą (`DMOUSE.COM`), robi zrzuty, także w trybach VESA, i przesyła pliki. `emu.py` daje to samo w QEMU na Macu, bez układu CyberBlade XP. Licznika TCO nie używać do resetu: Tecra nie startuje potem bez odcięcia zasilania |
| `tools/tecra/dosswitch.py` | przejście na pełnoekranowy DOS i z powrotem w trakcie Direct3D: `BLTTEX.EXE` rysuje i sprawdza obraz, a `FSDOS.COM` (`tools/tecra/dos/fsdos.s`) zajmuje ekran; `-m orig` porównuje z oryginałem (docs/46 p. 3k) |
| `tools/tecra/nfs3/` | Direct3D w Need for Speed III i 3DMark 2000 (docs/33 D9, docs/44): `nfsrun.py` (gra od startu do zamknięcia z opcjami HAL-a, czas klatki), `mark2000.py` (domyślny zestaw 3DMark 2000), `d3dprof.py` (podział czasu klatki w działającej grze), `texalpha.py` (ile tekstur jest naprawdę nieprzezroczystych, dane z `nfsrun.py -t`), `dp2cost.py` (koszt opcji HAL-a na wywołanie `DrawPrimitives2`), `eipmap.py` (profil procesora w grze z podziałem na funkcje oryginału i naszego HAL-a, przez `EIPPROF.EXE`), `mktri.py` i `tribench.py` (rysowania z zapisu list dla `TRIBENCH.EXE`), `mkframe.py`, `frame.c` i `drawseq.py` (klatka z zapisu list w wariantach dla `FRAMEBENCH.EXE`); `carmarun.py` (Carmageddon 2 Demo z pomiarem klatki), `m2kgames.py` (same testy gier 3DMarka 2000), `m2kframe.py` i `framerun.py` (klatka z prawdziwymi teksturami w wariantach, czas układu i porównanie obrazów, docs/46) |
| `tools/tecra/gta3/` | GTA III (docs/45): `gtarun.py` (gra od startu przez intro pod `D3DHANG.EXE`, obserwatorem postojów układu, tylko odczyt; `-g` pomija intro i idzie do miasta, bez tego to zawsze film; `-c` zapisuje klatkę), `gtaframe.py` (na co idzie czas układu w zapisanej klatce, docs/46), `hanglist.py` (rozbiór list zapisanych w czasie postoju) |
| `tools/tecra/tibia/` | `t76run.sh` (Tibia 7.6: `start`, `menu`, `measure`, `stop`, `stopserver` przez `T76GO.EXE`, kroki przed pomiarem w `T76PRE`, wyniki w `work/results/t76/`), `t76stats.py` (liczniki HAL-a z pomiaru) |
| `tools/tecra/q2/` | `q2run.sh` (Quake 2 Demo 3.14 timedemo w `C:\Q2DEMO`, wyjście przez `LOGWAIT.EXE`) |
| `tools/tecra/hl/` | `hlrun.sh` (Half-Life: Uplink timedemo w `C:\HLDEMO`, OpenGL z `hlgl.reg`) |
| `tools/tecra/of/` | `ofrun.sh` (Opposing Force Demo, `timedemo blast` w `C:\OFDEMO`, start przez `LOGWAIT -click Console`) |
| `tools/tecra/ss/` | `ssrun.sh` (Serious Sam: The First Encounter Demo, 80–150 s intro i dem odtwarzanych automatycznie w menu, wynik z logu ICD; przed i po pomiarze zamyka `DEMO32.EXE`, reklamę dema, która zostaje w tle i spowalnia następny przebieg o połowę); `ssmenu.sh` (gra od razu w menu głównym, przestoje układu i czasy klatek z logu ICD, wpisy `TRIDGL.INI` z wiersza poleceń, docs/09) |
| `tools/tecra/glx/` | `glxrun.sh` (GLExcess 1.2v w `C:\GLEXCESS`: tryb benchmarku XSMark z linii poleceń, 12 scen, wynik XSMarks i fps scen z `RESULTS.HTM`) |
| `tools/tecra/rtcw/` | `rtcwrun.sh` (Return to Castle Wolfenstein SP Demo: `-rec` nagrywa własne demo klawiszami F11/F12, timedemo; odtwarzanie dema w wersji demo na razie kończy grę przy ładowaniu) |
| `tools/tecra/q3/` | skrypty pomiarów: `q3run.sh` (Quake 3 timedemo), `glrun.sh`, `glini.sh` (TRIDGL.INI), `glbz.sh` i `gldl.sh` (obrazy GLBENCH), `bmpdiff.py` |
| `tools/pe9x.py` | krok po linkowaniu (sekcje SHARED) i kontrola zgodności DLL z Win98 |
| `tools/szdd.py` | rozpakowuje pliki SZDD (`*._`) z pakietu |
| `tools/pe2le.py` | zamienia DLL albo EXE z MinGW na moduł LE dla DOS/4GW (`glide/dos`) |
| `tools/mkvxd.py` | składa dynamiczny VxD (format LE, jeden obiekt) z płaskiego kodu, np. `tools/tecra/bench/tridmsr.s` |
| `tools/le2flat.py` | spłaszcza VxD (format LE) z relokacjami do importu w Ghidrze |
| `tools/regmap.py` | mapa: offset rejestru cieniowego w kontekście D3D → rejestr MMIO |
| `tools/ghidra/*.java` | skrypty headless Ghidry: eksport dekompilacji, listingu, dotworzenie funkcji; `VxdSetup.java` przygotowuje spłaszczony VxD (usługi INT 20h, funkcje z DDB) |
| `scripts/setup-ghidra.sh` | pobiera Ghidrę 12.1.3 (wymaga Javy 21) |
| `scripts/unpack.sh` | rozpakowuje `vendor/t820vid8.exe` do `work/` |
| `scripts/fetch-mesa.sh` | pobiera i sprawdza źródła Mesy 7.8.2 (MIT) do `work/ext/` |
| `scripts/analyze.sh` | import do Ghidry i eksport do `work/out/` (`.dll`, `.drv` i cztery VxD) |
| `scripts/analyze-6077.sh` | to samo dla sterownika 6.50.6077 z `work/tecra/bak6077/` (HAL, `.drv`, ICD `TRIDICDF.DLL`, VxD) do `work/out6077/` |
| `vendor/` (ignorowany poza instalatorem) | oryginalny `t820vid8.exe` (SHA-256 `5fccacbe3d2da8c791a7b5d9e9ce612e5451a244a9566b8855eefd75b56bda3c`), śledzony i dołączany bez zmian do paczki wydania |
| `work/` (ignorowany) | rozpakowane pliki, projekt Ghidry, dekompilacja |

Dokumenty w `docs/` to eksport Claude Doc
https://claude.ai/artifact/9HTtLy8LqW6GXxgAPvApuv (stan z 2026-12-12).
Od teraz źródłem prawdy są pliki w `docs/`.

## Oryginalny sterownik Win98 w skrócie

Szczegóły i tabele: `docs-pl/03-analiza-sterownika-win98.md`.

- Pakiet `t820vid8.exe`, sterownik 6.50.6046-003.22 z 30.01.2001, INF `TRID22.INF`.
  **Brak OpenGL ICD** dla Win98.
- Na Tecrze był wcześniej nowszy, ogólny sterownik Tridenta 6.50.6077-020 (15.11.2001,
  `TriddtICD.inf` dla `SUBSYS_99101023`, pliki 4.12.01.2319) z OpenGL ICD `TRIDICDF.DLL`;
  jego HAL, `.drv` i mini-VDD różnią się od analizowanych (G pod DGROUP:0x67F6 zamiast
  0x652A). 12.12.2026 zastąpiony sterownikiem Toshiby 6.50.6046 (tym z analizy).
  Kopia 6077: `C:\TRIDTEST\BAK6077` na Tecrze i `work/tecra/bak6077/`.
- `trid9910.drv` (NE 16-bit): ministerownik GDI na silniku DIB. G to jego
  DGROUP:0x652A (0x127 B); G+0x02 = API VDD, G+0x88 = bajt „silnik zajęty”
  (piszą `.drv` i HAL), G+0x10D = początek obszaru AGP (wypełnia HAL).
  2D domyślnie przez MMIO bez czekania; lista komend 2D tylko z `2DAGPCmdListOn`.
  Gdy istnieje obiekt DirectDraw (`DDCREATEDRIVEROBJECT` → 1008:DABA), każda
  operacja GDI czeka na koniec listy (0x2370) i bezczynność układu
  (0x2800 & 0xC1FF77FF = 0x80AA02FF); `DestroyDriver` (1008:DB62) to cofa.
- `trid9910.dll` (PE, image base 0xB00B0000): HAL DirectDraw/Direct3D (DX7, bez T&L).
  Jedyny eksport `DriverInit(dwContext)`: dostaje wskaźnik 16:16 na wspólną
  strukturę danych sterownika (G): G+0x4C MMIO, G+0x20 framebuffer, G+0x72 dane DD,
  G+0x16/0x7A urządzenia.
- `tvdd9910.vxd` (mini-VDD): `.drv` woła go przez VDD (EAX=0x83, podfunkcja w ECX;
  trafia do `REGISTER_DISPLAY_DRIVER`) i przekazuje adresy słów flag G, MMIO,
  framebuffera; G+0x88 idzie do VDD jako `Set_Sleep_Flag_Addr` (blokuje przełączanie
  ekranu). G+0x56 bit 10 = VDD dał DOS-owi pamięć VGA (Lock w HAL-u zwraca wtedy
  błąd). IOCTL 0x8002 = 5 dwordów {MB żądane, zmniejszono, MB przydzielone, adres
  liniowy, adres AGP}, VxD sam zmniejsza przydział. `vgartd.vxd` (GART Tridenta).
- Listy komend: bus master od 0x2300 (0x234C długość, 0x2350 adres, 0x2368 start,
  0x2370 stan). Pakiet zapisu rejestru: `0x7F88_iiiM` + wartość,
  `iii = (reg-0x2000)/4`, `M` = maska bajtów. NOP `0xFF800000`.
- Trzy ścieżki rysowania: A = MMIO (port wierzchołka 0x2820–0x2864),
  B = lista komend z wierzchołkami kopiowanymi przez CPU (domyślna),
  C = lista komend z pobieraniem wierzchołków przez układ (pakiety 0x7FD0–0x7FD5,
  domyślnie wyłączona: `tConfig\VertexBufEnable`).
- Uwaga, poprawione błędy wcześniejszych notatek: 12 słów na trójkąt tylko w
  trybach wypełnienia punkty/siatka; culling na CPU tylko w ścieżkach A/B
  (w C robi go układ: 0x2C04 bit 27, bit 16 komendy).
- Główne straty wydajności (z kodu, niezmierzone): każdy Lock opróżnia cały
  potok; Clear i Blt też; pobieranie wierzchołków przez układ wyłączone;
  czekanie aktywnym odpytywaniem MMIO.

## Następne kroki

Aktualny stan i otwarte tematy w skrócie: `docs-pl/10-przekazanie.md`.

1. Rejestry tekstur/kombinerów 0x2D00–0x2DD8 i format wierzchołka opisane czarną skrzynką
   w etapie G1 (`docs/08`); zostaje układ składowych ścieżki C (kontekst +0x4E8, tablica
   +0x41C…+0x420).
2. Przełączanie bufora ekranu bez D3D opisane i zrobione (`docs/06`: 0x216C = początek
   obrazu, 0x2120 bit 2 = zmiana przyjęta, CR51 bit 2 = NOVSYNC, ok. 94 µs); zostaje ukryty
   0x2F10 (Flip z kontekstem D3D). Z VxD zostaje `vgartd.vxd` (apertura, GART).
3. Stanowisko testowe wg `docs-pl/05-testy-na-tecrze.md` (Tecra w sieci lokalnej) działa:
   agent, `tecractl.py`, pośrednik z trybami `orig`/`measure` (liczniki callbacków
   `stats`, zdarzenia `watch` + `calls`), `DDTEST.EXE` i `D3DBENCH.EXE` z pierwszymi
   wynikami (`docs/05`, punkty 8–10 tabeli strat w `docs/03`). Wyjaśnione: synchroniczna
   praca w oknie (Clear i EndScene czekają, gdy cel rysowania nie ma rozmiaru ekranu);
   `VertexBufEnable`=1 jest wolniejsze i zawiesza układ (zostaje wyłączone). Diagnoza 3D
   (13.12.2026, `docs/05`): w pełnym ekranie oryginał jest blisko granic układu; zmiana
   tekstury 1,7–2,2 µs, Lock przy D3D 0,2–0,8 ms na klatkę (wcześniejsze 16 µs i 15 ms były
   błędem testu: tekstura 256×256 bez mipmap na trójkątach 10×10), pakiet listy 23 ns na słowo.
4. Tryb `new` według `docs-pl/06-tryb-new.md`: hybryda, w której oryginał zostaje
   przy `DriverInit`, stertach i powierzchniach, a callbacki silnika przechodzą do
   naszego kodu etapami: N0 szkielet, N1 2D przez MMIO bez D3D (Blt, Lock, Flip,
   statusy), N2 własny pierścień list, N3 własny Direct3D. Oryginalne `.drv` i VxD
   zostają bez zmian. N0 zrobione i sprawdzone na Tecrze; `ENGTEST` odpowiedział na
   pytania N1 (0x2800 bit 31 = silnik 2D bezczynny, kierunek kopii automatyczny, blity
   1×1 zbędne bez D3D, 0x2120 bit 2 = zmiana początku obrazu przyjęta). N1a (Blt, Lock,
   GetBltStatus; oryginał poza D3D na MMIO bitem 18 G+0x56) zrobione: Lock 1,9 µs zamiast
   17 µs, praca CPU chowa się za blitem, D3D bez zmian. N1b (Flip, GetFlipStatus, NOVSYNC
   przez CR51 bit 2, `FLIPTEST`) zrobione: klatka 2D bez vsync 1709 µs zamiast 2210 µs, Flip
   ograniczony przez układ jak w oryginale; poprawiony błąd N1a (Blt do bufora jeszcze na
   ekranie przy Flipie oryginału). Blt z kluczem źródła i celu zrobiony (klatka ze
   sprite'ami z kluczem 1665 µs zamiast 2096 µs), zakres N1 zamknięty. Kolejka zapisów
   w pamięci karty (0x2F00–0x2F08, 0x2C04 bit 22; to obszar 256 KB `.drv`) włączona dla
   naszego Blt: wywołanie 1,1 µs zamiast 8–9 µs, klatka 2D z 1 ms CPU 1663 µs zamiast
   3327 µs w oryginale. Pętla stabilności z GDI (`GDISTRES`, 4 min) bez błędów. Eksperyment E1
   (D3D w oknie bez opróżniania, `[new] e1=1`): `vb` w oknie 6,7 ms zamiast 9,7 ms, obraz bez
   zmian; zostaje test przełączania na DOS. Diagnoza 3D (`docs/06`): własny `DrawPrimitives2`
   (N2, N3) da w pełnym ekranie najwyżej kilka procent; duże różnice zostały w oknie (E1) i w
   OpenGL (w pakiecie Toshiby tylko programowy).
5. OpenGL według `docs-pl/07-opengl.md` (cel: Quake 3, solidność i wydajność jak w kartach klasy
   TNT2): własny ICD `tridgl.dll` na rdzeniu Mesy 7.8.2 (MIT, bez GLSL), układ programowany
   wprost, etapy G0–G6. G0 (13.12.2026): ICD ładuje się w Windows 98 (escape 0x1101 `.drv`,
   wpis `OpenGLdrivers` "trid9910"), rysuje programowo; koszt rdzenia z SSE 0,28 µs na trójkąt
   w scenie jak Quake 3 (układ ok. 1,2 µs), więc rdzeń nie będzie wąskim gardłem. SSE wymagało
   łatki (Win98 SE nie obsługuje niezamaskowanych wyjątków SIMD). Quake 3 Arena Demo 1.11
   (`C:\Q3ADEMO`) działa przez nasz ICD: zrzuty poprawne, `timedemo demo001` w trybie null
   77,7 fps (granica CPU); wymagało krótkiej listy rozszerzeń (gra obcina napis do 1024
   znaków). G0 zamknięte. G1 (13.12.2026): przemiatanie stanów D3D (`STATESWP`, `g1map.py`)
   dało kodowanie wszystkich stanów Quake 3 (`docs/08`), w tym 13 formatów tekstur z DXT, gniazda
   mipmap i kombinery dwóch jednostek; otwarte punkty sprawdzi G4 obrazami. G2: pomiar pokazał,
   że GDI i wszystkie callbacki silnika działają pod Win16Mutex (`hal/w16lock.h`, kolumna W16
   w `stats`), więc ICD bierze tę samą blokadę (107 ns) na czas dostępu do układu (`docs/07`).
   Interfejs HAL → ICD zrobiony i sprawdzony na Tecrze: blok `TridHalIcd` (`hal/tridicd.h`) z
   adresami, stanem silnika i wolnymi buforami list oryginału (na Tecrze 4 × 3 MB, wolne 2),
   protokół `owner` (HAL czeka na listy ICD na wejściu callbacków, ICD przejmuje silnik w 4–5 µs,
   potem para enter/leave 126 ns). G3: bufory okna to powierzchnie DirectDraw w pamięci karty
   (`gl/surf.c`), Mesa rysuje do nich programowo, SwapBuffers to Blt układu; obraz zgodny z G0
   (`GLBENCH`, Quake 3), odczyt procesorem z pamięci karty ok. 0,8 µs na piksel. G4
   (13.12.2026): trójkąty, Z, mieszanie, test alfa i dwie jednostki tekstur rysuje układ z list
   ICD (`gl/hwtri.c`, tekstury jako powierzchnie DirectDraw w `gl/hwtex.c`), reszta przez swrast;
   Quake 3 `demo001` 32,1 fps w oknie 640×480 (granica CPU 77,7), obraz zgodny z G0. Naprawione
   znikanie buforów list przy ponownym `DriverInit` (przyczyna: nasz bit 18 G+0x56; HAL gasi go
   przed `DriverInit` i zachowuje przydział AGP z IOCTL 0x8002 na całą sesję). G5, część 1:
   profil czasu w ICD; Clear i kopia na ekran silnikiem 2D wprost w liście ICD (bez Blt HAL-a,
   który czekał na układ), listy po 32 KB, jeden nowy wierzchołek dla trójkątów dzielących krawędź: Quake 3 38,3 fps
   w oknie, 39,6 w pełnym ekranie (było 32,1);
   wtedy ok. 26 ms na klatkę w 640×480. G5, część 2 (13.12.2026): priorytet to
   wydajność w 16 bpp i spadki płynności przy efektach. Rosnące listy (`lazy=1`,
   `listkb=4`, domyślne) dają w oknie 43,2–43,3 fps. Największe skoki czasu klatki
   w demo001 znikają przy pominięciu mieszania z celem innym niż ONE (znika też HUD,
   wyłącznie eksperyment, przełącznika skip nie ma w ICD). Pomiar z `frametimes=1`
   i `log=1`, porównanie `python3 -I tools/tecra/frametimes.py --last 1345 LOG1 LOG2`.
   Poprawione testy Z w GLBENCH p. Próby z odroczeniem SwapBuffers, przełączaniem
   buforów i skracaniem bloków tekstur wycofane. Przy `dither=0`
   nowy ICD z `alphazero=1` daje 43,9 fps zamiast 43,2 i 19 zamiast 30 odstępów ≥40 ms.
   Optymalizacja blokowana przy sprzętowym ditheringu (różnice w GLBENCH 116/117).
   Na Tecrze przywrócone pliki sprzed prób. Wyniki w docs/07, logi w work/results/g5/diag/.
   G5, część 3 w `docs-pl/09-wydajnosc-opengl-16bpp.md`, logi w `work/results/g5/cover/`.
   Profil `log=1`, `coverage=1`, analiza przez `tools/tecra/glcoverage.py`. W odstępach
   937–942 obiekt 1233 (64×64, SRC_ALPHA, ONE_MINUS_SRC_ALPHA) pokrywa średnio 10,35
   ekranów na klatkę. Jeden glFinish na klatkę. Większy pitch i selektywne update bez zysku.
   Stałe rozmiary kopii wierzchołków i oznaczanie tekstur przy emisji stanu zostają
   (320×240 59,9 → 61,7 fps, 640×480 44,0 → 44,1). Na Tecrze przywrócono pliki sprzed testów.
   G5, część 4 (`docs/09`, logi w `work/results/g5/corners/`): `coverage=2` mierzy
   przezroczyste narożniki bez zmiany obrazu. Przycinanie nieopłacalne dla badanej
   grupy. Pełny Clear wysyłany wcześniej do bezczynnego układu (`earlyclear=1`,
   domyślnie) daje 44,6–44,7 fps wobec 44,0–44,1 w oknie 640×480×16 z `dither=0`.
   Na Tecrze po testach przywrócono DLL oraz INI sprzed prób.
   Dalej (`docs/09`): próg list 1 KB i emisja stanu przy pierwszym trójkącie (pełny ekran 47,8 fps,
   okno 45,0); dithering domyślnie wyłączony (`dither=0`), więc `alphazero` działa w Quake 3;
   naprawione śledzenie tekstur w układzie (numer listy zamiast licznika bezczynności); próby
   `cacheattrs` i `kickdraw` bez zysku, w `git stash`.
   Obcinanie trójkątów świateł dynamicznych do kwadratu tekstury (`sqclip=1`, domyślnie):
   640×480 pełny ekran 48,0 → 49,0 fps, 1024×768 22,7 → 23,4 fps; w 1024×768 granicą jest
   wypełnianie (światła dynamiczne, dym).
   Funkcje znane z ICD Tridenta 6077 przeniesione z swrast do układu (`docs/07`, `GLBENCH x`,
   `tools/tecra/q3/glfx.sh`): nożyczki (0x2C80/0x2C84), maska koloru (0x2C94, bity ARGB 8888),
   mgła na wierzchołek i kolor zwierciadlany, szablon 24+8, Clear Z24/szablonu czworokątem 3D;
   linie i punkty jako czworokąty w liście (20 000 linii 28 ms zamiast 314 ms). Quake 3 bez zmian.
   Dalej przez układ: `GL_COMBINE` (bez DOT3 i interpolacji kolorem), `GL_CLAMP_TO_BORDER`
   i tekstury z paletą (łatka Mesy 0002), licznik rysowania programowego w logu przy `log=1`
   (`GLBENCH c`, `glfx.sh NAZWA "ini" c`).
   Opcja `lazyfinish=1` (domyślnie 0, `docs/07`, `docs/09`): `glFlush`, `glFinish` i kopia na
   ekran bez czekania na układ, zaległą listę po SwapBuffers uruchamia wątek; Quake 3 640×480
   pełny ekran 48,9 → 57,0 fps, okno 46,2 → 54,0, 1024×768 23,4 → 23,6 (granica wypełniania).
   Opcja `flip=1` (domyślnie 0): w pełnym ekranie zmiana początku obrazu zamiast kopii; z
   `lazyfinish=1` Quake 3 1024×768 23,6 → 27,3 fps (kopia kosztowała układ ok. 5,6 ms na klatkę).
6. Toolchain wybrany: MinGW-w64 i686 dla 32-bitowego HAL-a (jak vmhal9x) i ICD (CRT
   `msvcrt-os`, bez `dllcrt2.o`), Open Watcom dopiero dla `.drv`/VxD. Nagłówki DDI (`ddrawi.h`, `d3dhal.h`) z Wine albo mingw-w64
   (sprawdzić licencję przy dołączaniu).

## Konwencje

- Adresy funkcji jak w Ghidrze (`FUN_b00xxxxx`), rejestry jako offsety od BAR1 (MMIO).
- Pewność wniosków zaznaczać w dokumentacji (pewne / prawdopodobne / do sprawdzenia
  na sprzęcie).
