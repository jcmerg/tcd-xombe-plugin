// SPDX-License-Identifier: GPL-3.0-or-later
//
// smoke -- loads the plugin as tcd does and runs each codec (make check)
//
//   tests/smoke ./xombe_codec.so
//
// It checks what tcd refuses a plugin for (api, name, the frame formats of its
// table), that only tcd_codec_plugin is exported, the encoder delay it reports
// (the first frames of a transmission are the codec's silence frame), that
// each codec encodes and decodes a tone to something audible without bit
// errors, that a flipped bit is counted, that a garbled DMR frame comes out
// as a repeat and the silence frames as silence, that transcode codes D-Star
// and DMR into each other at the level of the audio path and changes it by
// the gain asked for, and that DTMF stays tone frames through transcode.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <dlfcn.h>

#include "CodecPlugin.h"

static int s_Failed = 0;

static void Check(bool ok, const char *what, const char *codec)
{
	if (!ok)
	{
		std::fprintf(stderr, "FAIL %s: %s\n", codec, what);
		s_Failed++;
	}
}

struct SCodec
{
	uint32_t codec;
	const char *name;
	uint32_t delay;	// what encode_delay must say
	uint8_t silence[9];
};

static const SCodec s_Codecs[] = {
	{ TCD_CODEC_DSTAR, "dstar", 4, { 0x9E, 0x8D, 0x32, 0x88, 0x26, 0x1A, 0x3F, 0x61, 0xE8 } },
	{ TCD_CODEC_DMR, "dmr", 3, { 0xB9, 0xE8, 0x81, 0x52, 0x61, 0x73, 0x00, 0x2A, 0x6B } },
};

static void Roundtrip(const tcd_codec_plugin *p, const SCodec &c)
{
	uint32_t bytes = 0, samples = 0;
	Check(p->frame_format(c.codec, &bytes, &samples) == 0, "frame_format", c.name);
	Check(bytes == 9 && samples == 160, "the frame format is not tcd's", c.name);
	Check(p->encode_delay(c.codec) == c.delay, "encode_delay", c.name);

	void *enc = p->open(c.codec);
	void *dec = p->open(c.codec);
	Check(enc && dec, "open", c.name);
	if (!enc || !dec)
		return;
	p->start(enc);
	p->start(dec);

	// 440 Hz: the encoder's first frames are fillers, then the decoder gives it back
	std::vector<int16_t> pcm(160), out(160);
	uint8_t frame[9];
	double energy = 0;
	for (int n = 0, t = 0; n < 30; n++)
	{
		for (auto &s : pcm)
			s = int16_t(8000 * std::sin(2 * M_PI * 440 * t++ / 8000));
		Check(p->encode(enc, pcm.data(), frame) == 0, "encode", c.name);
		if (n < int(c.delay))
			Check(std::memcmp(frame, c.silence, 9) == 0, "a filler frame is not the silence frame", c.name);
		tcd_frame_info info{ -1, 0xffffffffu };
		Check(p->decode_info(dec, frame, out.data(), &info) == 0, "decode_info", c.name);
		Check(info.errors == 0, "bit errors in an encoded frame", c.name);
		Check((info.flags & (TCD_FRAME_REPEAT | TCD_FRAME_MUTE)) == 0, "an encoded frame repeated or muted", c.name);
		if (n >= 10)
			for (auto s : out)
				energy += double(s) * s;
	}
	Check(energy / (20.0 * 160) > 1e5, "the decoded tone is (almost) silent", c.name);
	Check(p->decode(dec, frame, out.data()) == 0, "decode", c.name);

	// one flipped bit: the FEC corrects and counts it
	frame[0] ^= 0x80;
	tcd_frame_info info{ 0, 0 };
	Check(p->decode_info(dec, frame, out.data(), &info) == 0, "decode_info of a frame with a bit error", c.name);
	Check(info.errors > 0, "a flipped bit is not counted", c.name);

	// too many bit errors for the FEC: the decoder repeats the last frame
	if (c.codec == TCD_CODEC_DMR)
	{
		std::memset(frame, 0xff, 9);
		info = tcd_frame_info{ 0, 0 };
		Check(p->decode_info(dec, frame, out.data(), &info) == 0, "decode_info of a garbled frame", c.name);
		Check(info.errors > 0 && (info.flags & TCD_FRAME_REPEAT), "a garbled frame is no repeat", c.name);
	}

	// the silence frame
	p->start(dec);
	info = tcd_frame_info{ 0, 0 };
	Check(p->decode_info(dec, c.silence, out.data(), &info) == 0 && (info.flags & TCD_FRAME_SILENCE), "the silence frame is not decoded as silence", c.name);

	p->close(enc);
	p->close(dec);
}

