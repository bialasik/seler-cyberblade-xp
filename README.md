# tecra-xp-driver

Projekt szybszego sterownika grafiki Windows 98 dla Trident CyberBlade XP
(Toshiba Tecra 8200). Kontekst, zasady i stan prac: [CLAUDE.md](CLAUDE.md).
Dokumentacja: [docs/](docs/).

## Start

1. Skopiuj oryginalny pakiet Toshiby `t820vid8.exe` do `vendor/` (katalog jest ignorowany przez git).
2. `scripts/setup-ghidra.sh` (Java 21, ok. 570 MB pobierania).
3. `scripts/unpack.sh`
4. `scripts/analyze.sh` → wyniki w `work/out/` (tylko lokalnie).

Skrypty są pod bash (Linux, macOS, WSL na Windows).
