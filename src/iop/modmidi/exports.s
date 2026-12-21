/* The library MODMIDI exports. */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	modmidi, 0x0104
	EXPORT		start
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		_retonly
	EXPORT		sceMidi_Init
	EXPORT		sceMidi_ATick
	EXPORT		sceMidi_Load
	EXPORT		sceMidi_SelectSong
	EXPORT		sceMidi_SongPlaySwitch
	EXPORT		sceMidi_SongSetVolume
	EXPORT		sceMidi_SongVolumeChange
	EXPORT		sceMidi_SongSetAbsoluteTempo
	EXPORT		sceMidi_SongSetRelativeTempo
	EXPORT		sceMidi_SongSetLocation
	EXPORT		sceMidi_SelectMidi
	EXPORT		sceMidi_MidiPlaySwitch
	EXPORT		sceMidi_MidiSetLocation
	EXPORT		sceMidi_MidiSetVolume
	EXPORT		sceMidi_MidiVolumeChange
	EXPORT		sceMidi_MidiSetAbsoluteTempo
	EXPORT		sceMidi_MidiGetAbsoluteTempo
	EXPORT		sceMidi_MidiSetRelativeTempo
	EXPORT		sceMidi_MidiGetRelativeTempo
	EXPORT_END

_retonly:
	jr	$31
	nop
