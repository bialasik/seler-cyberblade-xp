# Plan: lepszy sterownik dla Windows 98

Dec 11, 2026 · @marcin

Sterownik lepszy od Tridenta buduje się etapami: najpierw pomiar i podsłuch istniejącego sterownika, potem własny 32-bitowy HAL DirectDraw/Direct3D, a na końcu ewentualnie cały stos. Tryby, panel LCD i TV-out zostają przy kodzie Toshiby tak długo, jak się da, bo to najbardziej specyficzna i najmniej opłacalna część.

## Jak zbudowany jest sterownik grafiki w Windows 98

Sterownik grafiki Win98 to cztery osobne moduły, ładowane przez różne części systemu. Każdy da się wymienić osobno, więc sterownik Tridenta można zastępować kawałkami.

&#91;embedded content: warstwy sterownika grafiki Windows 98 · 4 moduły Tridenta\]

Wyróżniony HAL to cel etapów 1 i 3: DirectDraw ładuje go po nazwie, więc można go podmienić bez zmian w `trid9910.drv` i mini-VDD.

| Moduł | Gdzie działa | Co robi | U Tridenta |
| --- | --- | --- | --- |
| Ministerownik ekranu (`.drv`) | 16-bit, ring 3, z dostępem do portów I/O | ustawia tryby i obsługuje GDI; czego nie przyspiesza, oddaje silnikowi DIB (`DIBENG.DLL`) | `trid9910.drv` |
| Mini-VDD (`.vxd`) | 32-bit, ring 0 | wirtualizuje kartę dla okien DOS, przełączanie trybów, usługi jądra | `tvdd9910.vxd` (plus `tguimm.vxd`, `thotkey.vxd`) |
| HAL DirectDraw/Direct3D (`.dll`) | 32-bit, ring 3 | blity, powierzchnie, overlay; Direct3D przez `D3dDrawPrimitives2` | `trid9910.dll` |
| OpenGL ICD (`.dll`) | 32-bit, ring 3 | całe OpenGL; sterownik ekranu tylko podaje nazwę biblioteki | brak w pakiecie Win98 (`tridicdf.dll` jest tylko w pakietach 2000/XP) |

Mechanizmy ważne dla planu:

