// SPDX-License-Identifier: GPL-3.0-or-later
//
// xombe -- a tcd codec plugin: D-Star AMBE and DMR AMBE+2 from xombe
// (https://github.com/x0rro/xombe), encoder, decoder and the transcoder
// between the two, in plain C, on any host
//
// xombe is MIT licensed; its own README notes that patents on methods it uses
// may still be in force in some jurisdictions, so it stays a plugin.
//
// Frames as tcd has them, and as xombe takes them: the 72-bit channel frame
// as sent, 9 bytes, FEC included (DMR's rate-33 frame, D-Star's voice frame).
//
// xombe's encoder looks two frames ahead (pitch tracking), D-Star one more
// (its tone rules): its output lags its input by 3 frames for DMR, 4 for
// D-Star. encode_delay (plugin API 6) tells tcd, which holds the packets of
// such a stream until their frames come and drains the encoder at the end.
//
// tcd.ini:  CodecPlugin = /usr/local/lib/tcd/xombe_codec.so
//           CodecDStar = xombe      (to use it for D-Star although a device could)
//           CodecDMR   = xombe      (the same for DMR/YSF)
//
// Licensed under the GNU General Public License v3 or later

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>

#include <xombe.h>

#include "CodecPlugin.h"

#define PLUGIN_VERSION "1.0.1"

#define STR_(x) #x
#define STR(x) STR_(x)
#define XOMBE_VERSION_STRING STR(XOMBE_VERSION_MAJOR) "." STR(XOMBE_VERSION_MINOR) "." STR(XOMBE_VERSION_PATCH)

static_assert(XOMBE_HAVE_ENCODER && XOMBE_HAVE_DSTAR, "xombe without its encoder or D-Star (build-xombe.sh builds both)");

// the frames xombe's encoder lags its input by: xombe.h
static constexpr uint32_t kDelayDMR = XOMBE_ENC_DELAY;
static constexpr uint32_t kDelayDStar = XOMBE_ENC_DSTAR_DELAY;

// The level of a frame, changed in its gain index b2: the decoder's gain is
// gamma = dg[b2] + rho * gamma of the frame before, in log2 units (6.02 dB).
// One gamma tracker for the frames as they came and one for them as they go
// out picks, frame by frame, the b2 that brings the outgoing gamma closest to
// the incoming one plus the gain; the rounding error is made up in the next
// frame (as tcd's AmbeGain.h does for DMR). Tables and bit positions are
// xombe's (src/tables, src/common/bits.c, src/dstar/fec.c).
static const float kDmrDg[32] = {
	-2.0f, -0.67f, 0.297941f, 0.663728f, 1.036829f, 1.438136f, 1.890077f, 2.22797f,
	2.478289f, 2.667544f, 2.793619f, 2.893261f, 3.02063f, 3.138586f, 3.237579f, 3.32257f,
	3.432367f, 3.571863f, 3.69665f, 3.814917f, 3.920932f, 4.022503f, 4.123569f, 4.228291f,
	4.370569f, 4.5437f, 4.707695f, 4.848879f, 5.056757f, 5.326468f, 5.777581f, 6.874496f,
};
static const float kDStarDg[64] = {
	-0.0606365502f, 0.100869834f, 0.371278554f, 0.512414396f, 1.10657966f, 1.23248231f,
	1.65990627f, 1.81187654f, 2.08208036f, 2.19614196f, 2.33876348f, 2.51255822f,
	2.61426997f, 2.76447749f, 2.91644406f, 3.07107472f, 3.25997853f, 3.3468554f,
	3.49040413f, 3.616642f, 3.77736187f, 3.91083026f, 4.05696201f, 4.198071f,
	4.40268612f, 4.53386736f, 4.69201231f, 4.83170986f, 5.02735472f, 5.13956928f,
	5.35110569f, 5.4939723f, 5.6819129f, 5.77016497f, 5.9070096f, 6.03524208f,
	6.15389013f, 6.29011011f, 6.44369507f, 6.56140327f, 6.70500326f, 6.83583403f,
	7.00220728f, 7.1164217f, 7.30390549f, 7.40693331f, 7.55518866f, 7.72283411f,
	7.90140676f, 8.02389908f, 8.1908989f, 8.36409664f, 8.5387373f, 8.70312405f,
	8.89608288f, 9.02334213f, 9.24797058f, 9.38251781f, 9.63836861f, 9.76825619f,
	10.0848188f, 10.1928482f, 10.6171074f, 10.7557335f,
};

