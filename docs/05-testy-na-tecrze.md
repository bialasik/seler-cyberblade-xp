# Testy na Tecrze

Plan stanowiska testowego: prawdziwa Tecra 8200 w sieci lokalnej, bez debuggera szeregowego. Dotyczy etapu, w którym zmieniamy tylko HAL (`trid9910.dll`), a oryginalne `.drv` i VxD zostają.

## Cel

Jedna iteracja ma trwać około 2 minut i nie wymagać rąk. Mac buduje DLL, wysyła go na Tecrę, Tecra się restartuje, sama uruchamia testy i odsyła wyniki. Człowiek dotyka laptopa tylko wtedy, gdy system się zawiesi: wyłącza i włącza zasilanie, a resztę robią skrypty.

Szacunek czasu (do zmierzenia): budowanie kilka sekund, przesłanie poniżej sekundy, restart Windows 98 około 45–60 s, test kontrolny około 30 s.

## Elementy

| Element | Gdzie | Rola |
| --- | --- | --- |
| `tecractl.py` | Mac, `tools/tecra/` | Python, tylko biblioteka standardowa. Serwer TCP dla agenta, kolejka zadań, odbiór zdarzeń po UDP, zapis wyników do `work/results/` |
| `tecra-agent.exe` | Tecra, `C:\TRIDTEST\` | C, MinGW, Win32 i Winsock 1.1. Startuje z systemem, łączy się z Makiem i wykonuje zadania: wyślij plik, pobierz plik, uruchom program z limitem czasu, ustaw tryb HAL-a, restart |
| HAL | `hal/` | w `DriverInit` wybiera tryb z `C:\TRIDTEST\HAL.INI`; zapisuje zdarzenia do bufora w pamięci współdzielonej, który czyta agent |
| `d3dbench.exe` | Tecra, źródła w `tests/` | własny program testowy pod DirectX 7: sceny, czasy, zrzuty ekranu. Nagłówki `ddraw.h` i `d3d.h` są w mingw-w64 |

Agent łączy się z Makiem, a nie odwrotnie. Na Tecrze nie trzeba nic otwierać, po restarcie agent sam wraca, a decyzje podejmuje Mac.

Nie korzystamy z udziałów sieciowych. Windows 98 zna tylko SMB1, a wbudowane udostępnianie plików w macOS już go nie obsługuje (prawdopodobne). Samba z Homebrew dałaby się tak skonfigurować, ale to dodatkowa usługa, a agent i tak przesyła pliki. Do ręcznego kopiowania wystarczy agent.

### Tryby HAL-a

Jeden plik `trid9910.dll`, tryb wybierany przy każdym `DriverInit`:

| Tryb | Działanie |
| --- | --- |
| `orig` (domyślny, także gdy brak pliku) | przekazuje wszystko oryginałowi (`tri9910o.dll`), jak obecny pośrednik |
| `measure` | oryginał, ale callbacki (DrawPrimitives2, Blt, Lock, Unlock, Flip, Clear) są owinięte pomiarem czasu, a zdarzenia trafiają do bufora; opcjonalnie zrzut list komend z bufora AGP |
| `new` | własna implementacja (później) |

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

- **Zegar.** Licznik cykli (RDTSC), kalibrowany na początku każdego przebiegu względem `QueryPerformanceCounter`.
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

## Pierwsza sesja: co rozstrzygnąć

Wszystko to pokażą logi pośrednika i agenta:

- czy `DriverInit` jest wołany raz na start systemu, czy przy każdej zmianie trybu. W drugim przypadku przełączanie `orig`/`measure`/`new` obejdzie się bez restartu, wystarczy zmiana rozdzielczości;
- czy coś ładuje HAL przed agentem;
- czy runtime DirectX trzyma Win16Mutex w czasie callbacków. W trybie testowym pośrednik sztucznie wydłuży jeden callback, a agent zmierzy, ile czeka wywołanie wymagające Win16Mutex. To rozstrzyga pytanie z `docs/03` o bezpieczne startowanie list komend;
- czy agent żyje, gdy aplikacja wisi w HAL-u;
- ile naprawdę trwa restart.

## Przygotowanie Tecry (jednorazowo, ręcznie)

1. **Kopia zapasowa.** Najlepiej obraz całego dysku. Minimum to kopia `C:\WINDOWS\SYSTEM\TRID9910.*` i rejestru (`scanreg /backup`).
2. **Sieć.** Sterownik karty sieciowej, TCP/IP, stały adres albo rezerwacja w DHCP. Mac też potrzebuje stałego adresu.
3. **Logowanie bez okna.** „Logowanie do Windows” jako podstawowe, z pustym hasłem, albo automatyczne logowanie przez TweakUI.
4. **`MSDOS.SYS`.** Najpierw `attrib -r -s -h C:\MSDOS.SYS`, potem w sekcji `[Options]` wpisy `AutoScan=0`, `BootDelay=0` i `Logo=0`.
5. **Energia.** Zasilacz, procesor na stałej pełnej szybkości, wyłączone wygaszacz i usypianie.
6. **Zanotować** wersję DirectX (dxdiag), rozdzielczość panelu i ilość wolnego miejsca na dysku.
7. **Pierwsze wgranie agenta.** Na Macu `tecractl.py serve-agent` wystawia sam plik agenta przez HTTP. Na Tecrze Internet Explorer pobiera `http://<adres Maca>:8000/tecra-agent.exe` do `C:\TRIDTEST\`, a uruchomienie z `--install` dopisuje agenta do autostartu. Dalej wszystko idzie zdalnie.
8. **Zapora macOS.** Trzeba zezwolić Pythonowi na połączenia przychodzące na porcie agenta (TCP) i porcie zdarzeń (UDP).

## Bezpieczeństwo

- Agent łączy się tylko z adresem Maca zapisanym w jego konfiguracji i tylko od niego przyjmuje polecenia. Połączenie nie jest szyfrowane, więc ani Tecry, ani tych portów Maca nie wystawiamy do internetu.
- Wyniki trafiają do ignorowanego `work/results/`: czasy, zrzuty i listy komend nagrane z oryginału. Listy komend to dane z działania sterownika Tridenta, więc ich nie publikujemy.

## Kolejność prac

1. **Agent i `tecractl.py`.** Większość da się sprawdzić bez Tecry, w maszynie „p2 400” w 86Box z Windows 98, jeśli ma kartę sieciową z siecią SLiRP (wtedy Mac jest pod 10.0.2.2; do sprawdzenia w jej konfiguracji).
2. **Pośrednik.** Tryby, pierścień zdarzeń w pamięci współdzielonej, pomiar callbacków.
3. **`d3dbench`.** Kilka scen, czasy, zrzuty. Logikę też sprawdzimy w 86Box (Voodoo3), wydajność już tylko na Tecrze.
4. **Pierwsza sesja na Tecrze.** Przygotowanie z listy wyżej, odpowiedzi na pytania z poprzedniej sekcji, pomiary bazowe oryginału.
