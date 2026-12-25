# RobRun — źródła

Pełny klient external z projektu `Rob Run`, z jego logiką gry, interfejsem,
źródłami dotychczasowego sterownika i mappera oraz wymaganymi zasobami.
W tej kopii usunięto logowanie, serwer licencji, zależność od wspólnego loadera,
tryby diagnostyczne aplikacji i automatyczne zapisy logów. Klient uruchamia się
bez parametrów i bez flagi deweloperskiej.

## Kompilacja

Wymagane są Visual Studio z narzędziami C++ **MSVC v143**, Windows SDK oraz
**Windows Driver Kit x64**. Projekt sterownika ma domyślnie WDK `10.0.26100.0`;
skrypt budowania wybiera najnowszy zainstalowany zestaw z nagłówkami i bibliotekami
jądra. Biblioteki C/C++ są linkowane statycznie. Zależności i wygenerowane
nagłówki są dołączone; Python, CMake i pobieranie bibliotek nie są potrzebne.

Uruchom z dowolnego katalogu:

```bat
BUILD.bat
```

Można też otworzyć `RobRun.sln` i zbudować **Release | x64**.
Sam klient, bez wymogu instalacji WDK, buduje się poleceniem
`BUILD.bat -Target Client`.

Wyniki trafiają do `bin`: `RobRun.exe`, `RobRunMapper.exe`, `RobRunDriver.sys`
oraz `assets`. Pliki pośrednie trafiają wyłącznie do `build`.
Budowanie nie uruchamia klienta, mappera ani sterownika.

## Uruchamianie

Klient wymaga działającej gry `ROB RUN.exe` i backendu zgodnego z dołączonymi
źródłami. Mapper szuka `RobRunDriver.sys` obok własnego pliku EXE.
Zachowano dotychczasowy protokół komunikacji i sposób działania backendu.
Przebudowanie pliku sterownika nie zastępuje obrazu już obecnego w pamięci.

Po przygotowaniu backendu i uruchomieniu gry użyj `START.bat`.
**F1** przełącza menu, **Insert** przełącza overlay, **End** zamyka aplikację.
Ustawienia zapisują się obok EXE jako `RobRun.cfg`; profile są w `configs`.

Przy przenoszeniu wyniku kompilacji skopiuj cały `bin`, razem z `assets`.
Geometria świata i modele podglądu postaci są zasobami używanymi podczas pracy,
dlatego należą do paczki mimo że nie są kodem kompilowanym.

## Zawartość źródeł

`src/client` zawiera aplikację, ImGui, fonty i osadzone grafiki.
`src/driver` i `src/mapper` zawierają dopasowane źródła dotychczasowego backendu.
`assets` zawiera geometrię i materiały ładowane przez klienta.
`projects`, `Build.props` i `scripts` obsługują samodzielną kompilację.
Nie dołączono historii projektu, dumpów SDK, konfiguracji osobistych,
starych portów, wyników testów ani gotowych binariów.

## Weryfikacja

Pełne rozwiązanie Release x64 skompilowano lokalnie z dołączonych źródeł.
Testy offline menu przeszły 13 614 sprawdzeń, katalog skinów 459,
a obsługa przypisanych klawiszy 60. Obejmuje to renderowanie DX11,
osadzone zasoby, kontrolki, profile, palety i zachowanie przy różnych DPI.
Zachowane źródło sterownika zgłasza ostrzeżenia kompilatora C4028 i C4996;
implementacji sterownika nie zmieniano w ramach tej paczki.
Sprawdzenia offline nie potwierdzają działania każdej funkcji w sesji gry.
W ramach przygotowania paczki nie uruchamiano mappera ani nie ładowano sterownika.

Informacje o dołączonych bibliotekach i fontach są w `THIRD_PARTY.txt`.
