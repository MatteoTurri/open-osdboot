/* osdsdrdrv: Sample banks, sequences and effect controls of the sound server. */

#ifndef SDR_SOUND_H
#define SDR_SOUND_H

#include <types.h>

void update_sound(void);
void init_sound(int mode);
void reset_sound(void);
short transfer_samples(u_char *src, u_int *header, u_int address);
short write_samples(u_char *src, u_char *dest, u_int size);
short read_samples(u_char *spu_src, u_char *iop_dest, u_int size);
short register_samples(u_int *header, u_int address);
void wait_transfer(void);
short release_samples(short bank);
short register_sequence(short bank, u_int *header);
short release_sequence(short id);
void set_effect_mode(short core, short mode);
void set_effect_depth(short core, short left, short right);
void set_effect_delay(short core, short delay);
void set_effect_feedback(short core, short feedback);
void set_tick_rate(short rate);
int voice_mask(short core);
void set_master_volume(short core, short left, short right);
short set_sequence_volume(short id, short volume);
int play_bgm(short id);
int control_bgm(short id, short mode, int release);
int set_tempo(short id, short tempo);
short get_tempo(short id);
short sequence_status(short id);
short bgm_channel_status(short id, short channel, short value);
void clear_samples(u_int size);
int play_sample(short bank, short sample);
int set_sample_volume(short bank, short volume);
void enable_effect(int core, int value);
void set_spdif(int mode);

#endif
