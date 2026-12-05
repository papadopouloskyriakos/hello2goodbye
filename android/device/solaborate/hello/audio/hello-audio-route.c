// SPDX-License-Identifier: Apache-2.0
/*
 * hello-audio-route: set the HELLO codec's capture route once at boot.
 *
 * AOSP's default audio HAL opens ALSA PCMs and sets volumes, but does not select mixer routes.
 * The HELLO's microphone front end feeds codec input IN2 (differential); its signal has to be
 * switched through the record mixers to the stereo ADC that the I2S interface carries. ALSA keeps
 * these settings until the next reboot, and the codec driver powers the path only while a capture
 * runs. Route verified 2026-12-03 (docs/logs/2026-12-03-microphone-clock.md).
 *
 * Usage: hello-audio-route [card-id]   (default card id: HELLO)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <tinyalsa/asoundlib.h>

#ifdef __ANDROID__
#include <android/log.h>
#define LOG_TAG "hello-audio-route"
#define logmsg(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#else
#define logmsg(...) (fprintf(stderr, __VA_ARGS__), fputc('\n', stderr))
#endif

struct setting {
	const char *name;
	const char *value;	/* enum text, or a number applied to every channel */
};

static const struct setting route[] = {
	/*
	 * IN2 boost: stock left it at 0 (about -87 dBFS in a recording). 1 (20 dB) since 2026-12-05,
	 * measured on a TV: at 4 (35 dB) the TV's sound came back 16-19 dB louder than it was played,
	 * so a call's far end clipped the microphone, which no echo canceller can undo. At 1 the echo
	 * is 11-13 dB lower; WebRTC's echo canceller, run on recordings at the same TV volume, removed
	 * 33 dB of echo at 1 and 23 dB at 4 (docs/logs/2026-12-05-echo.md). Apps raise a quiet voice
	 * digitally after their echo canceller.
	 */
	{ "IN2 Boost", "1" },
	{ "RECMIXL BST2 Switch", "1" },
	{ "RECMIXR BST2 Switch", "1" },
	{ "Stereo ADC1 Mux", "ADC" },
	{ "Stereo ADC MIXL ADC1 Switch", "1" },
	{ "Stereo ADC MIXR ADC1 Switch", "1" },
	{ "ADC Capture Switch", "1" },
	{ "ADC Capture Volume", "47" },		/* 0 dB */
};

static int find_card(const char *id)
{
	for (int card = 0; card < 32; card++) {
		char path[64], buf[64] = "";
		FILE *f;

		snprintf(path, sizeof(path), "/proc/asound/card%d/id", card);
		f = fopen(path, "r");
		if (!f)
			continue;
		if (fgets(buf, sizeof(buf), f))
			buf[strcspn(buf, "\n")] = 0;
		fclose(f);
		if (!strcmp(buf, id))
			return card;
	}
	return -1;
}

static int apply(struct mixer *m, const struct setting *s)
{
	struct mixer_ctl *ctl = mixer_get_ctl_by_name(m, s->name);
	char *end;
	long v;

	if (!ctl) {
		logmsg("missing control \"%s\"", s->name);
		return -1;
	}
	if (mixer_ctl_get_type(ctl) == MIXER_CTL_TYPE_ENUM)
		return mixer_ctl_set_enum_by_string(ctl, s->value);
	v = strtol(s->value, &end, 10);
	if (*end)
		return -1;
	for (unsigned int i = 0; i < mixer_ctl_get_num_values(ctl); i++)
		if (mixer_ctl_set_value(ctl, i, (int)v))
			return -1;
	return 0;
}

int main(int argc, char **argv)
{
	const char *id = argc > 1 ? argv[1] : "HELLO";
	struct mixer *m;
	int card, failed = 0;

	/* the sound card is built into the kernel, but wait briefly in case it probes late */
	for (int i = 0; (card = find_card(id)) < 0; i++) {
		if (i == 30) {
			logmsg("sound card \"%s\" not found", id);
			return 1;
		}
		sleep(1);
	}
	m = mixer_open(card);
	if (!m) {
		logmsg("cannot open the mixer of card %d", card);
		return 1;
	}
	for (size_t i = 0; i < sizeof(route) / sizeof(route[0]); i++) {
		if (apply(m, &route[i])) {
			logmsg("failed: \"%s\" = %s", route[i].name, route[i].value);
			failed++;
		}
	}
	mixer_close(m);
	logmsg("capture route on card %d (%s): %s", card, id, failed ? "INCOMPLETE" : "set");
	return failed ? 1 : 0;
}
