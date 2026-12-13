#ifndef MONO_DEMOD_H
#define MONO_DEMOD_H

#include <stddef.h>
#include <stdint.h>

struct mono_demod {
	int16_t iq_i[32], iq_q[32];
	int16_t iq_filter[16];
	int16_t audio_history[128], audio_filter[64];
	int iq_pos, iq_phase, audio_pos, audio_size;
	int previous_i, previous_q, resample_phase, deemphasis;
	int deemphasis_alpha, gain;
	int input_rate, output_rate;
};

struct stereo_demod {
	struct mono_demod fm;
	int16_t sine[1024];
	int16_t difference_history[128];
	int32_t pilot_i, pilot_q;
	int32_t phase_adjust, frequency_limit;
	uint32_t phase, phase_step;
	int pilot_count, pilot_lock;
	int deemphasis_right;
};

void mono_demod_init(struct mono_demod *state, const float *iq_filter,
	const float *audio_filter, int audio_size, int input_rate, int output_rate,
	float deemphasis_lambda, float volume);
size_t mono_demod_process(struct mono_demod *state, const uint8_t *input,
	size_t length, int offset_tuning, int16_t *output, float *rms);
void stereo_demod_init(struct stereo_demod *state, const float *iq_filter,
	const float *audio_filter, int audio_size, int input_rate, int output_rate,
	float deemphasis_lambda, float volume);
size_t stereo_demod_process(struct stereo_demod *state, const uint8_t *input,
	size_t length, int offset_tuning, int16_t *output, float *rms);
void pcm_s16_to_le(int16_t *samples, size_t count);

#endif
