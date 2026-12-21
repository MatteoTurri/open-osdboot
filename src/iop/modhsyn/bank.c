/* modhsyn: SCEI instrument bank loading and chunk validation. */

#include "hsyn.h"

#define NO_FOFST ((u_int)-1)

/* The four-character IDs are stored most significant character first in each word. */
int match_chunk(u_int vendor, u_int type, const char *vendor_name, const char *type_name)
{
	char *v = (char *)&vendor;
	char *t = (char *)&type;
	u_int i;

	for (i = 0; i < sizeof(vendor); i++) {
		if (v[i] != vendor_name[3 - i] || t[i] != type_name[3 - i])
			return 0;
	}
	return 1;
}

static inline void clear_bank(SoundBank *bank)
{
	bank->header = NULL;
	bank->programs = NULL;
	bank->sets = NULL;
	bank->samples = NULL;
	bank->vags = NULL;
	bank->setb = NULL;
	bank->body = NULL;
}

int sceHSyn_Load(sceCslCtx *context, u_int index, void *body, void *header, u_int slot)
{
	sceHSynEnv *env;
	SynthState *state;
	SoundBank *bank;
	const sceHardSynthVersionChunk *version;

	if (!context || slot >= HSYN_BANKS || (index = index * 2 + 1) >= context->buffGrp->buffNum)
		return sceHSynError;
	env = context->buffGrp->buffCtx[index].buff;
	state = SYNTH_STATE(env);
	version = header;
	if (env->waveType == sceHSynTypeTimbre)
		slot = 0;
	bank = &state->banks[slot];
	if (!body || !version) {
		clear_bank(bank);
	} else {
		bank->header = (const sceHardSynthHeaderChunk *)(version
		    + 1); /* NOTE: bug: missing chunks keep old pointers on reload. */
		if (bank->header->programChunkAddr != NO_FOFST)
			bank->programs =
			    (const sceHardSynthProgramChunk *)((u_char *)header + bank->header->programChunkAddr);
		if (bank->header->sampleSetChunkAddr != NO_FOFST)
			bank->sets =
			    (const sceHardSynthSampleSetChunk *)((u_char *)header + bank->header->sampleSetChunkAddr);
		if (bank->header->sampleChunkAddr != NO_FOFST)
			bank->samples =
			    (const sceHardSynthSampleChunk *)((u_char *)header + bank->header->sampleChunkAddr);
		if (bank->header->vagInfoChunkAddr != NO_FOFST)
			bank->vags =
			    (const sceHardSynthVagInfoChunk *)((u_char *)header + bank->header->vagInfoChunkAddr);
		if (version->versionMajor >= 2 && bank->header->seTimbreChunkAddr != NO_FOFST)
			bank->setb =
			    (const sceHardSynthSeTimbreChunk *)((u_char *)header + bank->header->seTimbreChunkAddr);

		if (!SCEI_CHUNK_IS(version, "Vers") || !SCEI_CHUNK_IS(bank->header, "Head")
		    || (bank->programs && !SCEI_CHUNK_IS(bank->programs, "Prog"))
		    || (bank->sets && !SCEI_CHUNK_IS(bank->sets, "Sset"))
		    || (bank->samples && !SCEI_CHUNK_IS(bank->samples, "Smpl"))
		    || (bank->vags && !SCEI_CHUNK_IS(bank->vags, "Vagi"))
		    || (bank->setb && !SCEI_CHUNK_IS(bank->setb, "Setb"))) {
			clear_bank(bank);
			return sceHSynError;
		}
		bank->body = body;
	}
	return sceHSynNoError;
}
