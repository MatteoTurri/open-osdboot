/*
 * The library sio2man, which SIO2MAN exports. Its second half repeats the
 * first under the indices newer clients import, and adds the transfers of the
 * multitap, the remote control receiver and a further device, and the hooks of
 * the multitap.
 */

	.include "exports.inc"

	.set	noreorder
	.set	noat
	.text

	EXPORT_START	sio2man, 0x0203
	EXPORT		start
	EXPORT		_retonly
	EXPORT		shutdown
	EXPORT		_retonly
	EXPORT		sio2_ctrl_set
	EXPORT		sio2_ctrl_get
	EXPORT		sio2_stat6c_get
	EXPORT		sio2_portN_ctrl1_set
	EXPORT		sio2_portN_ctrl1_get
	EXPORT		sio2_portN_ctrl2_set
	EXPORT		sio2_portN_ctrl2_get
	EXPORT		sio2_stat70_get
	EXPORT		sio2_regN_set
	EXPORT		sio2_regN_get
	EXPORT		sio2_stat74_get
	EXPORT		sio2_unkn78_set
	EXPORT		sio2_unkn78_get
	EXPORT		sio2_unkn7c_set
	EXPORT		sio2_unkn7c_get
	EXPORT		sio2_data_out
	EXPORT		sio2_data_in
	EXPORT		sio2_stat_set
	EXPORT		sio2_stat_get
	EXPORT		sio2_pad_transfer_init
	EXPORT		sio2_mc_transfer_init
	EXPORT		sio2_transfer
	EXPORT		sio2_transfer_reset
	EXPORT		sio2_ctrl_set
	EXPORT		sio2_ctrl_get
	EXPORT		sio2_stat6c_get
	EXPORT		sio2_portN_ctrl1_set
	EXPORT		sio2_portN_ctrl1_get
	EXPORT		sio2_portN_ctrl2_set
	EXPORT		sio2_portN_ctrl2_get
	EXPORT		sio2_stat70_get
	EXPORT		sio2_regN_set
	EXPORT		sio2_regN_get
	EXPORT		sio2_stat74_get
	EXPORT		sio2_unkn78_set
	EXPORT		sio2_unkn78_get
	EXPORT		sio2_unkn7c_set
	EXPORT		sio2_unkn7c_get
	EXPORT		sio2_data_out
	EXPORT		sio2_data_in
	EXPORT		sio2_stat_set
	EXPORT		sio2_stat_get
	EXPORT		sio2_pad_transfer_init
	EXPORT		sio2_mc_transfer_init
	EXPORT		sio2_mtap_transfer_init
	EXPORT		sio2_rm_transfer_init
	EXPORT		sio2_imode_transfer_init
	EXPORT		sio2_transfer
	EXPORT		sio2_transfer_reset
	EXPORT		sio2_mtap_change_slot_set
	EXPORT		sio2_mtap_get_slot_max_set
	EXPORT		sio2_mtap_get_slot_max2_set
	EXPORT		sio2_mtap_update_slots_set
	EXPORT		sio2_mtap_change_slot
	EXPORT		sio2_mtap_get_slot_max
	EXPORT		sio2_mtap_get_slot_max2
	EXPORT		sio2_mtap_update_slots
	EXPORT_END

/* the entries a library keeps for the loader and has no use for */
_retonly:
	jr	$31
	nop
