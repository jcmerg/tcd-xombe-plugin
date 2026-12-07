# tcd-xombe-plugin

[English](README.md) | **Deutsch**

Ein Codec-Plugin für **tcd**, den Transcoder von [urfd-ng](https://github.com/jcmerg/urfd-ng), auf Basis von [xombe](https://github.com/x0rro/xombe). Es kodiert und dekodiert in Software:

- D-Star (AMBE 3600x2400)
- DMR, YSF und NXDN (AMBE+2 3600x2450)

Damit transcodiert tcd ohne DVSI-Hardware oder mehr Module, als die AMBE-Sticks Kanäle haben. Zwischen D-Star und DMR/YSF transcodiert es auch direkt (`Transcode = direct`), mit dem Transcoder von xombe: Der ausgehende Frame entsteht aus den Vocoder-Parametern des eingehenden, ohne Dekodieren zu Audio und erneutes Kodieren. P25 und M17 bleiben bei den eigenen Vocodern von tcd (OP25, Codec2): xombe kann kein IMBE.

**Voraussetzung**: urfd-ng 4.46.1 oder neuer (dessen `tcd/`): Das Plugin ist für die Codec-Plugin-API 6 gebaut, über die es tcd die Verzögerung des Encoders mitteilt (unten). Ein älteres tcd lädt es nicht. Die Release Notes stehen auf der [Releases-Seite](https://github.com/jcmerg/tcd-xombe-plugin/releases).

## Patenthinweis

**Bitte vor dem Bauen und Benutzen lesen.** Software-Umsetzungen von AMBE und AMBE+2 können Patente berühren. Das sagt auch die README von xombe: Patente auf Verfahren, die sein Code nutzt, können in manchen Ländern noch gelten. Die [Patentübersicht](https://github.com/arancormonk/mbelib-neo/blob/main/legal/patents.md) von mbelib-neo führt US 8,359,197 (AMBE+2 Halbrate) als aktiv, voraussichtlich bis 20.05.2028, und weitere offene Einträge. In Europa sind seine Gegenstücke (EP 1 465 158, EP 1 748 425) und die älteren DVSI-Patente nach 20 Jahren abgelaufen, spätestens am 26.03.2024; eine Suche in DVSIs europäischen Patenten und Anmeldungen (28.10.2026) fand kein geltendes erteiltes Patent, dessen Verfahren dieses Plugin nutzt, es sind aber Anmeldungen offen, die noch erteilt werden können. Weder dieses Plugin noch die MIT-Lizenz von xombe noch die GPL geben eine Patentlizenz. Ob und wo du es baust und nutzt, entscheidest du; das hier ist keine Rechtsberatung. Deshalb gehört das Plugin nicht zu urfd-ng: dessen Setup und Builds nehmen es nur, wenn du es selbst nach `tcd/plugins/` klonst, und es ist aus, solange du es nicht lädst.

Zum direkten Transcodieren: DVSI hatte das Umsetzen zwischen MBE-Vocodern auf Ebene der Parameter patentiert, als „Voice transcoder“ (US 7,634,399, dazu die Teilanmeldung US 7,957,963) und in der Familie „Interoperable vocoder“ (US 7,970,606, US 8,315,860, EP 1 420 390 mit DE 603 16 396, CA 2,447,735, JP 4,166,673). Laut Google Patents (abgerufen am 09.11.2026) sind alle abgelaufen, US 7,634,399 am 07.11.2025 und EP 1 420 390 am 07.11.2023. Neuere Anmeldungen von DVSI, die die Suche fand, betreffen nach ihrem Titel anderes (Tonerkennung, Fehlerkorrektur). Der Transcoder von xombe nutzt den Quantisierer von AMBE+2, für den US 8,359,197 oben weiter gilt. Auch das ist eine Recherche, keine vollständige Suche und keine Rechtsauskunft; der Status bei Google Patents ist keine amtliche Auskunft.

## Verzögerung des Encoders

Der Encoder von xombe schaut voraus: Er verfolgt die Tonhöhe eines Frames über die zwei Frames danach, bei D-Star für seine Tonregeln noch einen weiter. Der Frame, den er ausgibt, gehört deshalb zum Audio **3 Frames (60 ms) vorher bei DMR und 4 Frames (80 ms) bei D-Star**. Abschalten lässt sich das nicht.

Das Plugin teilt das tcd mit (`encode_delay`, Plugin-API 6), und tcd gleicht es aus: Es hält die Pakete eines solchen Streams zurück, bis ihre Frames aus dem Encoder kommen, verwirft dessen erste Frames (Füller) und füttert ihn nach dem letzten Frame eines Durchgangs mit Stille, bis jeder Frame heraus ist. So geht jeder Frame in seinem eigenen Paket hinaus, und am Ende wird nichts abgeschnitten; ein Stream, den dieses Plugin aus Audio kodiert, ist 60 bzw. 80 ms später als mit einem DVSI-Stick oder mbelib-neo. Das betrifft D-Star und DMR, die aus Audio kodiert werden (FM, M17, P25, und D-Star <-> DMR mit `Transcode = audio`); Dekodieren und direktes Transcodieren haben keine Verzögerung.

Werden D-Star und DMR beide aus Audio kodiert, geht ein Paket hinaus, sobald beide Frames da sind, also 80 ms später. Ein Durchgang, dessen letzter Frame verloren ging: 400 ms nach seinem letzten Frame leert tcd den Encoder in die Pakete, die es noch hält, und schickt sie, lange bevor urfd den Stream beendet (1,6 s).

## Bauen

Braucht einen C++-Compiler, `make`, `cmake` (3.13 oder neuer), `tar`, `xz`, `curl` oder `wget` sowie `sha256sum` oder `shasum` (Debian, Ubuntu, Raspberry Pi OS; x86_64, arm64, armhf; auch macOS baut es).

```bash
git clone https://github.com/jcmerg/tcd-xombe-plugin.git
cd tcd-xombe-plugin
./build-xombe.sh             # lädt das Release von xombe (gegen seine SHA-256 geprüft) und baut es hier
make
make check                   # lädt das Plugin wie tcd und lässt jeden Codec laufen
sudo make install            # /usr/local/lib/tcd/xombe_codec.so
```

Oder dieses Repository nach `tcd/plugins/xombe` des urfd-ng-Klons klonen: Das tcd-Docker-Image und `tcd/build.sh` bauen und installieren es dann mit tcd, `setup.sh update` holt es auf den neuen Stand (siehe „Codec-Plugins“ und „tcd in Docker“ in [tcd/README.de.md](https://github.com/jcmerg/urfd-ng/blob/main/tcd/README.de.md#codec-plugins)).

Build-Optionen: `CXXFLAGS`, `CPPFLAGS` und `LDFLAGS` aus der Umgebung werden übernommen (Standard `-O2`), `make WERROR=1` macht Warnungen zu Fehlern, `make DESTDIR=… install` installiert in ein Staging-Verzeichnis. xombe wird statisch gelinkt, exportiert wird nur `tcd_codec_plugin`.

Das Plugin ist auf genau ein Release von xombe festgelegt (`VER=` und `SUM=` in `build-xombe.sh`). Für ein neueres beide setzen (`SUM` ist die Zeile von `xombe-<version>.tar.xz` in `SHA256SUMS` des Releases), `make check` laufen lassen und im `CHANGELOG.md` von xombe nach Änderungen am Frame-Format oder an der Verzögerung des Encoders schauen.

Zum Testen von Hand hat urfd-ng `tcd/tools/` (`make` dort): `./codectest /usr/local/lib/tcd/xombe_codec.so dmr|dstar ein.raw aus.frames aus.raw` kodiert und dekodiert 8-kHz-s16le-PCM, mit der Verzögerung ausgeglichen wie in tcd, und gibt die Zeit pro Frame aus; mit zwei Codecs (`dstar:dmr`) transcodiert es direkt.

## Benutzen

In `/usr/local/etc/tcd.ini` (tcd in Docker: `$URFD_DATA/tcd/tcd.ini`), dann tcd neu starten:

```ini
CodecPlugin = op25           # die eigenen Vocoder von tcd: diese zwei Zeilen behalten
CodecPlugin = codec2
CodecPlugin = /usr/local/lib/tcd/xombe_codec.so
```

- **Kein AMBE-Stick**: tcd macht D-Star und DMR in Software, für beliebig viele `Modules`.
- **Ein Stick**: Der Stick macht D-Star, das Plugin DMR/YSF.
- **Zwei Sticks**: Die Sticks übernehmen die ersten Module aus `Modules`, das Plugin den Rest.
- `CodecDStar = xombe` / `CodecDMR = xombe` legen einen Codec von Anfang an in Software, auch wo ein Stick ihn könnte. Das Web-Dashboard von tcd schaltet zur Laufzeit zwischen Sticks und Plugins um, für neue Streams.
- **Direkt transcodieren** (`Transcode = direct`, der Standard von tcd): Ein Stream, der als D-Star hereinkommt und als DMR/YSF hinausgeht oder umgekehrt, beide über dieses Plugin, läuft durch den Transcoder von xombe: FEC, Fehlerregel und Verschleierung der Quelle, dann ihre Parameter für das Ziel neu quantisiert. Töne (DTMF und Einzeltöne) bleiben Töne, Stille bleibt Stille. Der Gain von tcd (AGC, Ausgangspegel) geht in den Gain-Index des Frames.
- Sind mbelib-neo oder libradiocodec auch geladen, nimmt jedes Modul das Plugin, das seine `Codec*`-Zeile oder das Dashboard wählt; direkt transcodiert wird nur innerhalb eines Plugins.

## Qualität

PESQ (Schmalband) gegen das Original auf den drei Sprachproben der e2e-Suite von urfd-ng (`tests/e2e/fixtures/`: en_male, en_female, de_female), kodiert und dekodiert mit `codectest`:

| | DMR | D-Star | DMR -> D-Star direkt | D-Star -> DMR direkt |
|---|---|---|---|---|
| xombe 0.1.0 | 3,01 / 3,21 / 2,97 | 2,89 / 3,00 / 2,88 | 2,90 / 3,01 / 2,86 | 2,71 / 2,93 / 2,74 |
| mbelib-neo-Plugin 1.3.4 | 2,89 / 3,09 / 2,75 | 2,97 / 3,15 / 2,80 | 2,84 / 3,07 / 2,73 | 2,75 / 2,93 / 2,62 |

Geschwindigkeit auf einem Mac mit Apple-M-Chip: etwa 0,06 ms zum Kodieren und unter 0,01 ms zum Dekodieren eines 20-ms-Frames, Transcodieren unter 0,01 ms.

## e2e-Tests

`tests/e2e/` nimmt an der End-to-End-Suite von urfd-ng teil (dort `tests/e2e/`, siehe deren README), wenn dieses Repository nach `tcd/plugins/xombe` geklont ist: tcd-a und tcd-b laden das Plugin für D-Star und DMR, die AMBE-Tests der Suite laufen also darauf, mit den PESQ-Untergrenzen aus `tests/e2e/floors.py`. Eigene Gruppe:

- `xombe-delay`: M17 nach D-Star und DMR über den Encoder des Plugins: Jeder Frame kommt an, am Ende wird nichts abgeschnitten, das Audio liegt richtig

```bash
cd tests/e2e                                  # im urfd-ng-Checkout
./run_all.sh xombe-delay                      # die Gruppe des Plugins
E2E_CODEC=xombe ./run_all.sh -p -q            # die ganze Suite mit diesem Plugin als AMBE-Codec
```

## Dateien

- `xombe_plugin.cpp`: das Plugin
- `CodecPlugin.h`: eine Kopie der Plugin-Schnittstelle von tcd (`make check` vergleicht sie in `tcd/plugins/`); `make TCD=/pfad/zu/urfd-ng/tcd` nimmt stattdessen die eines Checkouts
- `build-xombe.sh`: holt und baut xombe
- `plugin.map`: die Exportliste (Linux), `tests/`: die Tests von `make check`, `tests/e2e/`: die der e2e-Suite von urfd-ng

## Lizenz

GNU General Public License v3 oder neuer, siehe [LICENSE](LICENSE). xombe steht unter der MIT-Lizenz, siehe sein Repository; `build-xombe.sh` legt seine Lizenz neben die Library.
