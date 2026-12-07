# tcd-xombe-plugin

**English** | [Deutsch](README.de.md)

A codec plugin for **tcd**, the transcoder of [urfd-ng](https://github.com/jcmerg/urfd-ng), built on [xombe](https://github.com/x0rro/xombe). It encodes and decodes in software:

- D-Star (AMBE 3600x2400)
- DMR, YSF and NXDN (AMBE+2 3600x2450)

With it, tcd transcodes without DVSI hardware, or more modules than the AMBE sticks have channels. Between D-Star and DMR/YSF it also transcodes directly (`Transcode = direct`), with xombe's own transcoder: the outgoing frame is made from the vocoder parameters of the incoming one, without decoding to audio and encoding again. P25 and M17 stay on tcd's own vocoders (OP25, Codec2): xombe has no IMBE.

**Requirement**: urfd-ng 4.46.1 or later (its `tcd/`): the plugin is built for codec plugin API 6, which tells tcd about the encoder delay (below). An older tcd refuses to load it. The release notes are on the [releases page](https://github.com/jcmerg/tcd-xombe-plugin/releases).

## Patent notice

**Read this before you build or use it.** Software implementations of AMBE and AMBE+2 may implicate patents. xombe's own README says so too: patents on methods used in its code may still be in force in some jurisdictions. mbelib-neo's [patent research record](https://github.com/arancormonk/mbelib-neo/blob/main/legal/patents.md) lists US 8,359,197 (AMBE+2 half rate) as active, with a projected expiry of 2028-05-20, and further open records. In Europe its counterparts (EP 1 465 158, EP 1 748 425) and DVSI's older patents ran out after 20 years, by 2024-03-26 at the latest; a search of DVSI's European patents and applications (2026-10-28) found no granted patent in force whose method this plugin uses, but applications are pending and can still be granted. No patent license is given or implied by this plugin, by xombe's MIT license or by the GPL. Whether to build and use it, and where, is your decision; this is no legal advice. This plugin is therefore not part of urfd-ng: its setup and builds take it only when you clone it into `tcd/plugins/` yourself, and it is off unless you load it.

On direct transcoding: DVSI patented converting between MBE vocoders at the parameter level, as "Voice transcoder" (US 7,634,399, with its divisional US 7,957,963) and in the "Interoperable vocoder" family (US 7,970,606, US 8,315,860, EP 1 420 390 with DE 603 16 396, CA 2,447,735, JP 4,166,673). According to Google Patents (retrieved 2026-11-09) all of them have expired, US 7,634,399 on 2025-11-07 and EP 1 420 390 on 2023-11-07. Newer DVSI applications the search found are, by their titles, about other things (tone detection, error correction). xombe's transcoder uses the AMBE+2 quantizer, for which US 8,359,197 above still applies. This too is research, not a complete search and not legal advice; Google Patents' status is not an official register.

## Encoder delay

xombe's encoder looks ahead: it tracks the pitch of a frame over the two frames after it, and for D-Star one more for its tone rules. So the frame it encodes is that of the audio **3 frames (60 ms) earlier for DMR and 4 frames (80 ms) for D-Star**. This cannot be switched off.

The plugin tells tcd (`encode_delay`, plugin API 6), and tcd compensates: it holds the packets of such a stream until their frames come out of the encoder, drops the encoder's first frames (fillers) and, after the last frame of a transmission, feeds the encoder silence until every frame is out. So every frame goes out in its own packet and nothing is cut off at the end; the stream that is encoded from audio by this plugin is 60 or 80 ms later than it would be with a DVSI stick or mbelib-neo. That concerns D-Star and DMR coded from audio (FM, M17, P25, and D-Star <-> DMR with `Transcode = audio`); decoding and direct transcoding have no delay.

When D-Star and DMR are both encoded from audio, a packet goes out once both frames are there, so 80 ms later. A transmission whose last frame got lost: 400 ms after its last frame tcd drains the encoder into the packets it still holds and sends them, well before urfd ends the stream (1.6 s).

## Build

Needs a C++ compiler, `make`, `cmake` (3.13 or later), `tar`, `xz`, `curl` or `wget`, and `sha256sum` or `shasum` (Debian, Ubuntu, Raspberry Pi OS; x86_64, arm64, armhf; macOS builds it too).

```bash
git clone https://github.com/jcmerg/tcd-xombe-plugin.git
cd tcd-xombe-plugin
./build-xombe.sh             # downloads xombe's release (checked against its SHA-256) and builds it here
make
make check                   # loads the plugin as tcd does and runs each codec
sudo make install            # /usr/local/lib/tcd/xombe_codec.so
```

Or clone this repository into `tcd/plugins/xombe` of the urfd-ng checkout: the tcd Docker image and `tcd/build.sh` then build and install it with tcd, and `setup.sh update` pulls it (see "Codec plugins" and "tcd in Docker" in [tcd/README.md](https://github.com/jcmerg/urfd-ng/blob/main/tcd/README.md#codec-plugins)).

Build options: `CXXFLAGS`, `CPPFLAGS` and `LDFLAGS` from the environment are taken (default `-O2`), `make WERROR=1` makes warnings errors, `make DESTDIR=… install` installs into a staging directory. xombe is linked statically and only `tcd_codec_plugin` is exported.

The plugin is pinned to exactly one xombe release (`VER=` and `SUM=` in `build-xombe.sh`). For a newer one set both (`SUM` is the line of `xombe-<version>.tar.xz` in the release's `SHA256SUMS`), run `make check`, and read xombe's `CHANGELOG.md` for changes of the frame format or the encoder delay.

To test it by hand, urfd-ng has `tcd/tools/` (`make` there): `./codectest /usr/local/lib/tcd/xombe_codec.so dmr|dstar in.raw out.frames out.raw` encodes and decodes 8 kHz s16le PCM, with the delay compensated as tcd does, and prints the time per frame; with two codecs (`dstar:dmr`) it transcodes directly.

## Use

In `/usr/local/etc/tcd.ini` (tcd in Docker: `$URFD_DATA/tcd/tcd.ini`), then restart tcd:

```ini
CodecPlugin = op25           # tcd's own vocoders: keep these two lines
CodecPlugin = codec2
CodecPlugin = /usr/local/lib/tcd/xombe_codec.so
```

- **No AMBE stick**: tcd runs D-Star and DMR in software, for any number of `Modules`.
- **One stick**: the stick does D-Star, the plugin DMR/YSF.
- **Two sticks**: the sticks do the first modules of `Modules`, the plugin the rest.
- `CodecDStar = xombe` / `CodecDMR = xombe` put a codec in software from the start even where a stick could do it. tcd's web dashboard switches between sticks and plugins at run time, for new streams.
- **Direct transcoding** (`Transcode = direct`, tcd's default): a stream that comes in as D-Star and goes out as DMR/YSF, or the other way round, both through this plugin, goes through xombe's transcoder: the source's FEC, error rule and concealment, then its parameters requantized for the target. Tones (DTMF and single tones) stay tones, silence stays silence. tcd's gain (AGC, output gain) is applied in the frame's gain index.
- With mbelib-neo or libradiocodec loaded too, each module uses the plugin its `Codec*` line or the dashboard chooses; direct transcoding works within one plugin only.

## Quality

PESQ (narrow band) against the original on the three speech samples of urfd-ng's e2e suite (`tests/e2e/fixtures/`: en_male, en_female, de_female), encoded and decoded with `codectest`:

| | DMR | D-Star | DMR -> D-Star direct | D-Star -> DMR direct |
|---|---|---|---|---|
| xombe 0.1.0 | 3.01 / 3.21 / 2.97 | 2.89 / 3.00 / 2.88 | 2.90 / 3.01 / 2.86 | 2.71 / 2.93 / 2.74 |
| mbelib-neo plugin 1.3.4 | 2.89 / 3.09 / 2.75 | 2.97 / 3.15 / 2.80 | 2.84 / 3.07 / 2.73 | 2.75 / 2.93 / 2.62 |

Speed on an Apple M-series Mac: about 0.06 ms to encode and below 0.01 ms to decode a 20 ms frame, transcoding below 0.01 ms.

## e2e tests

`tests/e2e/` takes part in urfd-ng's end-to-end suite (its `tests/e2e/`, see the README there) when this repository is cloned into `tcd/plugins/xombe`: tcd-a and tcd-b load the plugin for D-Star and DMR, so the suite's AMBE tests run on it, with the PESQ floors of `tests/e2e/floors.py`. Its own group:

- `xombe-delay`: M17 into D-Star and DMR through the plugin's encoder: every frame arrives, none is cut off at the end, the audio lines up

```bash
cd tests/e2e                                  # in the urfd-ng checkout
./run_all.sh xombe-delay                      # the plugin's group
E2E_CODEC=xombe ./run_all.sh -p -q            # the whole suite with this plugin as the AMBE codec
```

## Files

- `xombe_plugin.cpp`: the plugin
- `CodecPlugin.h`: a copy of tcd's plugin interface (`make check` compares it in `tcd/plugins/`); `make TCD=/path/to/urfd-ng/tcd` uses the one of a checkout instead
- `build-xombe.sh`: fetches and builds xombe
- `plugin.map`: the export list (Linux), `tests/`: the tests of `make check`, `tests/e2e/`: those of urfd-ng's e2e suite

## License

GNU General Public License v3 or later, see [LICENSE](LICENSE). xombe is MIT licensed, see its repository; `build-xombe.sh` puts its license next to the library.
