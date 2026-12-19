# LM18 – Adaptive Trigger

Eigenständiges JUCE/VST3-Laborplugin für Cubase (Windows x64).

## V0.6 – Funktionsumfang und Detektor
- Samplegenaue, stereo-energieabhängige Transientenerkennung: schnelle 0,5-ms-Hüllkurve, verzögerte Peak-Referenz und Hysterese zur Wiederfreigabe nach einem Anschlag.
- Separate adaptive Spektralbewertung eines anschlagbezogenen Fensters (16 logarithmische FFT-Bänder). Die FFT kann keine zusätzlichen Ereignisse im Ausklang auslösen.
- 12 ms feste interne Verzögerung (auf ganze Samples gerundet, an den Host gemeldet), mit synchroner Dry-, Sample- und MIDI-Ausgabe. Cubase-Audiolatenzkompensation und MIDI-Routing müssen im Host geprüft werden.
- Retrigger 1–300 ms, neuer Default 15 ms; nur akzeptierte Treffer aktivieren die Sperre. Vorhandene Instanzen behalten gespeicherte Parameterwerte.
- MATCH Default 85 %. LEARN sammelt bis zu acht einzelne Spektralprofile plus den bisherigen Mittelwert. Das beste Profil entscheidet. V0.3-Mittelwerte bleiben kompatibel; für einzelne Profile neu einlernen. SPECTRAL MATCH schaltet die spektrale Freigabe separat ein/aus.
- FLAM MODE (standardmäßig ein) begrenzt die effektive Retrigger-Sperrzeit auf maximal 25 ms. Der aktuelle effektive Wert wird angezeigt. Bei FLAM MODE aus gilt die volle Einstellung bis 300 ms.
- LEVEL REJECT (standardmäßig ein): zusätzlicher, unabhängig schaltbarer Vergleich des RMS-Pegels im 12-ms-Analysefenster mit dem Median der eingelernten Pegel. LEVEL TOLERANCE 0–36 dB, Default 9 dB. Die Untergrenze ist Referenz minus Toleranz. Während LEARN gilt die Pegelprüfung ab dem ersten eingelernten Anschlag, nach LEARN ab drei Beispielen. Das verhindert, dass deutlich leiseres Bleed das Profil verunreinigt. LEARN kann nach drei akzeptierten Anschlägen mit FINISH beendet werden; nach acht endet es automatisch. Mit einem typischen Zielanschlag beginnen. Das bestehende Lernprofil bei Fehltriggern neu einlernen. V0.3/V0.4-Spektralprofile bleiben kompatibel; für die Pegelbewertung muss neu eingelernt werden. Leise Ghostnotes können bei zu kleiner Toleranz verworfen werden.
- EVENT LOG zeigt die letzten 24 Kandidaten mit Zeit, Abstand zum letzten akzeptierten Anschlag, Match-Wert, RMS, aktuelle Pegeluntergrenze und Freigabe/Ablehnungsgrund. LEVEL REJECT bedeutet zu niedriger Pegel relativ zum Lernprofil. HOLD bedeutet Retrigger-Sperre, MATCH REJECT bedeutet spektrale Ablehnung. Kandidaten unter der Transientenschwelle erscheinen nicht. CLEAR LOG löscht ausschließlich das Protokoll.
- MIDI Note Off folgt genau einen Audio-Sample nach Note On (auch über Blockgrenzen).
- Polyphoner One-Shot-WAV-Player (8 Stimmen) mit LOAD WAV, FOLDER, Ladezustandsanzeige, Volume, Pitch, Polarität und BLEND (0 % Original, 100 % Sample; linearer Crossfade, Default 50 %; 10 ms Glättung). Bei deaktiviertem Sample-Player oder ohne geladenes Sample bleibt das Original unverändert. MIDI und Erkennung sind vom Blend unabhängig. Alte Projekte ohne Blend-Parameter erhalten 50 %, d. h. beide Signalanteile werden gegenüber der früheren additiven Mischung um rund 6 dB abgesenkt.
- Diagnose: Kandidaten, Trigger, verworfene Kandidaten, Match-Wert.
- State-Persistenz für Parameter, Lernprofil und Dateiauswahl.

### Teststatus
Der isolierte C++-Transientendetektor wurde mit zwei privaten Testsignalen geprüft. V0.3-Render: Audio-Zeitversatz verbessert, kein zusätzlicher Doppeltrigger; ein Flam-Anschlag fehlte. Das isolierte Erkennungsmodell findet ihn. Die konkrete V0.3-Ablehnungsursache ist ohne die damaligen Parameter und Lernprofile nicht eindeutig. V0.4-Render: sechs reguläre Anschläge einschließlich Flam, ein Fehltrigger auf deutlich leiserem Bleed. Offline lässt die medianbasierte Schwelle mit 9 dB Toleranz alle regulären Kandidaten durch und verwirft den dokumentierten Fehltrigger. V0.6: Kick-Testdatei mit fünf echten Anschlägen und sechs Samples im V0.5-Render. Der zusätzliche Sample-Anschlag liegt bei 2548,6 ms; sein 12-ms-RMS liegt bei ca. -35 dBFS, die fünf Zielanschläge bei -24,4 bis -22,9 dBFS. Der neue Lernpegel-Guard lässt im isolierten Test mit -40 dB Threshold und 9 dB Level Tolerance alle fünf echten Kick-Anschläge durch und verwirft den dokumentierten Fehltrigger. Die vollständige V0.6 muss im Host geprüft werden. Die Testdaten bleiben außerhalb des öffentlichen Repositorys.

## Build
GitHub Actions `Windows VST3` baut mit JUCE 8.0.10 und Visual Studio 2022.
Lokal: `cmake -S . -B build -A x64`, danach `cmake --build build --config Release`.

VST3 in Cubase als **Audioeffekt** laden. MIDI-Out des Plugins wird angeboten, aber Routing und eventuelle MIDI-Zeitkompensation hängen von Cubase ab. Dynamic-Shelf wird nicht verändert.
