/* usbd: the USB driver, for the drivers of the devices (LDD). */

#ifndef IOP_USBD_H
#define IOP_USBD_H

#include <types.h>

/* results: below 0x100 the condition codes of the host controller */
#define USB_RC_OK           0x000
#define USB_RC_NORESPONSE   0x005
#define USB_RC_DATAUNDER    0x009
#define USB_RC_BADDEV       0x101
#define USB_RC_BADPIPE      0x102
#define USB_RC_BADLENGTH    0x103
#define USB_RC_BADDRIVER    0x104
#define USB_RC_BADCONTEXT   0x105
#define USB_RC_BADALIGN     0x106
#define USB_RC_BADHUBDEPTH  0x107
#define USB_RC_IOREQ        0x112
#define USB_RC_BADOPTION    0x113
#define USB_RC_BUSY         0x121
#define USB_RC_ABORTED      0x122
#define USB_RC_UNKNOWN      0x132

#define USB_MAX_PATH 7

/* descriptor types */
#define USB_DT_DEVICE           1
#define USB_DT_CONFIG           2
#define USB_DT_STRING           3
#define USB_DT_INTERFACE        4
#define USB_DT_ENDPOINT         5
#define USB_DT_HID              0x21
#define USB_DT_REPORT           0x22
#define USB_DT_HUB              0x29

/* bmRequestType */
#define USB_DIR_OUT             0x00
#define USB_DIR_IN              0x80
#define USB_TYPE_STANDARD       (0x00 << 5)
#define USB_TYPE_CLASS          (0x01 << 5)
#define USB_TYPE_VENDOR         (0x02 << 5)
#define USB_RECIP_DEVICE        0x00
#define USB_RECIP_INTERFACE     0x01
#define USB_RECIP_ENDPOINT      0x02
#define USB_RECIP_OTHER         0x03

/* standard requests */
#define USB_REQ_GET_STATUS          0x00
#define USB_REQ_CLEAR_FEATURE       0x01
#define USB_REQ_SET_FEATURE         0x03
#define USB_REQ_SET_ADDRESS         0x05
#define USB_REQ_GET_DESCRIPTOR      0x06
#define USB_REQ_SET_DESCRIPTOR      0x07
#define USB_REQ_GET_CONFIGURATION   0x08
#define USB_REQ_SET_CONFIGURATION   0x09
#define USB_REQ_GET_INTERFACE       0x0a
#define USB_REQ_SET_INTERFACE       0x0b

/* class codes */
#define USB_CLASS_PER_INTERFACE 0
#define USB_CLASS_HID           3
#define USB_CLASS_HUB           9

/* bEndpointAddress, bmAttributes */
#define USB_ENDPOINT_DIR_MASK       0x80
#define USB_ENDPOINT_XFERTYPE_MASK  0x03
#define USB_ENDPOINT_XFER_CONTROL   0
#define USB_ENDPOINT_XFER_ISOC      1
#define USB_ENDPOINT_XFER_BULK      2
#define USB_ENDPOINT_XFER_INT       3

typedef struct {
	u_char requesttype;
	u_char request;
	u_short value;
	u_short index;
	u_short length;
} UsbDeviceRequest;

typedef struct {
	u_char bLength;
	u_char bDescriptorType;
	u_char bcdUSB[2];
	u_char bDeviceClass;
	u_char bDeviceSubClass;
	u_char bDeviceProtocol;
	u_char bMaxPacketSize0;
	u_char idVendor[2];
	u_char idProduct[2];
	u_char bcdDevice[2];
	u_char iManufacturer;
	u_char iProduct;
	u_char iSerialNumber;
	u_char bNumConfigurations;
} UsbDeviceDescriptor;

typedef struct {
	u_char bLength;
	u_char bDescriptorType;
	u_char wTotalLength[2];
	u_char bNumInterfaces;
	u_char bConfigurationValue;
	u_char iConfiguration;
	u_char bmAttributes;
	u_char MaxPower;
} UsbConfigDescriptor;

typedef struct {
	u_char bLength;
	u_char bDescriptorType;
	u_char bInterfaceNumber;
	u_char bAlternateSetting;
	u_char bNumEndpoints;
	u_char bInterfaceClass;
	u_char bInterfaceSubClass;
	u_char bInterfaceProtocol;
	u_char iInterface;
} UsbInterfaceDescriptor;

typedef struct {
	u_char bLength;
	u_char bDescriptorType;
	u_char bEndpointAddress;
	u_char bmAttributes;
	u_char wMaxPacketSizeLB;
	u_char wMaxPacketSizeHB;
	u_char bInterval;
} UsbEndpointDescriptor;

#define USB_MAX_PACKET_SIZE(ep) ((ep)->wMaxPacketSizeLB + ((ep)->wMaxPacketSizeHB << 8))

typedef struct _sceUsbdLddOps {
	struct _sceUsbdLddOps *forw, *back;
	char *name;
	int (*probe)(int dev_id);
	int (*attach)(int dev_id);
	int (*detach)(int dev_id);
	u_int reserved[5];
	void *gp;
} sceUsbdLddOps;

typedef void (*sceUsbdDoneCallback)(int result, int count, void *arg);

int sceUsbdRegisterLdd(sceUsbdLddOps *ldd);
int sceUsbdUnregisterLdd(sceUsbdLddOps *ldd);
void *sceUsbdScanStaticDescriptor(int dev_id, void *ptr, u_char type);
int sceUsbdSetPrivateData(int dev_id, void *priv);
void *sceUsbdGetPrivateData(int dev_id);
int sceUsbdOpenPipe(int dev_id, UsbEndpointDescriptor *edesc);
int sceUsbdOpenPipeAligned(int dev_id, UsbEndpointDescriptor *edesc);
int sceUsbdClosePipe(int pipe_id);
int sceUsbdTransferPipe(int pipe_id, void *ptr, int len, void *option, sceUsbdDoneCallback done_cb, void *arg);
int sceUsbdGetDeviceLocation(int dev_id, u_char *path);
int sceUsbdRegisterAutoloader(sceUsbdLddOps *ldd);
int sceUsbdUnregisterAutoloader(void);
int sceUsbdChangeThreadPriority(int intr_priority, int callback_priority);
int sceUsbdGetReportDescriptor(int dev_id, int configuration, int interface, void **data, int *length);

#define sceUsbdControlTransfer(pipe_id, type, req, val, idx, len, ptr, done_cb, arg) \
    ({ \
        UsbDeviceRequest _req; \
        _req.requesttype = (type); \
        _req.request = (req); \
        _req.value = (val); \
        _req.index = (idx); \
        _req.length = (len); \
        sceUsbdTransferPipe((pipe_id), (ptr), _req.length, &_req, (done_cb), (arg)); \
    })

#define sceUsbdInterruptTransfer(pipe_id, ptr, len, done_cb, arg) \
    sceUsbdTransferPipe((pipe_id), (ptr), (len), NULL, (done_cb), (arg))

#define sceUsbdSetConfiguration(pipe_id, n, done_cb, arg) \
    sceUsbdControlTransfer((pipe_id), USB_DIR_OUT | USB_RECIP_DEVICE, \
                           USB_REQ_SET_CONFIGURATION, (n), 0, 0, NULL, (done_cb), (arg))

#define sceUsbdSetInterface(pipe_id, intf, alt, done_cb, arg) \
    sceUsbdControlTransfer((pipe_id), USB_DIR_OUT | USB_RECIP_INTERFACE, \
                           USB_REQ_SET_INTERFACE, (alt), (intf), 0, NULL, (done_cb), (arg))

#endif
