# Testy na Tecrze

Plan stanowiska testowego: prawdziwa Tecra 8200 w sieci lokalnej, bez debuggera szeregowego. Dotyczy etapu, w którym zmieniamy tylko HAL (`trid9910.dll`), a oryginalne `.drv` i VxD zostają.

## Cel

Jedna iteracja ma trwać około 2 minut i nie wymagać rąk. Mac buduje DLL, wysyła go na Tecrę, Tecra się restartuje, sama uruchamia testy i odsyła wyniki. Człowiek dotyka laptopa tylko wtedy, gdy system się zawiesi: wyłącza i włącza zasilanie, a resztę robią skrypty.

Szacunek czasu (do zmierzenia): budowanie kilka sekund, przesłanie poniżej sekundy, restart Windows 98 około 45–60 s, test kontrolny około 30 s.

## Elementy

| Element | Gdzie | Rola |
| --- | --- | --- |
| `tecractl.py` | Mac, `tools/tecra/` | Python, tylko biblioteka standardowa. Każde wywołanie otwiera port TCP, czeka na agenta i wykonuje polecenie; `putdir` wysyła cały katalog jednym połączeniem, `watch` odbiera puls i zdarzenia po UDP i zapisuje je do `work/results/`, a `calls` podsumowuje taki zapis osobno dla każdego znacznika testu. Protokół opisuje nagłówek skryptu |
| `TAGENT.EXE` | Tecra, `C:\TRIDTEST\`, źródła w `tools/tecra/agent/` | C, MinGW, Win32 i Winsock 1.1, bez CRT. Startuje z systemem, łączy się z Makiem i wykonuje zadania: wyślij plik, pobierz plik, uruchom program z limitem czasu, ustaw tryb HAL-a, podmień plik przy starcie, restart. Tworzy pamięć współdzieloną z licznikami i pierścieniem zdarzeń (`tools/tecra/tridev.h`); `STATS` oddaje liczniki pośrednika, `HALEVENTS` włącza zdarzenia z każdego callbacku |
| `desk.py`, `DESK.EXE` | Mac, `tools/tecra/`, i Tecra, źródła w `tools/tecra/desk/` | podgląd i obsługa ekranu na żywo: otwarte okna z treścią, zrzut, kliknięcia i klawisze; oglądany program działa dalej (niżej) |
| `fakeagent.py` | Mac, `tools/tecra/` | atrapa agenta w Pythonie do sprawdzania `tecractl.py` bez laptopa |
| HAL | `hal/` | przy pierwszym `DriverInit` wybiera tryb z `C:\TRIDTEST\HAL.INI`; w trybie `measure` liczy czas callbacków oryginału w pamięci współdzielonej, którą czyta agent |
| `DDTEST.EXE` | Tecra, źródła w `tools/tecra/bench/` | prosty test DirectDraw w oknie: wypełnianie, kopia, Lock, `GetBltStatus`, blit z pracą CPU w tle, blit do jednej powierzchni z Lock drugiej, kopia z kluczem koloru i sprawdzenie poprawności odczytem (wypełnienie, kopia, klucz źródła, klucz celu), na powierzchniach 256×256 w pamięci karty; czasy z `QueryPerformanceCounter` do pliku, znaczniki w pierścieniu |
| `D3DBENCH.EXE` | Tecra, źródła w `tools/tecra/bench/` | test Direct3D 7: 19 scen (Clear, wypełnianie, trójkąty z pamięci aplikacji, indeksowane, z bufora wierzchołków, paski, małe i duże trójkąty, Lock tekstury, Lock tylnego bufora, zmiany tekstur, tekstury małe i z mipmapami; lista w sekcji „Diagnoza 3D”), pełny ekran 640×480×16 z Flip albo okno; czasy do pliku, znacznik przed każdym testem, opcjonalnie zrzuty klatek do BMP, a w oknie też porównanie okna na ekranie z buforem rysowania po każdym teście. Opcje opisuje nagłówek `d3dbench.c`. Nagłówki `ddraw.h` i `d3d.h` są w mingw-w64 |
| `ENGTEST.EXE` | Tecra, źródła w `tools/tecra/bench/` | eksperymenty z silnikiem 2D przez MMIO (pytania etapu N1 z `docs/06`): odczyt rejestrów, przebieg bitów stanu w trakcie wypełnienia, kopia z nakładaniem, blity bez dodatkowych 1×1, druga operacja po bicie 31, zapis 0x216C, NOVSYNC przez CR51 bit 2 (test h), kolejka zapisów w pamięci karty (test q). Adresy MMIO i framebuffera bierze z pamięci współdzielonej pośrednika (tryb `measure` albo `new`). Każdy test idzie pod blokadą powierzchni ekranu (Win16Mutex), żeby GDI nie programowało silnika w tym samym czasie |
| `FLIPTEST.EXE` | Tecra, źródła w `tools/tecra/bench/` | pełny ekran 640×480×16 z jednym tylnym buforem: Flip z vsync i bez, klatka 2D (wypełnienie i 50 sprite'ów) z vsync i bez, Flip z Lock, `GetFlipStatus`, poprawność obrazu po Flipie, klatka 2D ze sprite'ami z kluczem źródła (test 8), klatka 2D z 1 ms pracy CPU przed Flipem (test 9); trzeci argument wybiera testy |
| `LISTTEST.EXE` | Tecra, źródła w `tools/tecra/bench/` | koszt pakietów listy komend: pożycza wolny bufor AGP z pierścienia oryginału (tylko przy pustym pierścieniu i znanej wersji HAL-a), wpisuje własną listę (NOP-y, zapisy rejestrów, serie) i uruchamia ją jak oryginał; czas od startu do końca transferu i bezczynności. Działa pod blokadą powierzchni ekranu, zawartość bufora przywraca |
| `W16TEST.EXE` | Tecra | funkcje Win16Mutex z kernel32 (numery 93, 96–98, `hal/w16lock.h`): wynik `_ConfirmWin16Lock` bez blokady, po wejściu, rekurencyjnie, przy Lock powierzchni głównej; koszt pary wejście i wyjście |
| `STATESWP.EXE`, `g1map.py` | Tecra i Mac | przemiatanie stanów D3D7 do opisu silnika 3D (`docs/08`): na każdy stan znacznik, ustawienie, trójkąt, powrót, trójkąt; `g1map.py` zestawia z zapisu list (`CAPDUMP`) zmiany rejestrów przed pierwszym i drugim trójkątem |
| `CAPDUMP.EXE`, `capdec.py` | Tecra i Mac | zapis list komend oryginału: pośrednik z `[hal] capture=KB` (`tecractl.py hal-new --capture KB`) po każdym callbacku kopiuje słowa, które oryginał dopisał do pierścienia, do pamięci współdzielonej (`tools/tecra/tridcap.h`, do KB na znacznik testu); `CAPDUMP` zapisuje ją do pliku, `capdec.py` na Macu rozkłada na pakiety (podsumowanie na test, zapisy rejestrów, zrzut pakietów). Kopiowanie z pamięci AGP spowalnia testy, więc czasy bierze się z przebiegu, w którym limit jest już wyczerpany |
| `GDISTRES.EXE` | Tecra, źródła w `tools/tecra/bench/` | GDI równolegle z innym programem testowym: uruchamia go jako proces potomny i w tym czasie rysuje we własnym oknie na wierzchu (wypełnienia, kopie, tekst, piksele), sprawdzając wynik odczytem. Próbki z miejsc zasłoniętych pomija, bo `GetPixel` w Win98 zwraca tam piksel okna zasłaniającego, a nie błąd |

Agent łączy się z Makiem, a nie odwrotnie. Na Tecrze nie trzeba nic otwierać, po restarcie agent sam wraca, a decyzje podejmuje Mac.

Nie korzystamy z udziałów sieciowych. Windows 98 zna tylko SMB1, a wbudowane udostępnianie plików w macOS już go nie obsługuje (prawdopodobne). Samba z Homebrew dałaby się tak skonfigurować, ale to dodatkowa usługa, a agent i tak przesyła pliki. Do ręcznego kopiowania wystarczy agent.

### Ekran Tecry na żywo: `desk.py`

Do instalatorów, gier i wszystkiego, co może wyświetlić komunikat. Jedno wywołanie trwa ok. sekundy: wykonuje
podane kroki, wypisuje okna z napisami i przyciskami i zapisuje zrzut do `work/results/desk/`, także z gry na
pełnym ekranie. Program na Tecrze działa dalej, więc na pytanie można odpowiedzieć następnym wywołaniem, zamiast
zgadywać kroki z góry i zaczynać od nowa.

```
python3 -I tools/tecra/desk.py                                    # co teraz widać
python3 -I tools/tecra/desk.py 'start=C:\GRA|SETUP.EXE' wait=20   # wraca, gdy coś się pojawi
python3 -I tools/tecra/desk.py 'click=Next >' wait=30             # przycisk po napisie
python3 -I tools/tecra/desk.py only=GRA.EXE key=13 still=20,3     # klawisz tylko do tej gry
```

- **`wait=S`** kończy się, gdy zmieni się lista okien, ich treść albo tryb ekranu, najpóźniej po S sekundach.
- **`only=PROGRAM.EXE`** przepuszcza mysz i klawisze tylko wtedy, gdy ten program jest na wierzchu. Bez tego
  klawisze przeznaczone dla gry, która się nie uruchomiła, trafiają na pulpit.
- **Menu gier** nie są oknami Windows, więc klika się w nich w punkt (`at=X,Y`), za każdym razem po obejrzeniu
  zrzutu. Czas wczytywania się zmienia i seria kliknięć na ślepo potrafi trafić w „Exit”.
- Klawisze idą przez VxD (`KEYINJ.VXD`), więc widzą je też gry z DirectInput. Bufor pokazany w grze na pełnym
  ekranie zna tylko tryb `new`. W pozostałych trybach zrzut robi GDI i może pokazać inny bufor, a `still` nie działa.
- **Gry Direct3D z Flipem:** zrzut zawsze czyta pierwszy bufor, bo adres pokazywanego trafia do ukrytego 0x2F10. Gdy układ właśnie w nim
  rysuje, na zrzucie jest niedokończona klatka, choć na ekranie jej nie ma (26.12.2026, Carmageddon 2: 1 z 6 zrzutów).
- Reszta kroków jest opisana na początku `tools/tecra/desk/desk.c`.

### Tryb MS-DOS: `dos.py`

To samo dla czystego DOS-u, potrzebne grom DOS-owym z Glide (V7 w [43](43-plan-glide.md)). `DAGENT.COM`
(`tools/tecra/dos/dagent.c`, 33 KB pamięci) zostaje pod uruchomionym programem i odpowiada po UDP z przerwań
karty sieciowej, zegara i RTC, więc gra nie musi oddawać procesora. Kartę Intel 8255x programuje sam, bez
sterownika pakietowego. Obraz składa Mac z rejestrów VGA i pamięci karty, a program na ten czas stoi.

```
python3 -I tools/tecra/dos.py enter                                # z Windows do trybu MS-DOS, bez restartu
python3 -I tools/tecra/dos.py 'run=C:\WOLF3D|WOLF3D.EXE' pause=5    # uruchom, pokaż ekran, program działa dalej
python3 -I tools/tecra/dos.py key=enter pause=1                    # klawisz i nowy zrzut
python3 -I tools/tecra/dos.py mouse=on                             # sterownik myszy, przed grą, która go wymaga
python3 -I tools/tecra/dos.py mouse=320,100,l                      # kursor i lewy przycisk
python3 -I tools/tecra/dos.py kill quit=90                         # zakończ program, przejdź do Windows
```

- **Wejście bez restartu.** `enter` uruchamia skrót `DAGENT.PIF` z ustawionym trybem MS-DOS: Windows się zamyka, a po
  `quit` wraca. Menu rozruchu się wtedy nie pojawia. Skrót otwiera `DESK.EXE`; `START.EXE` zostawiał okno DOS, przez
  które Windows pytał o zamknięcie programu. Na czas przejścia `DOSSTART.BAT` dostaje linię, która od razu oddaje
  oryginał z kopii `DOSSTART.SAV` (`dosback.bat`).
- **Wejście przez restart.** `install` (raz) dopisuje linię do `AUTOEXEC.BAT` (kopia `AUTOEXEC.DAG`), a `enter=reboot`
  zostawia jednorazowy znacznik i restartuje. Daje to czysty DOS, ale `BOOT.INI` po 30 s wybiera Windows XP, więc ktoś
  musi wybrać w menu Windows 98.
- **Gdy Mac zamilknie** na 10 minut (`limit=`), agent zamyka program, wyłącza silnik graficzny i wraca do Windows.
  Restart robi tylko na wyraźną prośbę (`limit=600,reboot`), dwie minuty później, gdy programu nie da się zamknąć.
- **Tryby VESA.** Zrzut działa też w trybach liniowych CyberBlade XP (8–32 bpp), także gdy program przełącza bufory
  rejestrem 0x216C, a porty VGA milczą przy włączonym MMIO.
- **Mysz.** Tryb MS-DOS nie ma sterownika myszy, a część gier bez niego nie startuje. `DMOUSE.COM` (`dmouse.s`) udaje
  go dla INT 33h. Położenie i przyciski wpisuje Mac, a najbliższy tik zegara przekazuje je grze. Położenie jest w
  jednostkach, o które prosi gra; `mouse=` wypisuje ich zakres. Prawdziwej myszy nie obsługuje, a `quit` zdejmuje go z
  pamięci, żeby Windows nie przejął go w oknach DOS.
- **Sprawdzone na Tecrze (24.12.2026):** pytanie 2,6 ms także w czasie gry, zapis 270 KB/s, odczyt 370 KB/s,
  Wolfenstein 3D (tryb rzeczywisty, dzielony ekran) i Doom 1.9 shareware (tryb chroniony, DOS/4GW): menu, ruch,
  strzał, wyjście z gry i `kill` w jej trakcie. Wejście do trybu MS-DOS bez restartu 5–28 s, powrót do Windows 21–23 s,
  zrzut z trybu VESA 640×480×16, mysz w Archimedean Dynasty, `kill` gry rysującej silnikiem 3D (następny program
  działa).
- **Sprawdzone tylko w emulatorze:** zachowanie po ciszy z Maca.
- **Rejestry po `kill`.** Zabita gra nie sprząta po sobie, więc agent gasi za nią silnik, tablicę gammy (SR99 bit 0),
  pracę układu na szynie (CR3A bit 5) i wyłączone czekanie na odświeżenie ekranu (CR51 bit 2). Tego ostatniego Windows
  sam nie przywraca: gry pracowały potem bez synchronizacji, co fałszowało pomiary (Pandemonium 99 zamiast 49 fps).
- **Po powrocie potrzebny jest Enter.** Windows pokazuje okno logowania i czeka, a agent uruchamia się dopiero po nim.
  Ping i port 139 działają już wcześniej. Próby w DOS-ie robić więc za jednym wejściem.
- **Powrót raz się nie udał (24.12.2026).** Po 50 minutach testów biblioteki Glide i gier ekran został czarny, a świecił
  sam Caps Lock. Powtórzona cała sesja i wszystkie późniejsze powroty się udały. Prawdopodobna przyczyna: klawiatura
  zostawiona w środku rozkazu ustawienia diod (niżej). Agent przed wyjściem ustawia je teraz od nowa przez BIOS.
- **Klawisze i diody klawiatury (pewne).** Program, który ustawia diody, wysyła 0xED, czeka na 0xFA i wysyła ich stan.
  Klawisz wstawiony w tym czasie z sieci psuje rozkaz: kontroler Tecry go porzuca albo bierze klawisz za stan diod
  (Enter zapala Caps Lock). Agent czeka więc 8 ms od ostatniego zapisu do klawiatury.
- **Rozkaz ginie też bez udziału agenta,** gdy program pisze, nie czekając na kontroler: w próbie bez klawiszy z sieci ok.
  dwóch na sto. Archimedean Dynasty robi to przy każdym przejściu między menu a misją i czeka potem na
  0xFA bez końca, na ciemnym ekranie. Przy Tecrze pomaga Num Lock, bo BIOS wysyła wtedy własny rozkaz (sprawdzone
  na programie testowym, 2 razy na 3; spacja nie pomaga). Z Maca robi to agent: po 50 ms podaje programowi 0xFA, a
  `dos.py` pisze, ile razy pomógł.
- **Nie zasypywać kontrolera klawiatury rozkazami.** Test wysyłający takie błędne rozkazy bez przerwy, razem z klawiszami
  z sieci, zatrzymał Tecrę całkowicie; pomógł przycisk zasilania.
- **Tryb chroniony.** DOS/4GW odbija przerwania karty sieciowej do trybu rzeczywistego, więc agent działa tak samo:
  w 300 pytaniach w czasie Dooma procesor za każdym razem był w trybie rzeczywistym. Inne rozszerzacze (CWSDPMI,
  PMODE/W) nie są sprawdzone. Pamięć XMS po `kill` DOS/4GW i DOS/32A oddają same (sprawdzone w emulatorze z HimemX).
- **Dźwięk.** Karta Yamaha nie jest w tym trybie ustawiona, więc gry uruchamiać bez dźwięku (Doom: `-nosound`).
- **Program, który wyłączy przerwania i stanie,** zatrzymuje też agenta. Zostaje przycisk zasilania.
- **Pełnoekranowy DOS w trakcie Direct3D.** `python3 -I tools/tecra/dosswitch.py -g -n 7 -d 1 -s 45` siedem razy otwiera
  na ekranie `FSDOS.COM`, gdy `BLTTEX.EXE` rysuje i sprawdza obraz; `-m orig` robi to samo z oryginalnym HAL-em ([46](46-plan-direct3d.md), p. 3k).
- **Bez Tecry.** `tools/tecra/dos/emu.py` uruchamia DAGENT-a w QEMU na Macu i przekazuje te same kroki do `dos.py`.
  Układu CyberBlade XP tam nie ma, więc nadaje się do sprawdzania narzędzi, uruchamiania gier i wywołań Glide
  (`make -C glide/dos fake`), a nie obrazu z silnika 3D.

**Nie używać licznika TCO z ICH2-M do resetowania Tecry (pewne).** Próba z 24.12.2026: reset z licznika
zadziałał, ale potem Tecra zatrzymywała się na `_` przed menu rozruchu, także po ręcznym resecie. Wstała dopiero
po odłączeniu zasilacza i wyjęciu baterii. Znacznik drugiego upływu (`SECOND_TO_STS`, TCOBASE+0x06 bit 1) ma
zasilanie podtrzymywane i przeżywa wyłączenie. Że to on blokuje start, jest prawdopodobne. Odcięcie zasilania
cofnęło też zegar do 1.01.2000, bo bateryjka RTC jest wyczerpana: po czymś takim ustawić datę i sprawdzić BIOS.

### Tryby HAL-a

Jeden plik `trid9910.dll`. Tryb (`[hal] mode=` w `C:\TRIDTEST\HAL.INI`, ustawia go `tecractl.py hal-mode`) pośrednik czyta raz, przy pierwszym `DriverInit`. HAL zostaje potem załadowany w `DDHELP.EXE` do końca sesji, więc zmiana trybu wymaga restartu.

| Tryb | Działanie |
| --- | --- |
| `orig` (domyślny, także gdy brak pliku) | przekazuje wszystko oryginałowi (`tri9910o.dll`) |
| `measure` | oryginał, ale każdy jego callback jest opakowany pomiarem czasu (podrozdział niżej); później może dojść zrzut list komend z bufora AGP |
| `new` | jak `measure`, ale wybrane callbacki obsługuje nasz kod (`hal/newhal.c`, projekt w `docs/06`); grupy podmian włącza sekcja `[new]` w `HAL.INI` (`tecractl.py hal-new [--off blt,lock,flip,status]`); przy innej wersji oryginału niż 6.50.6046 pośrednik pracuje jak `measure`. `stats` oznacza callbacki naszego kodu gwiazdką i pokazuje adresy G, MMIO, framebuffera i AGP |

### Tryb `measure`

Zaraz po oryginalnym `DriverInit` pośrednik (`hal/measure.c`) przechodzi po tabelach callbacków, na które wskazuje `DDHALINFO` w danych DirectDraw (P, adres 16:16 w G+0x72; `DDHALINFO` pod P + 0x18 i P + 0x1E4): `DDHAL_DDCALLBACKS`, `DDHAL_DDSURFACECALLBACKS`, `DDHAL_DDPALETTECALLBACKS`, `DDHAL_DDEXEBUFCALLBACKS`, `D3DHAL_CALLBACKS` i pole `GetDriverInfo`. Każdy wskaźnik do sekcji kodu oryginału zamienia na opakowanie z własnym numerem slotu (64 sloty, ten sam adres oryginału = ten sam slot). Tabele, które oryginał oddaje dopiero przez `GetDriverInfo` (`D3DCallbacks3` z `DrawPrimitives2`, `D3DCallbacks2`, `MiscellaneousCallbacks`, `Miscellaneous2Callbacks`), podmienia opakowanie `GetDriverInfo` po powrocie z oryginału. Podmiana dotyczy wyłącznie tabel samych callbacków: oryginał nie ma sekcji stałych, więc np. wskaźnik do tablicy trybów w `DDHALINFO` też wskazuje do sekcji kodu i nie wolno go ruszać. Drugie `DriverInit` (przychodzi dwa razy) od nowa wypełnia tabele w P, więc podmiana powtarza się przy każdym.

Opakowanie mierzy czas wywołania RDTSC i dodaje atomowo do licznika w pamięci współdzielonej: liczbę wywołań, sumę i maksimum cykli, liczbę błędów (`ddRVal` ≠ `DD_OK`, dla callbacków o znanym układzie danych) i osobno `DDERR_WASSTILLDRAWING`. Gdy agent włączy zdarzenia (`tecractl.py hal-events on`), każde wywołanie dopisuje też rekord `TRIDEV_T_CALL` (`tools/tecra/tridev.h`); przy `DrawPrimitives2` z długością bufora komend i liczbą wierzchołków, przy Lock, Blt i Flip z flagami i `ddRVal`. Pierścień ma 4096 rekordów, więc przy gęstych wywołaniach zdarzenia się gubią; liczniki nie.

Odczyt: `tecractl.py stats` (tabela: wywołania, czas razem, średni i maksymalny w µs według zmierzonej częstotliwości procesora, błędy), `--reset` zeruje liczniki po odczycie, `--save` zapisuje surowe dane w `work/results/`. Typowy przebieg: `stats --reset`, program testowy, `stats --save`.

Licznik cykli stoi, gdy procesor śpi, więc callback, który czekałby przez `Sleep`, wyjdzie za krótki. Oryginał czeka na układ aktywnym odpytywaniem (`docs/03`), więc dla niego pomiar jest wiarygodny (prawdopodobne).

HAL nigdy nie woła Winsocka ani nie pisze do plików w trakcie callbacków. Callbacki mogą być wołane pod Win16Mutex i muszą być krótkie. Zdarzenia idą do pierścienia w sekcji współdzielonej, a wysyła je agent, który jest osobnym procesem.

## Podmiana DLL bez trybu MS-DOS

Załadowanego DLL-a nie da się w Windows 98 nadpisać (prawdopodobne). Dlatego agent:

1. zapisuje nowy plik jako `C:\WINDOWS\SYSTEM\TRID9910.NEW`;
2. dopisuje do `C:\WINDOWS\WININIT.INI`, w sekcji `[rename]`, wiersz `C:\WINDOWS\SYSTEM\TRID9910.DLL=C:\WINDOWS\SYSTEM\TRID9910.NEW`;
3. restartuje system. Program `WININIT.EXE` wykonuje zamianę przy starcie, zanim ruszy Windows. To standardowy mechanizm Windows 9x do podmiany plików w użyciu (pewne).

Jednorazowo agent tą samą metodą zapisuje oryginał jako `TRI9910O.DLL` i zostawia kopię zapasową w `C:\TRIDTEST\ORIG\`.

Do sprawdzenia w pierwszej sesji: czy cokolwiek ładuje HAL przy starcie systemu. Jeśli nie, agent może podmienić plik zaraz po starcie, przed pierwszym użyciem DirectDraw, bez `WININIT.INI`.

## Zawieszenia

1. **Znacznik przebiegu.** Przed testem agent tworzy `C:\TRIDTEST\RUNNING` (z `FlushFileBuffers`), po teście go usuwa. Jeśli po starcie znacznik istnieje, poprzedni przebieg się zawiesił. Agent ustawia wtedy tryb `orig`, zgłasza zawieszenie Makowi i nie uruchamia testów sam. Nic nie korzysta z DirectDraw przed agentem, więc po zawieszeniu system zawsze wstaje na oryginale.
2. **Zdarzenia na bieżąco po UDP.** Przetrwają zawieszenie aż do ostatniego wysłanego pakietu. Plik logu na dysku Tecry jest tylko pomocniczy, bo po twardym zawieszeniu pamięć podręczna zapisu gubi jego końcówkę.
3. **Puls.** Agent co sekundę wysyła numer ostatniego zdarzenia HAL-a. Jeśli system żyje, a aplikacja wisi w HAL-u, Mac widzi, w którym callbacku. Zakładam, że agent jako osobny proces 32-bitowy nie potrzebuje Win16Mutex (do sprawdzenia).
4. **Limity w nowym HAL-u.** Każda pętla czekania ma limit. Po przekroczeniu HAL zapisuje zdarzenie z wartościami rejestrów stanu (0x2120, 0x2370, 0x2800) i wraca z błędem zamiast wisieć.
5. **Krótszy start po twardym wyłączeniu.** W `MSDOS.SYS`: `AutoScan=0` (bez ScanDisku), `BootDelay=0`, `Logo=0`.
6. **Opcjonalnie: zdalne zasilanie.** Laptop bez baterii, gniazdko sterowane z sieci i Wake-on-LAN. Do sprawdzenia, czy Tecra wstaje przez Wake-on-LAN po zaniku zasilania. Bez tego zawieszenie oznacza przytrzymanie przycisku zasilania i ponowne włączenie.
7. **Strażnik układu.** `GPUWD.EXE` (`tools/tecra/bench/gpuwd.c`) działa w tle i pilnuje, czy układ nie stoi (ta sama reguła co w ICD, [07](07-opengl.md), „Reset układu po zawieszeniu”). Gdy stanie, zapisuje rejestry i resetuje silnik tą samą kolejnością co Glide (`gpureset.h`), więc gra i Windows działają dalej. `START /M GPUWD.EXE plik sekundy [limit_ms]` włącza go (limit domyślnie 1000 ms), `GPUWD.EXE check` potwierdza kodem 0, że działa, a `GPUWD.EXE stop` kończy. **Każda próba, która może zatrzymać układ, idzie pod nim**, w każdym przebiegu serii, a grę uruchamiamy dopiero po udanym `check`. 24.12.2026 Quake 2 puszczony bez niego stanął i Tecra wymagała przycisku zasilania. ICD ma już własny reset, tak jak Glide, więc strażnik jest drugim zabezpieczeniem. Żeby pierwszy zadziałał ICD, daje mu się limit 8000 ms. Na postojach wywołanych celowo strażnik zadziałał 61 razy na 61.

Na wypadek gorszej awarii zostaje menu startowe Windows 98 (F8): tryb awaryjny ze sterownikiem VGA albo sam wiersz poleceń, a w nim przywrócenie kopii `TRID9910.DLL` lub rejestru (`scanreg /restore`).

## Pomiary

- **Zegar.** Licznik cykli (RDTSC), kalibrowany na początku każdego przebiegu względem `QueryPerformanceCounter`, ale na zajętym procesorze. Na Tecrze licznik cykli stoi, gdy bezczynny procesor śpi: w czasie `Sleep(500)` przybyło go 3,76 mln, czyli procesor pracował poniżej 1% czasu (zmierzone). Czas całych testów i wszystkiego, co czeka na układ, mierzymy więc zegarem `QueryPerformanceCounter`. Licznik cykli tylko w krótkich odcinkach, w których procesor na pewno pracuje (np. koszt callbacku bez czekania).
- **SpeedStep.** Pentium III-M zmienia częstotliwość, a licznik cykli razem z nią. Testy robimy na zasilaczu, z procesorem ustawionym na stałą pełną szybkość w narzędziach Toshiby. Agent zapisuje zmierzoną częstotliwość w każdym wyniku, a Mac odrzuca przebiegi, w których się zmieniła.
- **Cisza w tle.** Wyłączone wygaszacz, usypianie (APM), Harmonogram zadań i programy w zasobniku. Usypianie zostało jednak włączone i przerwało przebieg Quake 3 (13.12.2026), więc agent od wersji 5 sam blokuje usypianie i wygaszanie ekranu (`SetThreadExecutionState` z `ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED`, na cały czas pracy agenta).
- **Powtórzenia.** Każdy pomiar 5 razy; Mac liczy medianę i rozrzut. Każdy wynik ma hash DLL-a, commit gita, tryb HAL-a i ustawienia z rejestru.
- **Kolejność konfiguracji.**
  1. oryginał bez pośrednika;
  2. pośrednik w trybie `orig`, żeby poznać jego koszt;
  3. tryb `measure`;
  4. przełączniki z rejestru, np. `VertexBufEnable` = 1;
  5. później tryb `new`.
- **Program testowy** mierzy osobno:
  - wypełnianie i przepustowość trójkątów w ścieżkach A, B i C;
  - Lock tekstur i buforów wierzchołków w trakcie klatki (punkt 1 tabeli strat w `docs/03`);
  - Clear i Flip;
  - zmiany stanu;
  - operacje GDI (BitBlt, tekst, linie) na pulpicie oraz przy otwartym oknie D3D (punkt 7).
- **Benchmarki z epoki** są opcjonalne, uruchamiane ręcznie i rzadko: 3DMark2000 dla D3D, WinBench 99 dla GDI.

## Poprawność obrazu

`D3DBENCH` z opcją `s` zapisuje ostatnią klatkę każdego testu do `C:\TRIDTEST\D3Dn.BMP` (16 bpp z maskami kolorów). Zrzut idzie przez Lock bufora rysowania tuż przed Flip, więc zależy od Lock w HAL-u; zrzut przez GDI odpada w pełnym ekranie. Wzorce z oryginału leżą w `work/results/shots-orig/` (12.12.2026, obraz sprawdzony wzrokowo). Porównanie pikseli z tolerancją i obraz różnic dojdą razem z trybem `new`.

## Pierwsza sesja: wyniki (12.12.2026)

- Agent działa na Windows 98 SE 4.10.2222 A (Tecra: 128 MB RAM, 2 GB wolnego na C:). Polecenia, przesyłanie plików, podmiana przez `WININIT.INI`, restart i autostart z `HKLM\...\Run` działają (pewne).
- Po starcie nic nie ma załadowanego HAL-a i nie działa `DDHELP.EXE`, więc agent zdąży ustawić tryb HAL-a przed pierwszym użyciem DirectDraw (pewne dla tego startu).
- Restart z DHCP: 160 s, z czego około 2 minuty to czekanie na dzierżawę. Stąd stały adres w przygotowaniu.
- Licznik cykli stoi w bezczynności (sekcja „Pomiary”).
- Pośrednik HAL-a (`hal/build/trid9910.dll`, 4096 B) wgrany przez `deploy-hal`: Windows startuje normalnie, oryginał leży obok jako `TRI9910O.DLL` (pewne).
- Pierwsze użycie DirectDraw (`dxdiag /t`): `DriverInit` przyszło **dwa razy** z tym samym kontekstem `0x0377:0x67F6` i zwróciło za każdym razem `0x803119D0`. Oba moduły siedzą w `DDHELP.EXE`: oryginał pod 0xB00B0000, pośrednik pod 0xB0400000 (pewne). Raportu `DXDIAG.TXT` nie ma, choć program zakończył się kodem 0 po 2,4 s (do sprawdzenia).
- **Na Tecrze jest inny sterownik niż analizowany w `docs/03`.** Aktywny wpis `Display\0001`: „Trident Blade XP /ICD”, 6.50.6077-020 z 15.11.2001 (`TriddtICD.inf`, pliki w wersji 4.12.01.2319, `MatchingDeviceId` `PCI\VEN_1023&DEV_9910&SUBSYS_99101023`). Ma OpenGL ICD (`TRIDICDF.DLL`, klucz `OpenGLdrivers`). `VGARTD.VXD` jest identyczny z pakietem Toshiby, a `TRID9910.DLL`, `TRID9910.DRV` i `TVDD9910.VXD` są inne (HAL ma 527 360 B zamiast 415 232 B). Kontekst `0x67F6` wskazuje, że struktura G leży w DGROUP pod innym offsetem niż 0x652A z wersji 6.50.6046 (prawdopodobne). Ten sterownik był zainstalowany na siłę: jego INF pasuje do `SUBSYS_99101023`, a karta Tecry podaje `PCI\VEN_1023&DEV_9910&SUBSYS_00011179&REV_63` (pewne, z `HKLM\Enum\PCI`). Zastąpiłem go sterownikiem Toshiby, zob. „Zmiana sterownika”.
- Restart przy stałym adresie wciąż trwa długo i nierówno. Agent startuje około 19 s po starcie Windows, ale jego połączenia nie dostają odpowiedzi, a pulsy UDP nie docierają do Maca, aż do 77 s, 288 s albo 462 s od startu Windows (trzy restarty); w czwartym agent połączył się już 22 s po starcie (cały restart 38 s). `tecractl.py reboot` mierzy teraz ping: w restarcie z wynikiem 77 s Tecra zaczęła odpowiadać na ping 2 s przed połączeniem agenta. Przyczyna leży więc w sieci, nie w agencie (pewne). Mac jest w sieci przez Wi-Fi, Tecra przez kabel. Hipoteza: Tecra długo nie może ustalić adresu sprzętowego Maca, bo jej rozgłoszeniowe zapytania ARP giną po drodze do Wi-Fi (prawdopodobne; rozstrzygnie stały wpis ARP na Tecrze albo Mac na kablu). Rozstrzygnięcie (12.12.2026): po ręcznym włączeniu Tecry agent przez 400 s dostawał przy każdej próbie błąd bez kodu (133 próby), a połączył się sekundę po tym, jak Mac wysłał do Tecry ping. Tecra znajduje więc Maca dopiero wtedy, gdy Mac sam się do niej odezwie (pewne co do zachowania; mechanizm, np. usypianie Wi-Fi w Macu, nieustalony). Dlatego `tecractl.py` w czasie czekania na agenta pinguje Tecrę co 2 s; restart z `tecractl` robił to już wcześniej (pomiar pingu).

## Pierwsze pomiary: `DDTEST` (12.12.2026)

Sterownik Toshiby, 1024×768 w 16 bpp, procesor 847 MHz, powierzchnie 256×256 w pamięci karty, czasy na operację po stronie aplikacji (`QueryPerformanceCounter`, mediany jeszcze nie liczone, po jednym przebiegu):

| Test | pośrednik `orig` | pośrednik `measure` |
| --- | --- | --- |
| Blt wypełnienie | 161,8 µs | 162,4 µs |
| Blt kopia | 496,5 µs | 497,2 µs |
| Lock + Unlock | 16,5 µs | 17,2 µs |
| Blt wypełnienie + Lock | 178,6 µs | 179,2 µs |
| `GetBltStatus` | 0,3 µs | 0,6 µs |

- Narzut opakowania to ok. 0,3 µs na wywołanie (pewne dla tych pomiarów).
- Liczniki `measure`: 2500 wywołań Blt trwało w HAL-u razem 735 ms przy ok. 740 ms w aplikacji, średnio 294 µs, najdłuższe 820 µs. Blt czeka więc na koniec własnej pracy; dlatego wypełnienie + Lock to dokładnie suma obu (pewne).
- Lock: 1002 wywołania, średnio 15,2 µs w HAL-u, zawsze z wynikiem `DDHAL_DRIVER_NOTHANDLED` (zdarzenia `CALL`). Oryginał nic nie liczy, tylko czeka na bezczynność układu, a adres powierzchni wylicza DirectDraw (pewne). Unlock i `GetBltStatus` po ok. 0,1 µs.
- `GetDriverInfo`: 16 wywołań, 3 z błędem, czyli GUID-y, których oryginał nie zna (oczekiwane). Opakowane funkcje: 17 przy `DriverInit`, 7 z `GetDriverInfo`.
- Zdarzenia `CALL` przy ok. 5500 wywołaniach w 0,9 s doszły wszystkie, bez strat; znaczniki `DDTEST` są na swoich miejscach.

## Pomiary Direct3D: `D3DBENCH` (12.12.2026)

Sterownik Toshiby, pośrednik w trybie `measure`, procesor 847 MHz, 640×480 w 16 bpp, bufor Z 16 bit, tekstury 256×256 w 16 bpp. W oknie pulpit ma 1024×768. Po jednym przebiegu na konfigurację, 100 klatek na test; czas na klatkę z `QueryPerformanceCounter`, łącznie z dokończeniem pracy układu na końcu testu. Panel ma odświeżanie 60 Hz (Flip z synchronizacją daje równo 16,66 ms na klatkę).

| Test | pełny ekran, Flip bez vsync | pełny ekran, Flip z vsync | okno, Blt na ekran |
| --- | --- | --- | --- |
| 1 clear | 1834 µs (545 fps) | 16 418 µs | 3670 µs (272 fps) |
| 2 fill: 8 × cały ekran, bez Z | 11 130 µs (221 Mpix/s) | 16 823 µs | 13 155 µs (187 Mpix/s) |
| 3 filltex: to samo z teksturą | 20 009 µs (123 Mpix/s) | 33 315 µs (30 fps) | 23 321 µs (105 Mpix/s) |
| 4 tris: 2000 trójkątów, 20 × `DrawPrimitive` | 4177 µs (479 tys./s) | 16 656 µs | 7974 µs (251 tys./s) |
| 5 itris: to samo, `DrawIndexedPrimitive` | 4197 µs (477 tys./s) | 16 656 µs | 7023 µs (285 tys./s) |
| 6 vb: to samo z bufora wierzchołków | 4215 µs (474 tys./s) | 16 657 µs | 9775 µs (205 tys./s) |
| 7 texlock: Lock tekstury w środku klatki | 16 656 µs (60,0 fps) | 16 654 µs | 19 249 µs (52 fps) |
| 8 state: 500 zmian tekstury, 1000 trójkątów | 11 096 µs (90 fps) | 16 658 µs | 14 949 µs (67 fps) |

Rozbicie na callbacki (zdarzenia `CALL`, `tecractl.py calls`), pełny ekran bez vsync, na klatkę:

| Test | `DrawPrimitives2` | Flip | Lock tekstury | Lock na końcu testu |
| --- | --- | --- | --- | --- |
| clear | 1 × 67 µs | 1672 µs | – | 7,7 ms |
| fill | 1 × 35 µs | 10 606 µs | – | 44 ms |
| filltex | 1 × 38 µs | 19 099 µs | – | 80 ms |
| tris | 22 × 80 µs (300 wierzchołków) | 1443 µs | – | 20,5 ms |
| itris | 22 × 13 µs (200 wierzchołków, 300 indeksów) | 3306 µs | – | 16,6 ms |
| vb | 2 × 987 µs (6000 wierzchołków w jednym, maks. 5,2 ms) | 8 µs | – | 8 ms |
| texlock | 22 × 19 µs | 16 µs | 15 018 µs | – |
| state | 2 × 1444 µs (4,5 KB komend) | 6772 µs | – | 46 ms |

Wnioski:

- **Pełny ekran: kolejka do 4 klatek.** `DrawPrimitives2` i Clear nie czekają na układ, a Flip czeka dopiero wtedy, gdy w kolejce są już 4 klatki; Lock na końcu testu opróżnia całą kolejkę (pewne: z vsync trwa dokładnie 66,6 ms = 4 × 16,67 ms, przy filltex 133 ms = 4 × 33,3 ms). Procesor i układ pracują więc równolegle, a Flip to czekanie na wolne miejsce w kolejce. Koszt: opóźnienie obrazu względem wejścia do 4 klatek. W teście vb czekanie przypada na `DrawPrimitives2` (duża partia czeka na wolny bufor listy komend), nie na Flip (prawdopodobne).
- **Pełny ekran: wszystkie testy są ograniczone przez układ.** tris, itris i vb dają te same ~4,2 ms na klatkę, choć koszt `DrawPrimitives2` po stronie procesora różni się sześciokrotnie (80 µs na 100 trójkątów bez indeksów, 13 µs z indeksami); różnica przechodzi tylko w dłuższy Flip. Clear 640×480 (kolor i Z) zajmuje układ ok. 1,8 ms, więc 2000 trójkątów 10×10 px to ok. 2,4 ms, czyli ok. 1,2 µs na trójkąt w ścieżce B (prawdopodobne). Do rozstrzygnięcia, czy to ustawianie trójkąta, czy pobieranie listy komend: porównanie z `VertexBufEnable` = 1 i z krótszym formatem wierzchołka.
- ~~Zmiana tekstury kosztuje układ ok. 16 µs.~~ **Błędny wniosek, poprawiony 13.12.2026** (sekcja „Diagnoza 3D”): 8 ms z 11,1 ms to trójkąty 10×10 px z całą teksturą 256×256 bez mipmap (ok. 8 µs każdy), a sama zmiana tekstury kosztuje 1,7–2,2 µs.
- ~~Lock tekstury w pełnym ekranie trwa ok. 15 ms i czeka na odświeżenie.~~ **Błędny wniosek, poprawiony 13.12.2026:** w teście texlock 2000 trójkątów rysowało się z tą samą teksturą 256×256 zmniejszoną do 10×10 px, co daje ok. 16 ms pracy układu na klatkę; Lock czekał na tę pracę, a równe odstępy ok. 16,67 ms to jej czas, nie odświeżanie (panel ma 60,6 Hz, czyli 16,5 ms). Po poprawce testu Lock przy D3D kosztuje 0,2–0,8 ms na klatkę.
- **Okno: wszystko synchronicznie.** Każde `DrawPrimitives2` czeka na koniec swojej pracy w układzie (w fill 10,9 ms na wywołanie, tyle co cała praca klatki), a Blt na ekran trwa 2,2 ms i też czeka. Lock na końcu testu trwa 17 µs, więc nic nie zostaje w kolejce (pewne). Procesor i układ nigdy nie pracują równolegle: tris w oknie 8,0 ms na klatkę wobec 4,2 ms w pełnym ekranie. Dlaczego `DrawPrimitives2` czeka tylko w oknie, do sprawdzenia w kodzie (warunek zależny od celu rysowania albo od obiektu DirectDraw w trybie współpracy z GDI).
- **Skąd biorą się wierzchołki** (flagi `D3DHALDP2_*` w zdarzeniach, pośrednik od 12.12.2026): `DrawPrimitive` z 300 wierzchołkami z pamięci aplikacji runtime DX7 przekazuje bez kopiowania (flagi 0x09: `USERMEMVERTICES` i `SWAPCOMMANDBUFFER`), a małe wywołania po 6 wierzchołków (fill, filltex, state, prostokąt w texlock) kopiuje do własnego bufora wierzchołków i przekazuje razem z buforem komend (0x0C: `SWAPVERTEXBUFFER` i `SWAPCOMMANDBUFFER`, czasem z `REQVERTEXBUFSIZE`). Bufor wierzchołków aplikacji (test vb) przychodzi z flagą 0x08. Flaga `VIDMEMVERTEXBUF` nie pojawia się nigdzie, więc wszystkie bufory wierzchołków leżą w pamięci systemowej (pewne dla tego programu).
- **Przyczyna synchronicznej pracy w oknie** (pewne, kod i pomiar): ContextCreate (0xB00BEDE0) uznaje kontekst za pełnoekranowy (pole +0x284) tylko wtedy, gdy cel rysowania ma rozmiar trybu ekranu. W pozostałych kontekstach Clear (0xB00F7DE0) oraz EndScene (stan `D3DRENDERSTATE_SCENECAPTURE` = 0, funkcja 0xB00BDCAE) zamykają listę komend, puszczają wszystkie zaległe i czekają na bezczynność układu; Clear robi to przed wypełnieniem i po nim. W zdarzeniach klatki okna widać to wprost: `DrawPrimitives2` z Clear 1,4 ms, 20 wywołań z trójkątami po 13 µs bez czekania, potem 12-bajtowe wywołanie z EndScene 3,2 ms (praca 2000 trójkątów), potem Blt 2,2 ms.
- Wzorcowe zrzuty klatek: `work/results/shots-orig/` (sekcja „Poprawność obrazu”). Surowe zdarzenia w `work/results/`: `udp-20261212-155552.bin` (pełny ekran), `udp-20261212-155950.bin` (vsync), `udp-20261212-160226.bin` (okno).

### Rejestry przy Lock i Flip (12.12.2026)

Pośrednik przy włączonych zdarzeniach zapisuje też rejestry 0x2120, 0x2370 i 0x2800 na wejściu i wyjściu z Lock i Flip (zdarzenie `TRIDEV_T_REGS`), a `tecractl.py trace PLIK --mark N` pokazuje zdarzenia testu po kolei. Pełny ekran:

- **tris:** Flip zastaje transfer listy (0x2370 = 0x100) i pracujący układ (0x2800 bit 31), czeka 1,3–2 ms na bezczynność i puszcza następną listę; na wyjściu 0x2120 = 0xA4.
- **texlock:** Flip zastaje układ bezczynny (0x2800 = 0xA4AA8AFF) i wraca po 14 µs. Zaraz potem Lock tekstury zastaje transfer w toku, czeka ok. 15,4 ms na jego koniec i bezczynność, a kolejne wyjścia z Lock wypadają co 16,66–16,68 ms, czyli równo z odświeżaniem. Bit 2 rejestru 0x2120 jest zapalony i na wejściu, i na wyjściu.
- Profil `BladeXP.dat` z `OperationFlags` = 1 (Lock bez czekania) albo 2 dla klasy okna `D3DBENCH` nie zmienił czasu Lock (14,9 ms), choć okno było na pierwszym planie przy tworzeniu urządzenia (`D3DBENCH` zapisuje to w wynikach). Plik usunięty.
- Uwaga do wcześniejszych przebiegów z opcją `s`: zrzut wliczał się do czasu testu (ok. 2 ms na klatkę, zapis 600 KB na dysk). Poprawione; wyniki bez `s` są w porządku.

### `VertexBufEnable` = 1 (12.12.2026)

**Korekta 19.12.2026.** [Zapis list z 6046](25-tnl-vertexbufenable-6046.md)
pokazał, że samo włączenie opcji nie dowodzi wykonania ścieżki C.
Czasy poniżej dotyczą ustawienia. Przypisanie ich konkretnym pakietom
i założenie o poprawności wszystkich klatek pozostają niepotwierdzone.

Wartość „1” w `Display\0001\tCONFIG` (napis; HAL czyta ją przy `DriverInit`, więc potrzebny restart). Pełny ekran bez vsync:

| Test | domyślnie | `VertexBufEnable` = 1 |
| --- | --- | --- |
| fill | 11,1 ms | 88,2 ms (w tym jedno zawieszenie, niżej) |
| filltex | 20,0 ms | 20,1 ms |
| tris, itris | 4,2 ms | 4,2 ms |
| vb | 4,2 ms | 29,3 ms |
| state | 11,1 ms | 26,1 ms |

- Po włączeniu opcji tris i itris się nie zmieniają. Dla vb `DrawPrimitives2` z 6000 wierzchołkami trwa 11,7 ms zamiast 1 ms, w teście state 10,4 ms zamiast 1,4 ms.
- W każdym z trzech przebiegów raz zawiesił się układ, w teście fill: jedno wywołanie `DrawPrimitives2` albo Flip trwało ok. 7 s. To limit pętli czekania 0xB00BE9D9 (5 mln odczytów), po którym HAL resetuje silnik przez ukryte rejestry 0x2F40–0x2F50 (pewne co do kodu; że zadziałał właśnie ten limit, prawdopodobne). Obraz po zawieszeniu jest poprawny: zrzuty wszystkich ośmiu testów są identyczne co do bajtu ze zrzutami bez tej wartości.
- Wniosek: ścieżka C oryginału nie jest gotowym zyskiem. Nowy sterownik musi ją zaprojektować od nowa; zanim się na niej oprze, trzeba ustalić, dlaczego pobieranie przez układ jest tak wolne (gdzie leży bufor, jaki tryb AGP) i co zawiesza układ przy dużych trójkątach.
- Pole czasu w zdarzeniu `CALL` ma 32 bity, więc wywołania dłuższe niż ok. 5,07 s są obcięte; `calls` oznacza je znakiem „≥”, a pełną sumę mają liczniki `stats`.

Wartość usunięta po pomiarach (`C:\TRIDTEST\VBOFF.REG`), Tecra wróciła do ustawień domyślnych.

## Tryb `new`, etap N0, i `ENGTEST` (12.12.2026)

**N0 na Tecrze.** Szkielet trybu `new` (kontrola wersji oryginału, przełączniki, liczenie kontekstów D3D w opakowaniach ContextCreate i ContextDestroy) daje te same czasy co oryginał: `DDTEST` 162,2 / 496,4 / 17,3 µs, `D3DBENCH` w pełnym ekranie `tris` 4,2 ms, `fill` 11,2 ms, `texlock` 16,6 ms. Adresy z pamięci współdzielonej: G 0x8031158A, MMIO 0xCC95C000, framebuffer 0xCCD9C000. Pole G+0x10D (początek obszaru AGP) jest zerem (do wyjaśnienia w etapie N2). G+0x5E = 0x74E0, więc słowo komendy 2D ma bit 16, a nie ma bitu 17. Restart po wgraniu trwał 35 s.

**`ENGTEST`** (pulpit 1024×768×16, dwie powierzchnie 512×256 w pamięci karty, tryb `new`):

| Test | Wynik |
| --- | --- |
| a, rejestry | 0x2128–0x215C dają się zapisać i odczytać (pewne). Stan zastany po GDI: 0x2150 = 0x20000000 (ekran, pitch 2048 B), ostatnia komenda 0x5A010101. W bezczynności 0x2120 = 0x04, 0x2800 = 0x84AA8AFF, 0x216C = 0x06000000 |
| b, przebieg wypełnienia 512×256 | od zapisu komendy 0x2800 = 0x04AA88FF (zgaszone bity 31 i 9) i 0x2120 = 0x84 (zapalony bit 7), po 304 µs z powrotem 0x84AA8AFF i 0x04. Bit 0 rejestru 0x2800 cały czas zapalony. Wypełnienie idzie z prędkością ok. 860 MB/s |
| c, kopia z nakładaniem | 300×200 przesunięte o (8, 4) w czterech kierunkach w jednej powierzchni, przy 0x2128 = 4: żadnego złego piksela. Układ sam wybiera kierunek (pewne dla tych przypadków) |
| d, bez blitów 1×1 | 300 losowych wypełnień i 300 losowych kopii, każde sprawdzone odczytem: żadnego błędu. Bez kontekstu D3D dodatkowe blity oryginału są zbędne (pewne dla tych przypadków) |
| g, druga operacja po bicie 31 | bit 31 zapala się po 302–304 µs, czyli na końcu wypełnienia, nie wcześniej; druga operacja (64×32) kończy się 6–7 µs później; 20 z 20 poprawnych. Bit 31 = silnik 2D bezczynny (pewne); bit 9 gaśnie razem z nim i czasem wraca chwilę później |
| e, zapis 0x216C = 0x06000000 | 0x2120 bit 2 gaśnie od razu i wraca po 5,9 ms, czyli przy najbliższym odświeżeniu. Bit 2 = brak oczekującej zmiany początku obrazu (pewne) |
| h, NOVSYNC przez CR51 bit 2 | rejestr CRTC 0x51 zastany jako 0xE0; dostęp przez lustro portów VGA w MMIO (G+0x62 bit 26 zapalony, G+0x62 = 0x0581F471). Po zapisie 0x216C z bitem 2 = 0 bit 2 rejestru 0x2120 wraca po 6019 µs, z bitem 2 = 1 po 94 µs. Bit 2 CR51 = zmiana początku obrazu bez czekania na odświeżenie (pewne). Test przywraca zastaną wartość |

Testu `f` (druga operacja bez żadnego czekania) nie uruchamiałem: mógłby zawiesić układ, a model z jedną operacją w locie (czekanie na bit 31 przed zapisem następnej) wystarcza do etapu N1.

## Tryb `new`, etap N1a: Blt, Lock, GetBltStatus (12.12.2026)

Nasz kod robi wypełnienie i kopię SRCCOPY w 16 bpp przez MMIO i wraca bez czekania na koniec operacji. Lock czeka tylko na operację na tej samej powierzchni albo na oczekujący Flip. Poza D3D oryginał jest przełączony na MMIO bitem 18 G+0x56 (`docs/06`). `DDTEST` dostał trzy testy: 6 (wypełnienie i 150 µs pracy CPU), 7 (wypełnienie A i Lock B) i 8 (poprawność wypełnienia i kopii sprawdzona odczytem).

| Test `DDTEST` | oryginał | N1a |
| --- | --- | --- |
| Blt wypełnienie 256×256 | 161,7 µs | 152,4 µs |
| Blt kopia 256×256 | 497,1 µs | 485,3 µs |
| Lock+Unlock | 16,9 µs | 1,9 µs |
| Blt wypełnienie + Lock | 179,6 µs | 154,9 µs |
| GetBltStatus | 0,6 µs | 0,5 µs |
| Blt wypełnienie + CPU 150 µs | 316,0 µs | 157,2 µs |
| Blt do A + Lock B | 179,4 µs | 151,2 µs |
| poprawność (8) | 0 złych pikseli | 0 złych pikseli |

- Praca CPU chowa się w całości za pracą układu (test 6: 157 µs zamiast 162 + 150). Lock powierzchni, na której układ nie pracuje, kosztuje 1,9 µs zamiast 17 µs. W ciasnej pętli samych blitów zysk to tylko 2–6 %, bo ogranicza ją układ; bierze się z braku blitów 1×1 i krótszej obsługi.
- `D3DBENCH` po N1a (oryginał przy D3D, przełączanie bitu 18 przy ContextCreate i ContextDestroy) działa w pełnym ekranie i w oknie z czasami oryginału, a zrzuty wszystkich ośmiu testów są identyczne co do bajtu ze zrzutami oryginału. `DDTEST` uruchomiony po `D3DBENCH` znowu ma wyniki N1a, więc oryginał wraca na MMIO po ostatnim ContextDestroy.
- `stats` w trakcie `DDTEST`: Blt średnio 202 µs w callbacku, bo w ciasnej pętli każdy Blt czeka na poprzednią operację; Lock średnio 50,7 µs (Lock powierzchni w pracy czeka na koniec blitu).

## Tryb `new`, etap N1b: Flip, GetFlipStatus i `FLIPTEST` (12.12.2026)

Nasz Flip zapisuje początek obrazu do 0x216C i wraca. Gdy poprzednia zmiana jeszcze nie weszła na ekran (0x2120 bit 2 = 0), zwraca `DDERR_WASSTILLDRAWING`, a przy `DDFLIP_WAIT` runtime sam ponawia wywołanie. `DDFLIP_NOVSYNC` przełącza bit 2 rejestru CRTC 0x51 przed zapisem, tak jak oryginał. Blt do bufora, który Flip zdejmuje z ekranu, czeka na wejście zmiany, a bez `DDBLT_WAIT` zwraca `DDERR_WASSTILLDRAWING`. Przy Flipie oryginału (`hal-new --off flip`) czeka tak każdy bufor łańcucha.

**`FLIPTEST.EXE`** (`tools/tecra/bench/fliptest.c`): pełny ekran 640×480×16, ekran i jeden tylny bufor, sprite 32×32 poza ekranem. Trzeci argument wybiera testy (np. `FLIPTEST plik 1 45`), bo przy zdarzeniach CALL ponawiany Flip z vsync daje miliony wywołań i gubią się znaczniki. Wyniki (`work/results/flip-*.txt`):

| Test `FLIPTEST` | oryginał | N1a (Flip oryginału) | N1b, Flip oryginału | N1b |
| --- | --- | --- | --- | --- |
| 1 Flip z vsync | 16 453 µs | 16 416 µs | 16 457 µs | 16 463 µs |
| 2 Flip bez vsync | 87,6 µs | 88,1 µs | 88,2 µs | 88,2 µs |
| 3 klatka 2D z vsync | 16 589 µs | 16 437 µs | 16 445 µs | 16 445 µs |
| 4 klatka 2D bez vsync | 2210 µs | 1571 µs (błędnie) | 1832 µs | **1709 µs** |
| 5 Flip bez vsync + Lock | 49,1 µs | 20,8 µs | 30,1 µs | 42,3 µs |
| 6 Flip z vsync + GetFlipStatus | 16 437 µs | 16 470 µs | 16 488 µs | 16 491 µs |
| 7 poprawność po Flipie | 0 złych pikseli | 0 | 0 | 0 |

Klatka w testach 3 i 4 to wypełnienie całego tylnego bufora i 50 kopii sprite'a. „N1b, Flip oryginału” to obecny kod z wyłączoną grupą `flip`.

- **Klatka 2D bez vsync o 23 % krótsza niż w oryginale** (1709 zamiast 2210 µs). Zysk daje Blt bez czekania na koniec, bo Flip w obu wersjach kosztuje tyle samo.
- **N1a miał błąd (poprawiony).** Przy Flipie oryginału nasz Blt nie wiedział o oczekującym Flipie i rysował do bufora, który był jeszcze na ekranie. Stąd jego 1571 µs w teście 4. Test 7 tego nie wyłapał, bo przed odczytem czeka na koniec Flipa. Teraz Blt czeka na wejście zmiany, także przy Flipie oryginału.
- **Flip bez vsync kosztuje tyle samo we wszystkich wersjach** (ok. 88 µs w pełnej serii, 43 µs, gdy test 2 idzie sam). Ogranicza go czas, po którym układ przyjmuje nowy początek obrazu bez synchronizacji (`ENGTEST` h: ok. 94 µs), a z jednym tylnym buforem każdy Flip czeka na poprzedni (pewne).
- **Flip z vsync:** oryginał i nasz kod przy oczekującej zmianie zwracają `DDERR_WASSTILLDRAWING`, więc runtime woła Flip ok. 2 mln razy w 2 s. Procesor kręci się w runtime zamiast w HAL-u. Tak samo w obu wersjach.
- **Oryginał przy Flipie bez vsync czeka na poprzednią zmianę w HAL-u** (300 wywołań na 300 Flipów, średnio 38 µs), a przy Flipie z vsync zwraca `DDERR_WASSTILLDRAWING` (z kodu i zdarzeń, pewne).
- **Rozkład klatki w teście 4 (N1b, zdarzenia CALL):**
  - wypełnienie tylnego bufora po Flipie: ok. 11 µs w callbacku;
  - pierwsza kopia sprite'a czeka na koniec wypełnienia: ok. 650 µs, czyli ok. 1 ns na piksel;
  - każda następna kopia 32×32: 7–8 µs, a gdy poprzednia już skończyła, 1,8 µs. Układ potrzebuje więc ok. 8 µs na mały blit, z czego większość to stały narzut operacji (prawdopodobne).

  Głębsza kolejka (N2) zwolni tu procesor, ale nie skróci pracy układu.
- **Bez zmian:** `DDTEST` jak w N1a (Lock 1,9 µs, test 6 157 µs, 0 złych pikseli). `D3DBENCH` w pełnym ekranie ma czasy jak w oryginale, a wszystkie 8 zrzutów jest identycznych co do bajtu z `work/results/shots-orig/` (zrzuty N1b w `work/results/shots-n1b/`). `FLIPTEST` po `D3DBENCH` znowu ma wyniki N1b, więc nasz Flip wraca po zniszczeniu kontekstu D3D.

### Blt z kluczem koloru (12.12.2026)

Nasz Blt robi też kopię SRCCOPY z kluczem źródła i celu (`DDBLT_KEYSRCOVERRIDE`, `DDBLT_KEYDESTOVERRIDE`), tak jak oryginał: klucz źródła w 0x2130 z bitem 0x1000 w 0x2128, klucz celu w 0x2134 z bitem 0x10000, wartość 16-bitowa powielona w obu połówkach rejestru, tylko dolna granica zakresu. `DDTEST` dostał testy 9 (kopia 200×150 z kluczem źródła), 10 i 11 (poprawność obu kluczy odczytem: wzór z pikselami w kolorze klucza co osiem po przekątnej, prostokąty przesunięte), a `FLIPTEST` test 8 (klatka bez vsync jak w teście 4, sprite'y z przezroczystą ramką).

| Test | N1b (klucze w oryginale, MMIO) | nasze klucze |
| --- | --- | --- |
| `DDTEST` 9: kopia 200×150 z kluczem źródła | 232,9 µs | 222,5 µs |
| `DDTEST` 10 i 11: poprawność kluczy | 0 złych pikseli | 0 złych pikseli |
| `FLIPTEST` 8: klatka 2D z kluczem, bez vsync | 2096 µs | **1665 µs** |
| `FLIPTEST` 4: klatka 2D bez klucza, bez vsync | 1661 µs | 1699 µs |

- **Klatka ze sprite'ami z przezroczystością jest o 21 % krótsza.** Kosztuje tyle co klatka bez klucza, bo klucz nie spowalnia układu, a oryginał przy każdym blicie czekał na jego koniec.
- **Oryginał też przechodzi testy poprawności.** To potwierdza znaczenie rejestrów i bitów, a także to, że górna granica zakresu klucza nie jest potrzebna, gdy granice są równe (pewne).
- **Bez zmian:** `DDTEST` 1–8 jak w N1a, `D3DBENCH` z czasami oryginału i zrzutami identycznymi z `shots-orig`, `DDTEST` po `D3DBENCH` znowu na naszym kodzie.

### Kolejka zapisów w pamięci karty (12.12.2026)

Szukając buforów list oryginału pod N2, sprawdziłem obszar 256 KB, który `.drv` włącza rejestrami 0x2F00–0x2F08 i bitem 22 rejestru 0x2C04, gdy nie ma DirectDraw (`docs/03`). Odpowiada mu „Command List Control Unit” z publicznego datasheetu CyberBlade i1 (VT8601A): gdy silnik pracuje, zapisy rejestrów trafiają do pierścienia w pamięci karty i układ wykonuje je sam po kolei. W XP rejestry leżą pod innymi adresami niż w i1.

**`ENGTEST` q** (`work/results/engtest-q.txt`): programuje kolejkę tak jak `.drv` (obszar z DGROUP:0x2D55, na Tecrze 0x180C00 tuż przed pierwszą powierzchnią DirectDraw), zapala bit 22 i zapisuje kilka operacji bez czekania na bezczynność.

- Wypełnienie 512×256 i trzy wypełnienia 64×32 zaraz po nim: zapis 2,2 µs, koniec pracy po 344 µs, wszystkie piksele dobre. 50 kopii 32×32: zapis 29 µs, koniec po 422 µs, piksele dobre (pewne).
- W trakcie pracy 0x2120 = 0xA4: bit 7 to silnik zajęty, bit 5 gaśnie, gdy kolejka się opróżni, ok. 5 µs przed końcem ostatniej operacji (prawdopodobne: bit 5 = w kolejce coś czeka). 0x2800 bit 31 zapala się na końcu, ok. 1 µs po zgaszeniu bitu 7.
- Ten sam przebieg przy GR2A bit 0 zgaszonym i zapalonym, więc kolejka tego bitu nie potrzebuje (pewne).
- 0x2F00 zawsze czyta się jako 0, także po zapisie. Po zmianie trybu przy obiekcie DirectDraw w 0x2F04/0x2F08 zostają wartości startowe `.drv`, więc kolejkę trzeba programować od nowa przy każdym włączeniu (pewne).
- Kontroli bez kolejki (zapis w trakcie pracy przy zgaszonym bicie 22) nie robiłem, bo to grozi zawieszeniem. Nie wiadomo więc, czy bez kolejki zapisy też by przeszły.

**Nasz Blt z kolejką** (grupa `queue`, `docs/06`): gdy poprzednia operacja jeszcze trwa, następną zapisujemy od razu, bez czekania na bezczynność, z limitem pracy w kolejce ok. 10 ms. `FLIPTEST` dostał test 9: klatka jak w teście 4 i 1 ms pracy CPU przed Flipem bez vsync.

| `FLIPTEST`, 640×480, bez vsync | oryginał | N1 bez kolejki | z kolejką |
| --- | --- | --- | --- |
| 4: klatka 2D (wypełnienie i 50 sprite'ów) | 2202 µs | 1665 µs | **1524–1571 µs** |
| 8: to samo ze sprite'ami z kluczem | 2083 µs | 1665 µs | **1513 µs** |
| 9: klatka 2D + 1 ms pracy CPU | 3327 µs | 2778 µs | **1663 µs** |
| poprawność obrazu po Flipie | 0 złych pikseli | 0 złych pikseli | 0 złych pikseli |

- **Wywołanie Blt trwa 1,1–1,2 µs zamiast 8–9 µs,** bo nie czeka na poprzednią operację. Praca CPU w teście 9 chowa się prawie cała za pracą układu: klatka jest dwa razy krótsza niż w oryginale.
- **Flip czeka na opróżnienie kolejki,** bo bufor wchodzący na ekran musi być gotowy: ok. 0,9 ms na klatkę. Mediana klatki to 1,08 ms. Pojedyncze długie klatki biorą się z tego, że NOVSYNC czasem przyjmuje nowy początek obrazu dopiero po 1–1,5 ms zamiast ok. 94 µs; w oryginale jest tak samo.
- **`DDTEST`** (`dd-queue.txt`): pętle wypełnień i kopii jak przedtem (150 i 484 µs), bo ogranicza je układ. Lock 1,9 µs, wszystkie testy poprawności 0 złych pikseli.
- **`D3DBENCH`** w pełnym ekranie i w oknie ma czasy oryginału, a 8 zrzutów jest identycznych co do bajtu z `shots-orig` (`shots-queue`). `DDTEST` po `D3DBENCH` znowu korzysta z kolejki.

### Pętla stabilności z GDI (12.12.2026)

Kryterium z `docs/06`. Każda runda to GDISTRES razem z `DDTEST` (mnożnik 3), `FLIPTEST`, `D3DBENCH` w oknie i `D3DBENCH` w pełnym ekranie, a po każdym przebiegu sprawdzane są kody wyjścia i wszystkie testy poprawności. Tryb `new`, wszystkie grupy z kolejką włącznie.

- **4 minuty, 5 rund, 20 przebiegów: wszystkie bez błędów** (pewne). GDISTRES sprawdził 254 tys. pikseli GDI, 0 złych; pełny ekran działał mimo okna GDISTRES na wierzchu.
- Przy obiekcie DirectDraw GDI zwalnia ok. 10 razy (1400 iteracji w 4 s wobec 13 700 w 2 s bez DirectDraw), bo `.drv` czeka przed każdą operacją na bezczynny układ (punkt 7 w `docs/03`).
- Okno GDISTRES stoi od G5 (13.12.2026) na y = 480: na y = 516 jego dół leżał pod paskiem zadań i przy Quake 3 test zgłaszał ok. 2 000 złych pikseli także bez dostępu ICD do układu (`docs/07`, G5).
- Pierwsza wersja GDISTRES zgłaszała złe piksele także bez DirectDraw: okno na pulpicie Tecry zasłaniało część okna testu, a `GetPixel` zwracał piksele tamtego okna. Stąd okno na wierzchu i sprawdzanie `WindowFromPoint`.

### Eksperyment E1: D3D w oknie bez opróżniania (12.12.2026)

`[new] e1=1` w `HAL.INI` (`docs/06`). `D3DBENCH` w oknie, 640×480:

| Test | bez E1 | E1 | pełny ekran |
| --- | --- | --- | --- |
| 1 clear | 3674 µs | 3537 µs | 1771 µs |
| 4 tris | 7949 µs | **6653 µs** | 4103 µs |
| 5 itris | 6983 µs | **6260 µs** | 4086 µs |
| 6 vb | 9711 µs | **6697 µs** | 4170 µs |
| 8 state | 14926 µs | **13184 µs** | 10799 µs |

- **Obraz poprawny** (pewne dla tych testów): zrzuty bufora rysowania z okna są identyczne co do bajtu z `shots-orig`, z E1 i bez. Nowe sprawdzenie w `D3DBENCH` (opcja `s` w oknie: po teście okno na ekranie porównane z buforem) daje 0 złych pikseli w każdym teście. Dwa przebiegi z GDISTRES: 0 złych pikseli GDI i zrzuty bez zmian.
- **Pełny ekran bez zmian:** czasy jak przedtem, zrzuty identyczne (kontekst pełnoekranowy ma to pole już ustawione).
- **Reszta różnicy do pełnego ekranu** to Blt 640×480 na ekran zamiast Flipa: ok. 2,3 ms pracy układu na klatkę, licząc z kopii 256×256 w `DDTEST` (prawdopodobne).

## Diagnoza 3D: zapis list, `LISTTEST`, warianty `D3DBENCH` (13.12.2026)

Cel: ustalić, gdzie idzie czas klatki D3D w oryginale i ile może dać własny `DrawPrimitives2` (N3). Sterownik Toshiby, tryb `new` (D3D w całości w oryginale), pełny ekran 640×480×16, Z 16 bit, Flip bez vsync, procesor 847 MHz.

**D1: zapis list komend oryginału** (`hal-new --capture 512`, `CAPDUMP`, `capdec.py`; `work/results/cap-d3d.bin`, `cap-d2.bin`). Wszystkie słowa z przebiegu `D3DBENCH` rozkładają się na znane pakiety, bez nieznanych słów. Format pakietów i to, jak oryginał koduje trójkąty, paski, Clear i zmianę tekstury, opisuje `docs/03` („Format pakietów listy komend”).

**D3: `LISTTEST`** (`work/results/listtest-1.txt`, bufor AGP 3 MB pożyczony z pierścienia oryginału):

| Lista | Czas |
| --- | --- |
| 16 NOP-ów (sam narzut uruchomienia) | 7,1 µs |
| NOP, od 16 K słów | 23 ns na słowo (ok. 174 MB/s) |
| zapis rejestru 3D 0x2D94, stała albo zmienna wartość | 46 ns na pakiet (2 słowa) |
| zapis rejestru 2D 0x2130 | 46 ns na pakiet |
| seria 16 słów do 0x2CC0 | 397 ns (17 słów) |

Układ wykonuje zapisy rejestrów w tempie pobierania słów: koszt pakietu to tylko jego długość, 23 ns na słowo (pewne dla tych rejestrów). Narzut jednej listy to ok. 7 µs.

**D2: warianty `D3DBENCH`** (czas na klatkę; Clear w każdej klatce 1,84 ms; `work/results/d3d-d2-2.txt`, `d3d-tex-3.txt`, `d3d-base-fs2.txt`, `d3d-mip.txt`):

| Test | Klatka | Na trójkąt, po odjęciu Clear |
| --- | --- | --- |
| 4 tris: 2000 trójkątów 10×10 px bez tekstury | 4205 µs | 1,18 µs |
| 9 tiny: to samo, 2×2 px | 2765–3143 µs | 0,46–0,68 µs |
| 10 big: to samo, 30×30 px | 11 104 µs | 4,6 µs (ok. 97 Mpix/s z Z) |
| 11 strip: komórki 10×10 w paskach (6 słów na trójkąt zamiast 16) | 4193 µs | 1,18 µs |
| 12 tex1: 500 × 2 trójkąty 10×10 z całą teksturą 256×256, bez zmiany tekstury | 10 014 µs | 8,2 µs |
| 13 same: jak tex1, `SetTexture` tej samej tekstury co partię | 10 025 µs | 8,2 µs |
| 8 state: jak tex1, tekstura zmieniana co partię | 11 125 µs | 9,3 µs (+2,2 µs na zmianę) |
| 14 stex1: jak tex1, tekstura 8×8 | 3330 µs | 1,5 µs |
| 15 stex: jak stex1, zmiana co partię | 4164 µs | 2,3 µs (+1,7 µs na zmianę) |
| 19 mip: jak tex1, tekstura z 9 poziomami mipmap | 3213 µs | 1,4 µs |
| 18 nolock: prostokąt z teksturą i 2000 trójkątów bez tekstury | 7950–8358 µs | – |
| 7 texlock: to samo z Lock tekstury użytej przez prostokąt | 8676–8759 µs | – |
| 17 texfree: to samo z Lock tekstury nieużywanej | 8450–8538 µs | – |
| 16 bblock: tris i Lock tylnego bufora po scenie | 5535–5601 µs | – |

Wnioski (pewne dla tych scen):

- **Trójkąty kosztują tyle, ile pracy ma układ.** Mały trójkąt bez tekstury to 0,46–0,68 µs (rozrzut między przebiegami), 50 px 1,18 µs, potem ok. 97 Mpix/s z buforem Z. Paski (6 słów na trójkąt zamiast 16) i indeksy nie zmieniają czasu trójkątów 10×10, więc ilość danych w liście ich nie ogranicza. Dla najmniejszych trójkątów pobieranie 16 słów (0,37 µs) to większość ich czasu, więc tam krótsze kodowanie może coś dać (do sprawdzenia testem małych trójkątów w paskach).
- **Zmiana tekstury kosztuje 1,7–2,2 µs**, z czego ok. 0,7 µs to pakiety stanu (ok. 15 zapisów rejestrów i seria do 0x2D50). `SetTexture` tej samej tekstury nic nie kosztuje (runtime albo oryginał je pomija).
- **Najdroższe są tekstury zmniejszone bez mipmap:** trójkąt 10×10 px z całą teksturą 256×256 kosztuje ok. 8 µs, z mipmapami 1,4 µs, tyle co z teksturą 8×8. Oryginał zgłasza mipmapy (`TextureFilterCaps` 0x1F03073F) i układ je obsługuje, więc to wybór aplikacji, nie strata sterownika. Oryginał zgłasza też tekstury w AGP: 20 MB obok 15 MB lokalnych.
- **Lock przy D3D kosztuje 0,2–0,8 ms na klatkę** (texlock i texfree wobec nolock): Lock opróżnia kolejkę, więc w tej klatce CPU i układ przestają pracować równolegle. Lock tekstury nieużywanej kosztuje tyle samo co używanej. Lock tylnego bufora dokłada 1,3 ms, ale tam czekanie na koniec rysowania jest konieczne.
- **Eksperyment E2** (Lock tekstury przy D3D: opróżnienie list funkcjami oryginału, bez czekania na 0x2120 bit 2): czasy texlock, texfree i nolock bez zmian (8759, 8450, 7977 µs), zrzuty identyczne z oryginałem. Czekanie na zmianę początku obrazu w Locku nic nie kosztuje; kod E2 usunięty.
- **CPU w `DrawPrimitives2`:** 18,5 µs na wywołanie ze 100 trójkątami (0,19 µs na trójkąt), czyli ok. 15% czasu, jaki te trójkąty zajmują układ.

**Gdzie idzie czas klatki D3D w pełnym ekranie:** prawie cały w układzie (wypełnianie, Z, tekstury, ustawianie trójkątów). Oryginał trzyma do 4 klatek w kolejce, nie czeka w `DrawPrimitives2` ani w Clear i wysyła tylko zmienione rejestry. Własny `DrawPrimitives2` może zmniejszyć głównie koszt po stronie CPU (0,19 µs na trójkąt) i trochę narzutu zmiany tekstury; przepustowości układu nie zwiększy. Wnioski dla etapów: `docs/06`.

Po usunięciu kodu E2 HAL wgrany ponownie: `D3DBENCH` z czasami jak wyżej (`work/results/d3d-final.txt`), zrzuty testów 1–6 i 8 identyczne z oryginałem (`shots-orig`).

## Zmiana sterownika

Na Tecrze jest sterownik Toshiby 6.50.6046-003.22 z `t820vid8.exe`, ten sam, który opisuje `docs/03` (od 12.12.2026).

- **Kopia poprzedniego (6.50.6077):** `C:\TRIDTEST\BAK6077` na Tecrze i `work/tecra/bak6077/` na Macu (ignorowane), z `MANIFEST.txt` (SHA-256). Zawiera pliki z list `CopyFiles` jego INF-a, sam INF (`TRIDDTIC.INF`) i eksporty rejestru: klasa `Display`, `Enum\PCI`, `OpenGLdrivers`, `VxD`, klucze Tridenta, `Run` oraz cały rejestr (`FULL.REG`). `TRID9910.DLL` w kopii to oryginał, nie pośrednik.
- **Instalacja (ręcznie, na Tecrze):** zawartość pakietu bez `install.exe` i `Dcat.bat` wgrana przez agenta do `C:\TRIDTEST\T820VID8` (pliki `*._` zostają skompresowane, instalator Windows je rozpakowuje). Potem Ekran → Ustawienia → Zaawansowane → Karta → Zmień → „Wyświetl listę wszystkich sterowników…” → Z dysku → `C:\TRIDTEST\T820VID8` → „Trident CyberBlade XP (22)”; przy konflikcie wersji odpowiadać „Nie” (pliki 6077 są nowsze); restart.
- **Po instalacji:** wszystkie 21 plików sterownika w `SYSTEM` zgadzają się z pakietem, a `Display\0001` to „Trident CyberBlade XP (22)”, `Ver` 6.50.6046-003.22, `MatchingDeviceId` `PCI\VEN_1023&DEV_9910&SUBSYS_00011179` (pewne). INF Toshiby nie kasuje wpisu `OpenGLdrivers\trid9910` → `tridicdf.dll` z poprzedniego sterownika; usunąłem cały klucz przez `regedit /s` z plikiem zawierającym `[-HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\OpenGLdrivers]` (`regedit` z Win98 obsługuje usuwanie kluczy, sprawdzone eksportem). Sam plik `TRIDICDF.DLL` został w `SYSTEM`, niezarejestrowany. Potem `setup-orig` bez `--force`.
- **Nazwa w Windows (od v0.2.0):** `SETUP.EXE` wpisuje „Seler Driver v0.2.0 for Cyberblade XP” z numerem swojej wersji w `DriverDesc` klucza `Display\0001` i `DeviceDesc` w `Enum\PCI\VEN_1023&DEV_9910…`. Windows pokazuje ją od razu, bez restartu. Nazwa Toshiby czeka w `SelerOldDesc` w kluczu klasy i wraca po `SETUP.EXE /u`. Żaden plik sterownika Toshiby tych wpisów nie czyta (pewne: przeszukane napisy plików pakietu, próba na Tecrze).
- **Pośrednik na sterowniku Toshiby:** `deploy-hal`, potem `dxdiag /t`. `DriverInit` znowu przyszło dwa razy, z kontekstem `0x035F:0x652A`, i zwróciło `0x80310750`. Struktura G leży więc w DGROUP pod 0x652A, tak jak opisuje `docs/03` (pewne). Moduły jak poprzednio w `DDHELP.EXE`.
- **Powrót do 6077:** ten sam kreator z katalogu `C:\TRIDTEST\BAK6077` (INF `TRIDDTIC.INF` pasuje do `SUBSYS_99101023`, więc pewnie trzeba będzie wybrać model ręcznie), potem `regedit /s` z `OPENGL.REG` z kopii i `setup-orig --force`.

## Pierwsza sesja: co jeszcze rozstrzygnąć

Wszystko to pokażą logi pośrednika i agenta:

- czy `DriverInit` jest wołany raz na start systemu, czy przy każdej zmianie trybu (przy pierwszym użyciu DirectDraw przyszedł dwa razy w tym samym procesie `DDHELP.EXE`; zmiana trybu jeszcze niesprawdzona). W drugim przypadku przełączanie `orig`/`measure`/`new` obejdzie się bez restartu, wystarczy zmiana rozdzielczości;
- czy coś ładuje HAL przed agentem;
- ~~czy runtime DirectX trzyma Win16Mutex w czasie callbacków~~: rozstrzygnięte 13.12.2026 inaczej, niż planowano: pośrednik przy wejściu do każdego callbacku pyta kernel32 (`_ConfirmWin16Lock`, `hal/w16lock.h`), czy wątek trzyma blokadę, a `stats` pokazuje to w kolumnie W16. Wynik: tak, we wszystkich callbackach silnika (`docs/06`);
- czy agent żyje, gdy aplikacja wisi w HAL-u;
- ile naprawdę trwa restart.

## Przygotowanie Tecry (jednorazowo, ręcznie)

1. **Kopia zapasowa.** Najlepiej obraz całego dysku. Minimum to kopia `C:\WINDOWS\SYSTEM\TRID9910.*` i rejestru (`scanreg /backup`).
2. **Sieć.** Sterownik karty sieciowej, TCP/IP i **stały adres** wpisany w Windows (nie z DHCP), poza pulą DHCP routera albo z rezerwacją na routerze. Z DHCP Tecra dostaje dzierżawę około 2 minuty po starcie, więc restart trwał 160 s (zmierzone). Mac też potrzebuje stałego adresu.
3. **Logowanie bez okna.** „Logowanie do Windows” jako podstawowe, z pustym hasłem, albo automatyczne logowanie przez TweakUI.
4. **`MSDOS.SYS`.** Najpierw `attrib -r -s -h C:\MSDOS.SYS`, potem w sekcji `[Options]` wpisy `AutoScan=0`, `BootDelay=0` i `Logo=0`.
5. **Energia.** Zasilacz, procesor na stałej pełnej szybkości, wyłączone wygaszacz i usypianie.
6. **Zanotować** wersję DirectX (dxdiag), rozdzielczość panelu i ilość wolnego miejsca na dysku.
7. **Pierwsze wgranie agenta.** Na Macu `tecractl.py init --mac-ip <adres Maca> --agent-ip <adres Tecry>`, potem `tecractl.py serve-agent`. Skrypt wpisuje adres Maca i token do pliku agenta i wystawia go przez HTTP. Na Tecrze w Internet Explorerze otworzyć `http://<adres Maca>:8000/`, zapisać `TAGENT.EXE` i uruchomić go dwukrotnym kliknięciem. Agent skopiuje się do `C:\TRIDTEST`, zapisze `AGENT.INI`, doda się do autostartu (`HKLM\...\Run`, wartość `TridAgent`) i od razu połączy z Makiem. `TAGENT.EXE --uninstall` usuwa go z autostartu. Dalej wszystko idzie zdalnie: `tecractl.py info`, potem raz `tecractl.py setup-orig`.
8. **Zapora macOS.** Trzeba zezwolić Pythonowi na połączenia przychodzące na porcie agenta (TCP) i porcie zdarzeń (UDP).

