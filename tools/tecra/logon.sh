# . tools/tecra/logon.sh : na czas skryptu pomiarowego włącza log ICD (TRIDGL.INI log=1), z którego
# skrypt bierze wyniki, a przy wyjściu przywraca wyłączony. Log włączony wcześniej (glini.sh albo
# tecractl.py log on) zostaje włączony. Wołać z głównego katalogu repozytorium.
if ! python3 -I tools/tecra/tecractl.py --agent-timeout 120 log 2>/dev/null | grep -q '^OpenGL .*log=1'; then
    trap 'python3 -I tools/tecra/tecractl.py --agent-timeout 120 log off --only gl >/dev/null 2>&1' EXIT
    trap 'exit 130' INT TERM
    python3 -I tools/tecra/tecractl.py --agent-timeout 120 log on --only gl >/dev/null 2>&1
fi