- **Ładowanie HAL-a.** DirectDraw dostaje od sterownika 16-bitowego strukturę `DD32BITDRIVERDATA`: nazwę 32-bitowego DLL, nazwę punktu wejścia i kontekst (`ddrawi.h`). Dzięki temu można podstawić własny DLL bez ruszania `.drv`.
- **Direct3D w modelu DX7.** HAL odpowiada na `GetDriverInfo` z `GUID_D3DCallbacks3` strukturą `D3DHAL_CALLBACKS3`, w której główną robotę wykonuje `DrawPrimitives2` ([dokumentacja Microsoftu](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_callbacks3)). W Win98 struktura zapytania nazywa się `DDHAL_GETDRIVERINFODATA`.
- **OpenGL.** Sterownik ekranu musi obsłużyć tylko jedną funkcję escape (0x1101), która zwraca nazwę ICD ([vmdisp9x](https://github.com/jhrobotics/vmdisp9x)). Cała reszta OpenGL to zwykły DLL w ring 3.
- **Silnik DIB.** Ministerownik musi ustawiać tryby i zajmować się „gospodarstwem”, ale rysowanie może w całości oddać silnikowi DIB i przyspieszać tylko wybrane operacje ([OS/2 Museum](https://www.os2museum.com/wp/windows-9x-video-minidriver-hd/)).

## Etapy prac

Każdy etap kończy się czymś, co działa i daje się zmierzyć. Dopiero dane z etapu 1 powiedzą, czy Trident traci czas w sterowniku na CPU, czy sprzęt jest po prostu wolny.

1. **Etap 0: stanowisko i pomiar bazowy (1–2 tygodnie).**
   - Czysta instalacja Windows 98 SE na Tecrze, sterownik Toshiby `t820vid8.exe`, debugger po kablu szeregowym.
   - Gotowe, gdy masz powtarzalne wyniki 3DMark99/2000, timedemo Quake III (OpenGL) i jednej gry Direct3D oraz zapisany zrzut DXCapsViewer.
2. **Etap 1: proxy HAL-a, czyli podsłuch.**
   - DLL o nazwie i punkcie wejścia `trid9910.dll`, który ładuje oryginał pod inną nazwą i opakowuje jego callbacki DirectDraw oraz `D3DHAL_CALLBACKS3`.
   - Mierzy czas każdego wywołania (RDTSC) i zapisuje strumień rozkazów `DrawPrimitives2`.
   - Gotowe, gdy wiesz, ile czasu klatki zajmuje sterownik na CPU, ile czekanie na układ i które rozkazy lub zmiany stanu są najdroższe.
   - Bonus: już tu można poprawiać zgłaszane capabilities albo łączyć drobne wywołania.
3. **Etap 2: reverse engineering i baza rejestrów.**
   - Analiza `trid9910.dll` w Ghidrze: znajdź wskaźnik do MMIO i funkcje zapisu, potem przypisz rozkazom DP2 sekwencje rejestrów.
   - Poligon w DOS: mapowanie BAR1 i eksperymenty na żywym układzie, najpierw znane rejestry 2D z dossier, potem 3D.
   - Wyniki w maszynowo czytelnym pliku (offset, bity, znaczenie, źródło), żeby później użyć ich także pod Linuksem.
   - Gotowe, gdy z DOS-u rysujesz teksturowany trójkąt z buforem Z bez udziału Windows.
4. **Etap 3: własny HAL zamiast `trid9910.dll`.**
   - Sterownik 16-bitowy i mini-VDD Toshiby zostają, więc tryby, panel i TV działają jak dotąd.
   - Najpierw DirectDraw: blit, wypełnianie, kolor kluczowy, flip, overlay. Potem Direct3D DX7: `DrawPrimitives2` z grupowaniem prymitywów i minimum oczekiwania na układ.
   - Wzorzec struktury kodu: vmhal9x (licencja MIT).
   - Gotowe, gdy dxdiag przechodzi testy DirectDraw i Direct3D, a benchmarki z etapu 0 są lepsze.
5. **Etap 4 (opcjonalny): pełny stos.**
   - Własny `.drv` na bazie vmdisp9x/boxv9x (MIT, Open Watcom 1.9) z przyspieszeniem 2D przez silnik XP, własny mini-VDD i własny ICD.
   - Ma sens tylko, gdy etap 3 rozbije się o prywatny interfejs `.drv`↔`.dll` albo gdy 2D w GDI okazuje się wąskim gardłem.

Najbardziej prawdopodobne źródła zysku, do potwierdzenia w etapie 1: mniej synchronizacji z układem, grupowanie prymitywów, buforowanie stanu, wydajniejsze ładowanie tekstur (AGP lub DMA, jeśli układ je ma).

## Szybkie zyski bez pisania sterownika

Te kroki nic nie kosztują i od razu pokazują, czy słabym ogniwem jest sterownik Tridenta, czy sprzęt.

- **GLDirect 5 od SciTech:** OpenGL realizowane przez sterownik Direct3D, dla Windows 95–XP. SciTech udostępnił kod w 2007 r., a projekt na SourceForge ma licencję MIT ([SourceForge](https://sourceforge.net/projects/gldirect/), [fork na GitHubie](https://github.com/MrRendroc/gldirect)). Toshiba nie dostarcza ICD dla Windows 98, więc GLDirect jest tam jedyną drogą do OpenGL z akceleracją. Taki wrapper nad własnym HAL-em to najszybszy sposób na OpenGL, a przy okazji pokazuje, ile daje sam HAL.
- **Sterowniki:** najnowszy sterownik Toshiby dla Win98 oraz sterownik AGP Intela dla 815EM.
- **Ustawienia gier:** 16 bpp, natywna rozdzielczość panelu albo 640×480 bez skalowania (`TSETUP.EXE`).

Na forum VOGONS użytkownik nazwał GLDirect „niesamowitym” dla swojego laptopa z Tridentem (model nieznany) ([wątek](https://www.vogons.org/viewtopic.php?p=110214)). To anegdota, nie pomiar, więc porównaj sam.

## Stanowisko i narzędzia

Wszystko poza samym laptopem może działać na współczesnym komputerze. Tecra potrzebna jest do testów, debugowania i pomiarów.

| Do czego | Narzędzie | Uwagi |
| --- | --- | --- |
| Kompilacja `.drv`, `.vxd`, `.dll` | Open Watcom C/C++ 1.9 | tym buduje się [boxv9x](https://www.os2museum.com/wp/windows-9x-video-minidriver-source-code/) i vmdisp9x (`wmake`) |
| Nagłówki DirectDraw i Direct3D | `ddrawi.h`, `d3dhal.h` z DirectX DDK albo ich odpowiedniki z ReactOS i Wine | `DDHALINFO`, `DD32BITDRIVERDATA`, `D3DHAL_CALLBACKS3` |
| Debugowanie jądra | WDEB386 z DDK Win98/Me albo SoftICE, kabel null-modem do drugiego komputera | Tecra ma port szeregowy zgodny z 16550 |
| Analiza `.dll` i `.drv` | Ghidra (wbudowane loadery PE i NE) | `trid9910.dll`, `trid9910.drv` |
| Analiza `.vxd` (format LE) | [ghidra-lx-loader](https://github.com/oshogbo/ghidra-lx-loader), [le\_disasm](https://github.com/mefistotelis/le_disasm) albo Binary Ninja z vxdninja | loader LX ma zgłaszane problemy z relokacjami VxD |
| Poligon rejestrów | DOS + DJGPP, mapowanie pamięci fizycznej przez DPMI | eksperymenty bez restartu Windows po każdym zawieszeniu |
| Pomiary | dxdiag, DXCapsViewer, 3DMark99/2000, Quake III timedemo | te same scenariusze przed i po każdej zmianie |

## Ryzyka i decyzje

Największą niewiadomą jest prywatny interfejs między `trid9910.drv` a `trid9910.dll`. To on rozstrzyga, czy wystarczy własny HAL, czy trzeba całego stosu.

- **Interfejs `.drv`↔`.dll`.** Własny HAL musi przejąć kontekst i wspólne struktury, które przekazuje sterownik 16-bitowy. Rozpracuj to w etapie 2, zanim zaczniesz etap 3.
- **Funkcje Toshiby.** Panel LCD, TV-out, Fn+F5 i zarządzanie energią obsługuje kod Toshiby (`tvdd9910.vxd`, `thotkey.vxd`). Pełna wymiana stosu oznacza ich odtworzenie albo wywołania VBIOS.
- **Zawieszenia.** Błędny zapis do silnika potrafi zamrozić cały system. Trzymaj kopię `SYSTEM.INI` i kluczy rejestru, sprawdź, że tryb awaryjny działa, i pracuj z debuggerem szeregowym.
- **Prawo.** Polska ustawa o prawie autorskim (art. 75 ust. 2 pkt 3) pozwala bez zgody twórcy zwielokrotniać kod lub tłumaczyć jego formę, gdy to niezbędne do współdziałania niezależnie stworzonego programu. Ust. 3 zabrania użycia tak zdobytych informacji do innych celów. Nie kopiuj kodu Tridenta do własnego sterownika i nie rozpowszechniaj go. To nie jest porada prawna.

Decyzje do podjęcia po etapie 1:

- Czy cel to Direct3D, OpenGL, czy oba? Od tego zależy, czy ważniejszy jest HAL, czy ICD lub wrapper.
- Czy zostajesz przy HAL-u na sterowniku Toshiby, czy idziesz w pełny stos?

## Pierwsze dwa tygodnie

- [ ] Czysta instalacja Windows 98 SE na Tecrze ze sterownikiem Toshiby; zapisz wersję DirectX.
- [ ] Kabel null-modem i drugi komputer; WDEB386 albo SoftICE zatrzymuje się na breakpoincie.
- [ ] Pomiar bazowy: 3DMark99/2000, Quake III timedemo na GLDirect (pakiet Win98 nie ma ICD Tridenta), jedna gra Direct3D.
- [ ] Zrzut DXCapsViewer i dxdiag zapisany obok wyników.
- [ ] Kopie `trid9910.drv`, `trid9910.dll`, `tvdd9910.vxd`, `vgartd.vxd` wczytane do Ghidry.
- [ ] W `trid9910.dll` znaleziony punkt wejścia z `DD32BITDRIVERDATA` i funkcje zapisu do MMIO.
- [ ] Szkielet proxy-DLL, który przepuszcza wszystko i loguje wywołania do pliku lub portu szeregowego.
- [ ] Program DOS-owy, który mapuje BAR1 i wypełnia prostokąt rejestrami 2D z dossier.

## Źródła

- [Windows 95 DDK: komponenty ministerownika ekranu](https://techshelps.github.io/MSDN/WIN95DDK/HTML/S27C2.HTM)
- [OS/2 Museum: Windows 9x Video Minidriver HD+](https://www.os2museum.com/wp/windows-9x-video-minidriver-hd/) i [kod źródłowy boxv9x](https://www.os2museum.com/wp/windows-9x-video-minidriver-source-code/)
- [vmdisp9x (JHRobotics)](https://github.com/jhrobotics/vmdisp9x), [vmhal9x](https://github.com/JHRobotics/vmhal9x), [SoftGPU](https://github.com/JHRobotics/softgpu)
- [D3DHAL\_CALLBACKS3 (Microsoft)](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/d3dhal/ns-d3dhal-_d3dhal_callbacks3) i [DD\_GETDRIVERINFODATA: różnice Win98/Me](https://learn.microsoft.com/windows/win32/api/ddrawint/ns-ddrawint-dd_getdriverinfodata)
- [DD32BITDRIVERDATA w ddrawi.h (ReactOS)](https://doxygen.reactos.org/df/d5e/structDD32BITDRIVERDATA.html)
- [GLDirect na SourceForge](https://sourceforge.net/projects/gldirect/) i [wątek VOGONS o udostępnieniu kodu](https://www.vogons.org/viewtopic.php?p=110214)
- [ghidra-lx-loader](https://github.com/oshogbo/ghidra-lx-loader), [le\_disasm](https://github.com/mefistotelis/le_disasm)
- [Debugowanie Win98/Me: WDEB386 i SoftICE (OSR)](https://community.osr.com/t/how-to-debug-a-windows-me-test-system/2614)
- [Toshiba Tecra 8200: porty (spec sheet TAIS)](https://macdat.net/files/pdf/toshiba/specsheets/tecra_8200.pdf)
- [Ustawa o prawie autorskim, art. 75](https://lexlege.pl/ustawa-o-prawie-autorskim-i-prawach-pokrewnych/art-75/)
