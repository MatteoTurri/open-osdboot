/* The library MODHSYN exports. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	modhsyn, 0x0104
	EXPORT		start
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		sceHSyn_Init
	EXPORT		sceHSyn_ATick
	EXPORT		sceHSyn_Load
	EXPORT		sceHSyn_VoiceTrans
	EXPORT		sceHSyn_SetReservVoice
	EXPORT		sceHSyn_SetEffectAttr
	EXPORT		sceHSyn_SetVolume
	EXPORT		sceHSyn_GetVolume
	EXPORT		sceHSyn_AllNoteOff
	EXPORT		sceHSyn_AllSoundOff
	EXPORT		sceHSyn_ResetAllControler
	EXPORT		sceHSyn_SetVoiceStatBuffer
	EXPORT		sceHSyn_SetDebugInfoBuffer
	EXPORT		sceHSyn_GetChStat
	EXPORT		sceHSyn_SetOutputMode
	EXPORT		sceHSyn_SESetMaxVoices
	EXPORT		sceHSyn_SEAllNoteOff
	EXPORT		sceHSyn_SEAllSoundOff
	EXPORT		sceHSyn_SERetrieveVoiceNumberByID
	EXPORT		sceHSyn_MSGetVoiceStateByID
	EXPORT		sceHSyn_MSGetVoiceEnvelopeByID
	EXPORT		sceHSyn_SERetrieveAllSEMsgIDs
	EXPORT_END

_retonly:
	jr	$31
	nop
