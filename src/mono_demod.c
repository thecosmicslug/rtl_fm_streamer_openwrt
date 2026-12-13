/*
 * Fixed-point mono FM demodulation.
 * Copyright (C) 2026 rtl_fm_streamer contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "mono_demod.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

void mono_demod_init(struct mono_demod *s, const float *iq_filter,
	const float *audio_filter, int audio_size, int input_rate, int output_rate,
	float deemphasis_lambda, float volume)
{
	int i;

	memset(s, 0, sizeof(*s));
	for (i = 0; i < 16; i++)
		s->iq_filter[i] = (int16_t)lrintf(iq_filter[i] * 32768.0f);
	for (i = 0; i < audio_size / 2; i++)
		s->audio_filter[i] = (int16_t)lrintf(audio_filter[i] * 32768.0f);
	s->audio_size = audio_size;
	s->input_rate = input_rate;
	s->output_rate = output_rate;
	s->deemphasis_alpha = (int)lrintf((1.0f - deemphasis_lambda) * 32768.0f);
	s->gain = (int)lrintf(volume * 6.28318530718f * 4096.0f);
}

static int phase_angle(int y, int x)
{
	int ay, angle;

	if (x == 0 && y == 0)
		return 0;
	ay = y < 0 ? -y : y;
	if (x >= 0)
		angle = 4096 - 4096 * (x - ay) / (x + ay);
	else
		angle = 12288 - 4096 * (x + ay) / (ay - x);
	return y < 0 ? -angle : angle;
}

static int demod_iq(struct mono_demod *s, int i, int q, int offset_tuning,
	int *angle, uint32_t *power)
{
	int k, x, y;
	i = 2 * i - 255;
	q = 2 * q - 255;
	if (!offset_tuning) {
		switch (s->iq_phase & 3) {
		case 1: x = -q; q = i; i = x; break;
		case 2: i = -i; q = -q; break;
		case 3: x = q; q = -i; i = x; break;
		}
	}
	s->iq_i[s->iq_pos] = i;
	s->iq_q[s->iq_pos] = q;
	s->iq_pos = (s->iq_pos + 1) & 31;
	if (++s->iq_phase < 8)
		return 0;
	s->iq_phase = 0;
	x = y = 0;
	for (k = 0; k < 16; k++) {
		int left = (s->iq_pos + k) & 31;
		int right = (s->iq_pos + 31 - k) & 31;
		x += (s->iq_i[left] + s->iq_i[right]) * s->iq_filter[k];
		y += (s->iq_q[left] + s->iq_q[right]) * s->iq_filter[k];
	}
	x /= 32768;
	y /= 32768;
	*power = (uint32_t)(x * x);
	*angle = phase_angle(s->previous_i * y - s->previous_q * x,
		s->previous_i * x + s->previous_q * y);
	s->previous_i = x;
	s->previous_q = y;
	return 1;
}

size_t mono_demod_process(struct mono_demod *s, const uint8_t *input,
	size_t length, int offset_tuning, int16_t *output, float *rms)
{
	size_t n, count = 0, iq_count = 0;
	uint64_t power = 0;

	for (n = 0; n + 1 < length; n += 2) {
		int k, angle, sample, filtered = 0;
		uint32_t iq_power;
		if (!demod_iq(s, input[n], input[n + 1], offset_tuning, &angle, &iq_power))
			continue;
		power += iq_power;
		iq_count++;
		s->audio_history[s->audio_pos] = (int16_t)angle;
		if (++s->audio_pos == s->audio_size)
			s->audio_pos = 0;
		s->resample_phase += s->output_rate;
		if (s->resample_phase < s->input_rate)
			continue;
		s->resample_phase -= s->input_rate;
		for (k = 0; k < s->audio_size / 2; k++) {
			int left = s->audio_pos + k;
			int right = s->audio_pos + s->audio_size - 1 - k;
			if (left >= s->audio_size) left -= s->audio_size;
			if (right >= s->audio_size) right -= s->audio_size;
			filtered += (s->audio_history[left] + s->audio_history[right]) *
				s->audio_filter[k];
		}
		sample = (filtered / 32768) * s->gain / 4096;
		s->deemphasis += (sample - s->deemphasis) * s->deemphasis_alpha / 32768;
		sample = s->deemphasis;
		if (sample > 32767) sample = 32767;
		if (sample < -32768) sample = -32768;
		output[count++] = (int16_t)sample;
	}
	*rms = iq_count ? (float)(sqrt((double)power / iq_count) / 256.0) : 0.0f;
	return count;
}

void stereo_demod_init(struct stereo_demod *s, const float *iq_filter,
	const float *audio_filter, int audio_size, int input_rate, int output_rate,
	float deemphasis_lambda, float volume)
{
	int i;
	memset(s, 0, sizeof(*s));
	mono_demod_init(&s->fm, iq_filter, audio_filter, audio_size, input_rate,
		output_rate, deemphasis_lambda, volume);
	for (i = 0; i < 1024; i++)
		s->sine[i] = (int16_t)lrint(16384.0 * sin(6.283185307179586 * i / 1024.0));
	s->phase_step = (uint32_t)llrint(19000.0 * 4294967296.0 / input_rate);
	s->frequency_limit = (int32_t)(500.0 * 4294967296.0 / input_rate);
}

static int16_t clip_sample(int value)
{
	if (value > 32767) value = 32767;
	if (value < -32768) value = -32768;
	return (int16_t)value;
}

size_t stereo_demod_process(struct stereo_demod *s, const uint8_t *input,
	size_t length, int offset_tuning, int16_t *output, float *rms)
{
	struct mono_demod *fm = &s->fm;
	size_t n, count = 0, iq_count = 0;
	uint64_t power = 0;

	for (n = 0; n + 1 < length; n += 2) {
		int angle, cos_pilot, sin_pilot, carrier, mixed, k;
		int sum = 0, difference = 0, left, right;
		uint32_t iq_power, index;

		if (!demod_iq(fm, input[n], input[n + 1], offset_tuning, &angle, &iq_power))
			continue;
		power += iq_power;
		iq_count++;
		index = s->phase >> 22;
		sin_pilot = s->sine[index];
		cos_pilot = s->sine[(index + 256) & 1023];
		s->pilot_i += (angle * cos_pilot - s->pilot_i) / 256;
		s->pilot_q += (angle * sin_pilot - s->pilot_q) / 256;
		/* Lock to the 19 kHz pilot; its doubled phase recovers the stereo carrier. */
		if (++s->pilot_count == 32) {
			int pi = s->pilot_i / 16384, pq = s->pilot_q / 16384;
			s->pilot_count = 0;
			if (abs(pi) + abs(pq) > 64) {
				int error = phase_angle(-pq, pi);
				s->phase += (uint32_t)(error * 8192);
				s->phase_adjust += error * 2;
				if (s->phase_adjust > s->frequency_limit) s->phase_adjust = s->frequency_limit;
				if (s->phase_adjust < -s->frequency_limit) s->phase_adjust = -s->frequency_limit;
				if (abs(error) < 3000) {
					if (s->pilot_lock < 32) s->pilot_lock++;
				} else {
					s->pilot_lock = 0;
				}
			} else {
				s->pilot_lock = 0;
			}
		}
		carrier = -s->sine[(s->phase >> 21) & 1023];
		mixed = clip_sample(angle * carrier / 8192);
		fm->audio_history[fm->audio_pos] = (int16_t)angle;
		s->difference_history[fm->audio_pos] = (int16_t)mixed;
		if (++fm->audio_pos == fm->audio_size) fm->audio_pos = 0;
		s->phase += s->phase_step + (uint32_t)s->phase_adjust;
		fm->resample_phase += fm->output_rate;
		if (fm->resample_phase < fm->input_rate) continue;
		fm->resample_phase -= fm->input_rate;
		for (k = 0; k < fm->audio_size / 2; k++) {
			int a = fm->audio_pos + k;
			int b = fm->audio_pos + fm->audio_size - 1 - k;
			int tap = fm->audio_filter[k] / 2;
			if (a >= fm->audio_size) a -= fm->audio_size;
			if (b >= fm->audio_size) b -= fm->audio_size;
			sum += (fm->audio_history[a] + fm->audio_history[b]) * tap;
			difference += (s->difference_history[a] + s->difference_history[b]) *
				tap;
		}
		sum /= 16384;
		difference = s->pilot_lock >= 32 ? difference / 16384 : 0;
		left = (sum + difference) * fm->gain / 4096;
		right = (sum - difference) * fm->gain / 4096;
		fm->deemphasis += (int)((int64_t)(left - fm->deemphasis) * fm->deemphasis_alpha / 32768);
		s->deemphasis_right += (int)((int64_t)(right - s->deemphasis_right) * fm->deemphasis_alpha / 32768);
		output[count++] = clip_sample(fm->deemphasis);
		output[count++] = clip_sample(s->deemphasis_right);
	}
	*rms = iq_count ? (float)(sqrt((double)power / iq_count) / 256.0) : 0.0f;
	return count;
}

void pcm_s16_to_le(int16_t *samples, size_t count)
{
	size_t i;
	uint8_t *bytes = (uint8_t *)samples;
	for (i = 0; i < count; i++) {
		uint16_t value = (uint16_t)samples[i];
		bytes[2 * i] = (uint8_t)value;
		bytes[2 * i + 1] = (uint8_t)(value >> 8);
	}
}