// a vowel: harmonics of 180 Hz under three formants
static void Vowel(std::vector<int16_t> &pcm, int &t)
{
	for (auto &s : pcm)
	{
		double v = 0;
		for (int k = 1; k * 180.0 < 3800; k++)
		{
			const double f = k * 180.0;
			const double env = 1 / (1 + std::pow((f - 600) / 250, 2)) + 0.5 / (1 + std::pow((f - 1400) / 300, 2))
				+ 0.25 / (1 + std::pow((f - 2600) / 400, 2));
			v += env * std::sin(2 * M_PI * f * t / 8000 + k * k * 0.3);
		}
		t++;
		s = int16_t(3000 * v);
	}
}

// the energy per sample of the vowel coded with codec a, decoded, coded with
// codec b (transcode, or encode of the decoded audio as tcd's audio path) and
// decoded, frames 20..39
static double Through(const tcd_codec_plugin *p, const SCodec &a, const SCodec &b, bool transcode, float gain_db)
{
	const std::string name = std::string(a.name) + "->" + b.name;
	void *enc = p->open(a.codec), *dec = p->open(a.codec), *tc = p->open(b.codec), *out = p->open(b.codec);
	Check(enc && dec && tc && out, "open", name.c_str());
	double energy = 0;
	if (enc && dec && tc && out)
	{
		for (void *s : { enc, dec, tc, out })
			p->start(s);
		std::vector<int16_t> pcm(160);
		uint8_t fa[9], fb[9];
		for (int n = 0, t = 0; n < 40; n++)
		{
			Vowel(pcm, t);
			Check(p->encode(enc, pcm.data(), fa) == 0, "encode", name.c_str());
			Check(p->decode(dec, fa, pcm.data()) == 0, "decode", name.c_str());
			if (transcode)
				Check(p->transcode(dec, tc, gain_db, fb) == 0, "transcode", name.c_str());
			else
				Check(p->encode(tc, pcm.data(), fb) == 0, "encode", name.c_str());
			tcd_frame_info info{ -1, 0xffffffffu };
			Check(p->decode_info(out, fb, pcm.data(), &info) == 0, "decode_info", name.c_str());
			Check(info.errors == 0, "bit errors in a transcoded frame", name.c_str());
			Check((info.flags & (TCD_FRAME_REPEAT | TCD_FRAME_MUTE)) == 0, "a transcoded frame repeated or muted", name.c_str());
			if (n >= 20)
				for (auto s : pcm)
					energy += double(s) * s;
		}
	}
	for (void *s : { enc, dec, tc, out })
		if (s)
			p->close(s);
	return energy / (20.0 * 160);
}

// DTMF 1 (697 + 1209 Hz) coded with a, transcoded into b: the tone frames a
// sent and b decoded
static void Tones(const tcd_codec_plugin *p, const SCodec &a, const SCodec &b)
{
	const std::string name = std::string(a.name) + "->" + b.name + " DTMF";
	void *enc = p->open(a.codec), *dec = p->open(a.codec), *tc = p->open(b.codec), *out = p->open(b.codec);
	Check(enc && dec && tc && out, "open", name.c_str());
	int sent = 0, kept = 0;
	if (enc && dec && tc && out)
	{
		for (void *s : { enc, dec, tc, out })
			p->start(s);
		std::vector<int16_t> pcm(160);
		uint8_t fa[9], fb[9];
		for (int n = 0, t = 0; n < 40; n++)
		{
			for (auto &s : pcm)
			{
				s = int16_t(5000 * (std::sin(2 * M_PI * 697 * t / 8000) + std::sin(2 * M_PI * 1209 * t / 8000)));
				t++;
			}
			Check(p->encode(enc, pcm.data(), fa) == 0, "encode", name.c_str());
			tcd_frame_info ia{ 0, 0 }, ib{ 0, 0 };
			Check(p->decode_info(dec, fa, pcm.data(), &ia) == 0, "decode_info", name.c_str());
			Check(p->transcode(dec, tc, 0.0f, fb) == 0, "transcode", name.c_str());
			Check(p->decode_info(out, fb, pcm.data(), &ib) == 0, "decode_info", name.c_str());
			sent += (ia.flags & TCD_FRAME_TONE) != 0;
			kept += (ib.flags & TCD_FRAME_TONE) != 0;
		}
	}
	for (void *s : { enc, dec, tc, out })
		if (s)
			p->close(s);
	Check(sent >= 25, "the source sends no tone frames", name.c_str());
	Check(kept >= sent - 2, "tone frames do not stay tone frames", name.c_str());
}