struct SGainCodec
{
	const float *dg;
	int levels;
	float rho;
	uint8_t b0[7];	// voice bits of b0 and b2, most significant first
	uint8_t b2[6];
	int b2_width;
};
static const SGainCodec kDmrGain = { kDmrDg, 32, 0.5f, { 0, 1, 2, 3, 37, 38, 39 }, { 8, 9, 10, 11, 36 }, 5 };
static const SGainCodec kDStarGain = { kDStarDg, 64, 0.0f, { 0, 1, 2, 3, 4, 5, 47 }, { 6, 7, 8, 9, 41, 42 }, 6 };

// the silence frames gateways know by their bytes: they stay as they are
static const uint8_t kDmrSilence[9] = { 0xB9, 0xE8, 0x81, 0x52, 0x61, 0x73, 0x00, 0x2A, 0x6B };
static const uint8_t kDStarSilence[9] = { 0x9E, 0x8D, 0x32, 0x88, 0x26, 0x1A, 0x3F, 0x61, 0xE8 };

static int GetBit(const uint8_t *bits, int i) { return (bits[i >> 3] >> (7 - (i & 7))) & 1; }
static void PutBit(uint8_t *bits, int i, int b) { bits[i >> 3] = uint8_t(b ? (bits[i >> 3] | (0x80 >> (i & 7))) : (bits[i >> 3] & ~(0x80 >> (i & 7)))); }

struct SGainTrack
{
	float orig = 0.0f, mod = 0.0f, offset = 0.0f;
};

// change the decoded level of frame by gain_db (at most max_step_db from one
// frame to the next: at the bottom of DMR's table the steps are 6-8 dB, which
// would crackle on quiet frames); voice frames only, silence frames follow
static void Gain(bool dstar, SGainTrack &t, uint8_t *frame, float gain_db)
{
	const SGainCodec &g = dstar ? kDStarGain : kDmrGain;
	const uint8_t *silence = dstar ? kDStarSilence : kDmrSilence;
	xombe_fec fec;
	if (xombe_fec_init(&fec, dstar ? XOMBE_DSTAR : XOMBE_DMR) != 0)
		return;
	uint8_t bits[XOMBE_BITS_BYTES];
	xombe_fec_stats st;
	xombe_fec_decode(&fec, frame, bits, &st);
	if (st.eps0 >= 4)
		return;	// the first word the FEC cannot correct: its data is not known, the frame stays a bad one
	int b0 = 0, b2 = 0;
	for (int i = 0; i < 7; i++)
		b0 = (b0 << 1) | GetBit(bits, g.b0[i]);
	for (int i = 0; i < g.b2_width; i++)
		b2 = (b2 << 1) | GetBit(bits, g.b2[i]);
	// DMR: erasures (120..123) and tones (126, 127) carry no gain; D-Star: tones and fills from 125 on
	const bool voice = dstar ? b0 < 125 : (b0 < 120 || b0 == 124 || b0 == 125);
	if (!voice)
		return;
	t.orig = g.dg[b2] + g.rho * t.orig;
	if (0 == memcmp(frame, silence, 9))
	{
		t.mod = g.dg[b2] + g.rho * t.mod;
		t.offset = t.mod - t.orig;
		return;
	}
	const float step = 1.2f / 6.0206f;
	const float offset = std::clamp(gain_db / 6.0206f, t.offset - step, t.offset + step);
	const float want = t.orig + offset - g.rho * t.mod;
	int best = b2;
	for (int i = 0; i < g.levels; i++)
		if (std::fabs(g.dg[i] - want) < std::fabs(g.dg[best] - want))
			best = i;
	t.mod = g.dg[best] + g.rho * t.mod;
	t.offset = t.mod - t.orig;
	if (best == b2)
		return;
	for (int i = 0; i < g.b2_width; i++)
		PutBit(bits, g.b2[i], (best >> (g.b2_width - 1 - i)) & 1);
	xombe_fec_encode(dstar ? XOMBE_DSTAR : XOMBE_DMR, bits, frame);
}

