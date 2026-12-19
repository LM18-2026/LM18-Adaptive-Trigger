# LM18 – Adaptive Trigger

Eigenständiges JUCE/VST3-Laborplugin für Cubase (Windows x64).

## V0.3 – Funktionsumfang und Detektor
- Samplegenaue, stereo-energieabhängige Transientenerkennung: schnelle 0,5-ms-Hüllkurve, verzögerte Peak-Referenz und Hysterese zur Wiederfreigabe nach einem Anschlag.
- Separate adaptive Spektralbewertung eines anschlagbezogenen Fensters (16 logarithmische FFT-Bänder). Die FFT kann keine zusätzlichen Ereignisse im Ausklang auslösen.
- 12 ms feste interne Verzögerung (auf ganze Samples gerundet, an den Host gemeldet), mit synchroner Dry-, Sample- und MIDI-Ausgabe. Cubase-Audiolatenzkompensation und MIDI-Routing müssen im Host geprüft werden.
- Retrigger 1–300 ms, neuer Default 15 ms; nur akzeptierte Treffer aktivieren die Sperre. Vorhandene Instanzen behalten gespeicherte Parameterwerte.
- MATCH neuer Default 85 %. LEARN sammelt bis zu acht Anschläge. Alte Lernprofile sind mit der neuen Fensterung nicht kompatibel und werden verworfen.
- MIDI Note Off folgt genau einen Audio-Sample nach Note On (auch über Blockgrenzen).
- Polyphoner One-Shot-WAV-Player (8 Stimmen) mit LOAD WAV, FOLDER, Ladezustandsanzeige, Volume, Pitch und Polarität.
- Diagnose: Kandidaten, Trigger, verworfene Kandidaten, Match-Wert.
- State-Persistenz für Parameter, Lernprofil und Dateiauswahl.

### Teststatus
Der isolierte C++-Transientendetektor wurde mit einem privaten Testsignal des Nutzers geprüft. Fünf Hauptanschläge einschließlich eines 43-ms-Flams wurden bei -29,1 dB erkannt; ein vorheriger Fehltrigger entfiel. Die spektrale Bewertung und feste Timing-Kompensation müssen als vollständiges Plugin im Host getestet werden. Die Daten bleiben außerhalb des öffentlichen Repositorys.

## Build
GitHub Actions `Windows VST3` baut mit JUCE 8.0.10 und Visual Studio 2022.
Lokal: `cmake -S . -B build -A x64`, danach `cmake --build build --config Release`.

VST3 in Cubase als **Audioeffekt** laden. MIDI-Out des Plugins wird angeboten, aber Routing und eventuelle MIDI-Zeitkompensation hängen von Cubase ab. Dynamic-Shelf wird nicht verändert.