static void Transcode(const tcd_codec_plugin *p)
{
	for (const auto &a : s_Codecs)
	{
		for (const auto &b : s_Codecs)
		{
			if (a.codec == b.codec)
				continue;
			const std::string name = std::string(a.name) + "->" + b.name;
			const double audio = Through(p, a, b, false, 0.0f);
			const double direct = Through(p, a, b, true, 0.0f);
			const double db = 10 * std::log10(direct / audio);
			const double up = 10 * std::log10(Through(p, a, b, true, 6.0f) / direct);
			const double down = 10 * std::log10(Through(p, a, b, true, -12.0f) / direct);
			std::printf("transcode %-10s %+5.1f dB against the audio path, +6 dB gives %+5.1f, -12 dB %+5.1f\n", name.c_str(), db, up, down);
			Check(std::fabs(db) < 3.0, "the transcoded level is 3 dB or more off the audio path's", name.c_str());
			Check(std::fabs(up - 6.0) < 2.0, "gain +6 dB is not +6 dB", name.c_str());
			Check(std::fabs(down + 12.0) < 2.0, "gain -12 dB is not -12 dB", name.c_str());
			Tones(p, a, b);
		}
		// the same codec is not transcoded
		void *dec = p->open(a.codec), *enc = p->open(a.codec);
		uint8_t f[9];
		if (dec && enc)
			Check(p->transcode(dec, enc, 0.0f, f) != 0, "transcode into its own codec", a.name);
		for (void *s : { dec, enc })
			if (s)
				p->close(s);
	}
}

int main(int argc, char **argv)
{
	if (argc != 2)
	{
		std::fprintf(stderr, "usage: %s <plugin.so>\n", argv[0]);
		return 2;
	}
	void *so = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
	if (!so)
	{
		std::fprintf(stderr, "FAIL dlopen: %s\n", dlerror());
		return 1;
	}
	auto get = reinterpret_cast<tcd_codec_plugin_func>(dlsym(so, "tcd_codec_plugin"));
	const tcd_codec_plugin *p = get ? get() : nullptr;
	if (!p)
	{
		std::fprintf(stderr, "FAIL tcd_codec_plugin: %s\n", get ? "NULL" : dlerror());
		return 1;
	}
	// xombe's own symbols stay inside the plugin
	Check(!dlsym(so, "xombe_version") && !dlsym(so, "xombe_enc_frame"), "xombe's symbols are exported", "plugin");

	Check(p->api >= TCD_CODEC_API_MIN && p->api <= TCD_CODEC_API, "api", "plugin");
	Check(p->name && std::strcmp(p->name, "xombe") == 0, "name", "plugin");
	Check(p->codecs == (TCD_CODEC_DSTAR | TCD_CODEC_DMR), "codecs", "plugin");
	Check(p->init && p->open && p->close && p->encode && p->decode, "a required function is NULL", "plugin");
	Check(p->start && p->decode_info && p->frame_format, "start, decode_info or frame_format is NULL", "plugin");
	Check(p->api == 6 && p->transcode && p->encode_delay, "no transcode or encode_delay (api 6)", "plugin");
	Check(p->flags & TCD_PLUGIN_CONCURRENT, "not TCD_PLUGIN_CONCURRENT (api 5)", "plugin");
	if (s_Failed)
		return 1;
	Check(p->init() == 0, "init", "plugin");

	for (const auto &c : s_Codecs)
		Roundtrip(p, c);
	Transcode(p);
	uint32_t bytes, samples;
	Check(p->open(TCD_CODEC_P25) == nullptr, "open of P25", "plugin");
	Check(p->frame_format(TCD_CODEC_P25, &bytes, &samples) != 0, "frame_format of P25", "plugin");
	Check(p->encode_delay(TCD_CODEC_P25) == 0, "encode_delay of P25", "plugin");

	if (p->shutdown)
		p->shutdown();
	if (s_Failed)
	{
		std::fprintf(stderr, "%d check(s) failed\n", s_Failed);
		return 1;
	}
	std::printf("%s: %s, all checks passed\n", argv[1], p->description);
	return 0;
}