// a stream: xombe's decoder, encoder and transcoder (from the decoder's codec
// of the stream into this one), the frame last decoded, the gain trackers
struct SStream
{
	uint32_t codec = 0;
	void *dec_mem = nullptr, *enc_mem = nullptr, *xc_mem = nullptr;
	xombe_dec *dec = nullptr;
	xombe_enc *enc = nullptr;
	xombe_xc *xc = nullptr;
	uint32_t xc_from = 0;	// the codec xc transcodes from, 0 before the first transcode of a transmission
	uint8_t last[XOMBE_FRAME_BYTES] = {};
	bool have_last = false;
	SGainTrack gain;
};

static enum xombe_codec Xombe(uint32_t codec) { return codec == TCD_CODEC_DSTAR ? XOMBE_DSTAR : XOMBE_DMR; }

static int Init(void)
{
	// the header and the library of one version (the plugin links it statically)
	return xombe_version() == XOMBE_VERSION ? 0 : 1;
}

static void Close(void *state)
{
	auto *st = static_cast<SStream *>(state);
	std::free(st->dec_mem);
	std::free(st->enc_mem);
	std::free(st->xc_mem);
	delete st;
}

// a new transmission: xombe's objects begin afresh by their init
static bool Reset(SStream *st)
{
	st->dec = xombe_dec_init(st->dec_mem, Xombe(st->codec));
	xombe_enc_cfg cfg;
	xombe_enc_cfg_default(&cfg);
	cfg.outputs = st->codec == TCD_CODEC_DSTAR ? XOMBE_ENC_DSTAR : XOMBE_ENC_DMR;
	st->enc = xombe_enc_init(st->enc_mem, &cfg);
	st->xc = nullptr;
	st->xc_from = 0;
	st->have_last = false;
	st->gain = SGainTrack();
	return st->dec && st->enc;
}

static void *Open(uint32_t codec)
{
	if (codec != TCD_CODEC_DSTAR && codec != TCD_CODEC_DMR)
		return nullptr;
	auto *st = new (std::nothrow) SStream;	// no exception through tcd's C interface
	if (!st)
		return nullptr;
	st->codec = codec;
	// malloc: aligned for any scalar type, as xombe wants its memory
	st->dec_mem = std::malloc(xombe_dec_size());
	st->enc_mem = std::malloc(xombe_enc_size());
	st->xc_mem = std::malloc(xombe_xc_size());
	if (!st->dec_mem || !st->enc_mem || !st->xc_mem || !Reset(st))
	{
		Close(st);
		return nullptr;
	}
	return st;
}

static void Start(void *state)
{
	Reset(static_cast<SStream *>(state));
}

// the frame of the pcm encode_delay calls before; the first frames of a
// transmission are the codec's silence frame (tcd drops them)
static int Encode(void *state, const int16_t *pcm, uint8_t *frame)
{
	auto *st = static_cast<SStream *>(state);
	std::memset(frame, 0, XOMBE_FRAME_BYTES);
	const bool dstar = st->codec == TCD_CODEC_DSTAR;
	return xombe_enc_frame(st->enc, pcm, nullptr, dstar ? nullptr : frame, dstar ? frame : nullptr) < 0 ? 1 : 0;
}

