# Testy na Tecrze

Plan stanowiska testowego: prawdziwa Tecra 8200 w sieci lokalnej, bez debuggera szeregowego. Dotyczy etapu, w którym zmieniamy tylko HAL (`trid9910.dll`), a oryginalne `.drv` i VxD zostają.

## Cel

Jedna iteracja ma trwać około 2 minut i nie wymagać rąk. Mac buduje DLL, wysyła go na Tecrę, Tecra się restartuje, sama uruchamia testy i odsyła wyniki. Człowiek dotyka laptopa tylko wtedy, gdy system się zawiesi: wyłącza i włącza zasilanie, a resztę robią skrypty.

Szacunek czasu (do zmierzenia): budowanie kilka sekund, przesłanie poniżej sekundy, restart Windows 98 około 45–60 s, test kontrolny około 30 s.

## Elementy

| Element | Gdzie | Rola |
| --- | --- | --- |
| `tecractl.py` | Mac, `tools/tecra/` | Python, tylko biblioteka standardowa. Każde wywołanie otwiera port TCP, czeka na agenta i wykonuje polecenie; `watch` odbiera puls i zdarzenia po UDP i zapisuje je do `work/results/`. Protokół opisuje nagłówek skryptu |
| `TAGENT.EXE` | Tecra, `C:\TRIDTEST\`, źródła w `tools/tecra/agent/` | C, MinGW, Win32 i Winsock 1.1, bez CRT. Startuje z systemem, łączy się z Makiem i wykonuje zadania: wyślij plik, pobierz plik, uruchom program z limitem czasu, ustaw tryb HAL-a, podmień plik przy starcie, restart. Tworzy pamięć współdzieloną z licznikami i pierścieniem zdarzeń (`tools/tecra/tridev.h`); `STATS` oddaje liczniki pośrednika, `HALEVENTS` włącza zdarzenia z każdego callbacku |
| `fakeagent.py` | Mac, `tools/tecra/` | atrapa agenta w Pythonie do sprawdzania `tecractl.py` bez laptopa |
| HAL | `hal/` | przy pierwszym `DriverInit` wybiera tryb z `C:\TRIDTEST\HAL.INI`; w trybie `measure` liczy czas callbacków oryginału w pamięci współdzielonej, którą czyta agent |
| `DDTEST.EXE` | Tecra, źródła w `tools/tecra/bench/` | prosty test DirectDraw w oknie: wypełnianie, kopia, Lock, `GetBltStatus` na powierzchniach 256×256 w pamięci karty; czasy z `QueryPerformanceCounter` do pliku, znaczniki w pierścieniu |
| `d3dbench.exe` | Tecra, źródła w `tools/tecra/bench/` | (później) własny program testowy pod DirectX 7: sceny, czasy, zrzuty ekranu. Nagłówki `ddraw.h` i `d3d.h` są w mingw-w64 |

Agent łączy się z Makiem, a nie odwrotnie. Na Tecrze nie trzeba nic otwierać, po restarcie agent sam wraca, a decyzje podejmuje Mac.

Nie korzystamy z udziałów sieciowych. Windows 98 zna tylko SMB1, a wbudowane udostępnianie plików w macOS już go nie obsługuje (prawdopodobne). Samba z Homebrew dałaby się tak skonfigurować, ale to dodatkowa usługa, a agent i tak przesyła pliki. Do ręcznego kopiowania wystarczy agent.

### Tryby HAL-a

Jeden plik `trid9910.dll`. Tryb (`[hal] mode=` w `C:\TRIDTEST\HAL.INI`, ustawia go `tecractl.py hal-mode`) pośrednik czyta raz, przy pierwszym `DriverInit`. HAL zostaje potem załadowany w `DDHELP.EXE` do końca sesji, więc zmiana trybu wymaga restartu.

| Tryb | Działanie |
| --- | --- |
| `orig` (domyślny, także gdy brak pliku) | przekazuje wszystko oryginałowi (`tri9910o.dll`) |
| `measure` | oryginał, ale każdy jego callback jest opakowany pomiarem czasu (podrozdział niżej); później może dojść zrzut list komend z bufora AGP |
| `new` | własna implementacja (później); na razie działa jak `orig` i zapisuje to w logu |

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

Na wypadek gorszej awarii zostaje menu startowe Windows 98 (F8): tryb awaryjny ze sterownikiem VGA albo sam wiersz poleceń, a w nim przywrócenie kopii `TRID9910.DLL` lub rejestru (`scanreg /restore`).

## Pomiary

- **Zegar.** Licznik cykli (RDTSC), kalibrowany na początku każdego przebiegu względem `QueryPerformanceCounter`, ale na zajętym procesorze. Na Tecrze licznik cykli stoi, gdy bezczynny procesor śpi: w czasie `Sleep(500)` przybyło go 3,76 mln, czyli procesor pracował poniżej 1% czasu (zmierzone). Czas całych testów i wszystkiego, co czeka na układ, mierzymy więc zegarem `QueryPerformanceCounter`. Licznik cykli tylko w krótkich odcinkach, w których procesor na pewno pracuje (np. koszt callbacku bez czekania).
- **SpeedStep.** Pentium III-M zmienia częstotliwość, a licznik cykli razem z nią. Testy robimy na zasilaczu, z procesorem ustawionym na stałą pełną szybkość w narzędziach Toshiby. Agent zapisuje zmierzoną częstotliwość w każdym wyniku, a Mac odrzuca przebiegi, w których się zmieniła.
- **Cisza w tle.** Wyłączone wygaszacz, usypianie (APM), Harmonogram zadań i programy w zasobniku.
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

Program testowy robi zrzut każdej sceny do BMP przez GDI (BitBlt z kontekstu ekranu), czyli niezależnie od Lock w HAL-u, i wysyła go na Maca. Wzorcem jest zrzut z oryginału. Mac porównuje piksele z tolerancją i zapisuje obraz różnic.

## Pierwsza sesja: wyniki (12.12.2026)

- Agent działa na Windows 98 SE 4.10.2222 A (Tecra: 128 MB RAM, 2 GB wolnego na C:). Polecenia, przesyłanie plików, podmiana przez `WININIT.INI`, restart i autostart z `HKLM\...\Run` działają (pewne).
- Po starcie nic nie ma załadowanego HAL-a i nie działa `DDHELP.EXE`, więc agent zdąży ustawić tryb HAL-a przed pierwszym użyciem DirectDraw (pewne dla tego startu).
- Restart z DHCP: 160 s, z czego około 2 minuty to czekanie na dzierżawę. Stąd stały adres w przygotowaniu.
- Licznik cykli stoi w bezczynności (sekcja „Pomiary”).
- Pośrednik HAL-a (`hal/build/trid9910.dll`, 4096 B) wgrany przez `deploy-hal`: Windows startuje normalnie, oryginał leży obok jako `TRI9910O.DLL` (pewne).
- Pierwsze użycie DirectDraw (`dxdiag /t`): `DriverInit` przyszło **dwa razy** z tym samym kontekstem `0x0377:0x67F6` i zwróciło za każdym razem `0x803119D0`. Oba moduły siedzą w `DDHELP.EXE`: oryginał pod 0xB00B0000, pośrednik pod 0xB0400000 (pewne). Raportu `DXDIAG.TXT` nie ma, choć program zakończył się kodem 0 po 2,4 s (do sprawdzenia).
- **Na Tecrze jest inny sterownik niż analizowany w `docs/03`.** Aktywny wpis `Display\0001`: „Trident Blade XP /ICD”, 6.50.6077-020 z 15.11.2001 (`TriddtICD.inf`, pliki w wersji 4.12.01.2319, `MatchingDeviceId` `PCI\VEN_1023&DEV_9910&SUBSYS_99101023`). Ma OpenGL ICD (`TRIDICDF.DLL`, klucz `OpenGLdrivers`). `VGARTD.VXD` jest identyczny z pakietem Toshiby, a `TRID9910.DLL`, `TRID9910.DRV` i `TVDD9910.VXD` są inne (HAL ma 527 360 B zamiast 415 232 B). Kontekst `0x67F6` wskazuje, że struktura G leży w DGROUP pod innym offsetem niż 0x652A z wersji 6.50.6046 (prawdopodobne). Ten sterownik był zainstalowany na siłę: jego INF pasuje do `SUBSYS_99101023`, a karta Tecry podaje `PCI\VEN_1023&DEV_9910&SUBSYS_00011179&REV_63` (pewne, z `HKLM\Enum\PCI`). Zastąpiłem go sterownikiem Toshiby, zob. „Zmiana sterownika”.
- Restart przy stałym adresie wciąż trwa długo i nierówno. Agent startuje około 19 s po starcie Windows, ale jego połączenia nie dostają odpowiedzi, a pulsy UDP nie docierają do Maca, aż do 77 s, 288 s albo 462 s od startu Windows (trzy restarty); w czwartym agent połączył się już 22 s po starcie (cały restart 38 s). `tecractl.py reboot` mierzy teraz ping: w restarcie z wynikiem 77 s Tecra zaczęła odpowiadać na ping 2 s przed połączeniem agenta. Przyczyna leży więc w sieci, nie w agencie (pewne). Mac jest w sieci przez Wi-Fi, Tecra przez kabel. Hipoteza: Tecra długo nie może ustalić adresu sprzętowego Maca, bo jej rozgłoszeniowe zapytania ARP giną po drodze do Wi-Fi (prawdopodobne; rozstrzygnie stały wpis ARP na Tecrze albo Mac na kablu).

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

## Zmiana sterownika

Na Tecrze jest sterownik Toshiby 6.50.6046-003.22 z `t820vid8.exe`, ten sam, który opisuje `docs/03` (od 12.12.2026).

- **Kopia poprzedniego (6.50.6077):** `C:\TRIDTEST\BAK6077` na Tecrze i `work/tecra/bak6077/` na Macu (ignorowane), z `MANIFEST.txt` (SHA-256). Zawiera pliki z list `CopyFiles` jego INF-a, sam INF (`TRIDDTIC.INF`) i eksporty rejestru: klasa `Display`, `Enum\PCI`, `OpenGLdrivers`, `VxD`, klucze Tridenta, `Run` oraz cały rejestr (`FULL.REG`). `TRID9910.DLL` w kopii to oryginał, nie pośrednik.
- **Instalacja (ręcznie, na Tecrze):** zawartość pakietu bez `install.exe` i `Dcat.bat` wgrana przez agenta do `C:\TRIDTEST\T820VID8` (pliki `*._` zostają skompresowane, instalator Windows je rozpakowuje). Potem Ekran → Ustawienia → Zaawansowane → Karta → Zmień → „Wyświetl listę wszystkich sterowników…” → Z dysku → `C:\TRIDTEST\T820VID8` → „Trident CyberBlade XP (22)”; przy konflikcie wersji odpowiadać „Nie” (pliki 6077 są nowsze); restart.
- **Po instalacji:** wszystkie 21 plików sterownika w `SYSTEM` zgadzają się z pakietem, a `Display\0001` to „Trident CyberBlade XP (22)”, `Ver` 6.50.6046-003.22, `MatchingDeviceId` `PCI\VEN_1023&DEV_9910&SUBSYS_00011179` (pewne). INF Toshiby nie kasuje wpisu `OpenGLdrivers\trid9910` → `tridicdf.dll` z poprzedniego sterownika; usunąłem cały klucz przez `regedit /s` z plikiem zawierającym `[-HKEY_LOCAL_MACHINE\Software\Microsoft\Windows\CurrentVersion\OpenGLdrivers]` (`regedit` z Win98 obsługuje usuwanie kluczy, sprawdzone eksportem). Sam plik `TRIDICDF.DLL` został w `SYSTEM`, niezarejestrowany. Potem `setup-orig` bez `--force`.
- **Pośrednik na sterowniku Toshiby:** `deploy-hal`, potem `dxdiag /t`. `DriverInit` znowu przyszło dwa razy, z kontekstem `0x035F:0x652A`, i zwróciło `0x80310750`. Struktura G leży więc w DGROUP pod 0x652A, tak jak opisuje `docs/03` (pewne). Moduły jak poprzednio w `DDHELP.EXE`.
- **Powrót do 6077:** ten sam kreator z katalogu `C:\TRIDTEST\BAK6077` (INF `TRIDDTIC.INF` pasuje do `SUBSYS_99101023`, więc pewnie trzeba będzie wybrać model ręcznie), potem `regedit /s` z `OPENGL.REG` z kopii i `setup-orig --force`.

## Pierwsza sesja: co jeszcze rozstrzygnąć

Wszystko to pokażą logi pośrednika i agenta:

- czy `DriverInit` jest wołany raz na start systemu, czy przy każdej zmianie trybu (przy pierwszym użyciu DirectDraw przyszedł dwa razy w tym samym procesie `DDHELP.EXE`; zmiana trybu jeszcze niesprawdzona). W drugim przypadku przełączanie `orig`/`measure`/`new` obejdzie się bez restartu, wystarczy zmiana rozdzielczości;
- czy coś ładuje HAL przed agentem;
- czy runtime DirectX trzyma Win16Mutex w czasie callbacków. W trybie testowym pośrednik sztucznie wydłuży jeden callback, a agent zmierzy, ile czeka wywołanie wymagające Win16Mutex. To rozstrzyga pytanie z `docs/03` o bezpieczne startowanie list komend;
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
3. **`d3dbench`.** Kilka scen, czasy, zrzuty. Logikę też sprawdzimy w 86Box (Voodoo3), wydajność już tylko na Tecrze.
4. **Pierwsza sesja na Tecrze.** Przygotowanie z listy wyżej, odpowiedzi na pytania z poprzedniej sekcji, pomiary bazowe oryginału.
