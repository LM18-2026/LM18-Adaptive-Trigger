# LM18 – Adaptive Trigger

Eigenständiges JUCE/VST3-Laborplugin für Cubase (Windows x64).

## V0.2 – Funktionsumfang
- Spektral selektive Triggererkennung mit 16 logarithmischen FFT-Merkmalsbändern, Transientenprüfung und Pegelschwelle.
- LEARN: bis zu 8 Anschläge einlernen; REF-MATCH bewertet die Kosinusähnlichkeit der normalisierten Spektralmerkmale.
- Eine zentrale Triggerfreigabe steuert LED, MIDI-Noten und Sample-Player.
- MIDI-Out mit Kanal, Note und anschlagabhängiger Velocity. Note Off folgt genau einen Audio-Sample nach Note On (auch über Blockgrenzen).
- Retrigger-Sperrzeit 1–300 ms (Voreinstellung 50 ms). Für Flams entsprechend verkürzen.
- Polyphoner One-Shot-WAV-Player (8 Stimmen) mit direkter Dateiauswahl (LOAD WAV), festem Ordner (FOLDER), Ladezustandsanzeige, Volume, Pitch und Polarität.
- Diagnose: Kandidaten, Trigger, verworfene Kandidaten, Match-Wert.
- State-Persistenz für Parameter, Lernprofil und Dateiauswahl.

### Teststatus
Der Code ist eine erste **experimentelle** Fassung, keine validierte Transientenerkennung. In V0.2 fehlen explizites Look-Ahead, Multi-Template-Lernen, einstellbare Dry/Wet-Mischung und zeitliche Spektralverläufe. Ereignisse werden weiterhin auf FFT-Hops von 256 Samples quantisiert (5,33 ms bei 48 kHz). Die kurze MIDI-Notendauer garantiert nicht die getrennte Erkennung sehr enger Flams. Fehltrigger/Ghostnotes müssen anhand von Schlagzeugspuren überprüft werden.

## Build
GitHub Actions `Windows VST3` baut mit JUCE 8.0.10 und Visual Studio 2022.
Lokal: `cmake -S . -B build -A x64`, danach `cmake --build build --config Release`.

VST3 in Cubase als **Audioeffekt** laden. MIDI-Out des Plugins wird angeboten, aber das Routing zum Zielinstrument hängt von Cubase ab. Dynamic-Shelf wird nicht verändert.