// decode, and say how the frame came out
static int DecodeInfo(void *state, const uint8_t *frame, int16_t *pcm, tcd_frame_info *info)
{
	auto *st = static_cast<SStream *>(state);
	*info = tcd_frame_info{ 0, 0 };
	if (xombe_dec_frame(st->dec, frame, 0, pcm) != 1)
	{
		st->have_last = false;
		return 1;
	}
	std::memcpy(st->last, frame, XOMBE_FRAME_BYTES);
	st->have_last = true;
	xombe_decision d;
	xombe_dec_decision_get(st->dec, &d);
	info->errors = std::max(d.e0, 0) + std::max(d.e1, 0);
	if (d.conceal == XOMBE_CONCEAL_REPEAT)
		info->flags |= TCD_FRAME_REPEAT;
	if (d.conceal == XOMBE_CONCEAL_MUTE)
		info->flags |= TCD_FRAME_MUTE;
	if (d.cls == XOMBE_CLASS_TONE)
		info->flags |= TCD_FRAME_TONE;
	if (d.cls == XOMBE_CLASS_SILENCE)
		info->flags |= TCD_FRAME_SILENCE;
	return 0;
}

static int Decode(void *state, const uint8_t *frame, int16_t *pcm)
{
	tcd_frame_info info;
	return DecodeInfo(state, frame, pcm, &info);
}

static int FrameFormat(uint32_t codec, uint32_t *bytes, uint32_t *samples)
{
	if (codec != TCD_CODEC_DSTAR && codec != TCD_CODEC_DMR)
		return 1;
	*bytes = XOMBE_FRAME_BYTES;
	*samples = 160;
	return 0;
}

// API 4: the frame the decoder state decoded last, coded for the encoder
// state's codec in xombe's parameter domain (its own FEC, error rule and
// concealment of the source, requantized for the target), its level changed
// in the bitstream; on an error the frame is all zero bytes and tcd encodes
// the audio
static int Transcode(void *decoder, void *encoder, float gain_db, uint8_t *frame)
{
	auto *dec = static_cast<SStream *>(decoder);
	auto *st = static_cast<SStream *>(encoder);
	std::memset(frame, 0, XOMBE_FRAME_BYTES);
	if (dec->codec == st->codec || !dec->have_last)
		return 1;
	if (st->xc_from != dec->codec)
	{
		st->xc = xombe_xc_init(st->xc_mem, Xombe(dec->codec));
		st->xc_from = st->xc ? dec->codec : 0;
		if (!st->xc)
			return 1;
	}
	if (xombe_xc_frame(st->xc, dec->last, 0, frame) != 1)
	{
		std::memset(frame, 0, XOMBE_FRAME_BYTES);
		return 1;
	}
	Gain(st->codec == TCD_CODEC_DSTAR, st->gain, frame, gain_db);
	return 0;
}

// API 6: the frames encode lags its input by
static uint32_t EncodeDelay(uint32_t codec)
{
	return codec == TCD_CODEC_DSTAR ? kDelayDStar : codec == TCD_CODEC_DMR ? kDelayDMR : 0;
}

// API 6: tcd 4.46.1 and later load it
static const tcd_codec_plugin s_Plugin = {
	6,
	"xombe",
	"plugin " PLUGIN_VERSION ": D-Star AMBE and DMR AMBE+2 from xombe " XOMBE_VERSION_STRING,
	TCD_CODEC_DSTAR | TCD_CODEC_DMR,
	nullptr,	// no options
	Init,
	nullptr,	// nothing to shut down
	Open,
	Close,
	Encode,
	Decode,
	Start,
	nullptr,	// nothing to do at the end: the next start resets
	DecodeInfo,
	FrameFormat,
	Transcode,
	// xombe has no globals, each state its own objects: tcd may code several streams at once
	TCD_PLUGIN_CONCURRENT,
	EncodeDelay,
};

// the plugin's only exported symbol (-fvisibility=hidden and the export list in the Makefile)
extern "C" __attribute__((visibility("default"))) const tcd_codec_plugin *tcd_codec_plugin(void)
{
	return &s_Plugin;
}