## Bezpieczeństwo

- Agent łączy się tylko z adresem Maca zapisanym w jego konfiguracji i tylko od niego przyjmuje polecenia. Połączenie nie jest szyfrowane, więc ani Tecry, ani tych portów Maca nie wystawiamy do internetu.
- Wyniki trafiają do ignorowanego `work/results/`: czasy, zrzuty i listy komend nagrane z oryginału. Listy komend to dane z działania sterownika Tridenta, więc ich nie publikujemy.

## Kolejność prac

1. **Agent i `tecractl.py`** (zrobione: `tools/tecra/`; skrypt sprawdzony z atrapą, agent jeszcze nie na prawdziwym Windows 98). Agenta można sprawdzić bez Tecry w maszynie „p2 400” w 86Box: ma kartę RTL8139C+ z siecią SLiRP, więc Mac jest dla niej pod 10.0.2.2, a jej połączenia przychodzą z 127.0.0.1. Osobna konfiguracja: `TECRA_CONF=work/tecra-vm.ini tecractl.py init --mac-ip 10.0.2.2`, potem `serve-agent` i instalacja jak na Tecrze (do sprawdzenia, czy Windows w tej maszynie ma sterownik karty sieciowej).
2. **Pośrednik.** Tryby, pierścień zdarzeń w pamięci współdzielonej, pomiar callbacków.
3. **`d3dbench`** (zrobione: `tools/tecra/bench/d3dbench.c`, pierwsze wyniki niżej). Logikę można też sprawdzić w 86Box (Voodoo3), wydajność już tylko na Tecrze.
4. **Pierwsza sesja na Tecrze.** Przygotowanie z listy wyżej, odpowiedzi na pytania z poprzedniej sekcji, pomiary bazowe oryginału.
