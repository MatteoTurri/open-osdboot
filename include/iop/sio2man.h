/* sio2man: transfers on the ports of SIO2 (controllers, memory cards, the remote control receiver). */

#ifndef IOP_SIO2MAN_H
#define IOP_SIO2MAN_H

#include <types.h>

#define SIO2_NPORTS         4       /* the controller and memory card ports */
#define SIO2_NREGS          16      /* the transfers of the queue */

/* timing shared by controllers and the remote control receiver */
#define SIO2_ATT_PERIOD 0x05
#define SIO2_BAUD0_DIV 0xc0
#define SIO2_BAUD1_DIV 0xff
#define SIO2_ACK_TIMEOUT 0x14

/* the timing of a port */
union sio2_port_ctrl1 {
	u_int word;
	struct {
		u_int att_low_per : 8;
		u_int att_min_high_per : 8;
		u_int baud0_div : 8;
		u_int baud1_div : 8;
	} f;
};

union sio2_port_ctrl2 {
	u_int word;
	struct {
		u_int ack_timeout_per : 16;
		u_int inter_byte_per : 8;
		u_int mode : 2;           /* bit 24 unknown, bit 25 the interface mode */
		u_int : 6;
	} f;
};

/* a transfer of the queue; a zero word ends the queue */
union sio2_regdata {
	u_int word;
	struct {
		u_int port : 2;
		u_int pause : 1;
		u_int : 1;
		u_int tx_dma : 1;         /* the bytes sent come by DMA */
		u_int rx_dma : 1;         /* the bytes received go by DMA */
		u_int type : 2;           /* SIO2_TR_* */
		u_int tx_size : 9;        /* bytes sent */
		u_int : 1;
		u_int rx_size : 9;        /* bytes received */
		u_int : 5;
	} f;
};

#define SIO2_TR_NORMAL      1
/* the fields of a transfer word, for those that build it whole */
#define SIO2_PORT_NR(port)  ((port) & 3)
#define SIO2_TX_DMA         0x10
#define SIO2_RX_DMA         0x20
#define SIO2_TX_SIZE(bytes) ((bytes) << 8)
#define SIO2_RX_SIZE(bytes) ((bytes) << 18)

/* in stat6c: no device answered */
#define SIO2_STAT6C_ERR(stat)   (((stat) >> 14) & 3)

#define SIO2_STAT6C_FAILED(index) (0x10000U << (index))
#define SIO2_STAT70_PORT(stat, port) (((stat) >> (4 + (port))) & 1)

struct sio2_dma_arg {
	void *addr;
	int size;
	int count;
};

typedef struct {
	u_int stat6c;
	union sio2_port_ctrl1 port_ctrl1[SIO2_NPORTS];
	union sio2_port_ctrl2 port_ctrl2[SIO2_NPORTS];
	u_int stat70;
	union sio2_regdata regdata[SIO2_NREGS];
	u_int stat74;
	int in_size;
	int out_size;
	u_char *in;
	u_char *out;
	struct sio2_dma_arg in_dma;
	struct sio2_dma_arg out_dma;
} sio2_transfer_data_t;

/* the registers of SIO2 */
void sio2_ctrl_set(u_int val);
u_int sio2_ctrl_get(void);
u_int sio2_stat6c_get(void);
void sio2_portN_ctrl1_set(int port, u_int val);
u_int sio2_portN_ctrl1_get(int port);
void sio2_portN_ctrl2_set(int port, u_int val);
u_int sio2_portN_ctrl2_get(int port);
u_int sio2_stat70_get(void);
void sio2_regN_set(int n, u_int val);
u_int sio2_regN_get(int n);
u_int sio2_stat74_get(void);
void sio2_unkn78_set(u_int val);
u_int sio2_unkn78_get(void);
void sio2_unkn7c_set(u_int val);
u_int sio2_unkn7c_get(void);
void sio2_data_out(u_char val);
u_char sio2_data_in(void);
void sio2_stat_set(u_int val);
u_int sio2_stat_get(void);

/*
 * A client takes SIO2 for a series of transfers with the init of its device and
 * gives it back with sio2_transfer_reset().
 */
void sio2_pad_transfer_init(void);
void sio2_mc_transfer_init(void);
void sio2_mtap_transfer_init(void);
void sio2_imode_transfer_init(void);
void sio2_rm_transfer_init(void);
int sio2_transfer(sio2_transfer_data_t *td);
void sio2_transfer_reset(void);

/* the hooks the multitap's driver installs */
typedef int (*sio2_mtap_change_slot_t)(int *slots);
typedef int (*sio2_mtap_get_slot_max_t)(int port);
typedef void (*sio2_mtap_update_slots_t)(void);

void sio2_mtap_change_slot_set(sio2_mtap_change_slot_t func);
void sio2_mtap_get_slot_max_set(sio2_mtap_get_slot_max_t func);
void sio2_mtap_get_slot_max2_set(sio2_mtap_get_slot_max_t func);
void sio2_mtap_update_slots_set(sio2_mtap_update_slots_t func);

/* without a multitap: slot 0 of each port only */
int sio2_mtap_change_slot(int *slots);
int sio2_mtap_get_slot_max(int port);
int sio2_mtap_get_slot_max2(int port);
void sio2_mtap_update_slots(void);

#endif /* IOP_SIO2MAN_H */
