/*
 * psp_vdec_proto.h - protocol between the musl programs (video player,
 * PPSSPP, the browser's GStreamer element: psp_vdec_client.h) and
 * psp_vdec_helper (Bionic, stock MediaTek libvcodecdrv.so on mt6592_vcodec.ko).
 *
 * The client creates and unlinks a file in /tmp, maps it and hands it to the
 * helper as fd 5 (argv[1] = /proc/self/fd/5). Requests are read from fd 3,
 * replies written to fd 4 (fixed-size structs, one socket); packet bytes and
 * decoded pictures travel through the shared file.
 * Pictures are planar YUV 4:2:0 with Y pitch = linesize and U/V pitch =
 * linesize / 2; a reply's pictures stay valid until the next request.
 */
#ifndef PSP_VDEC_PROTO_H
#define PSP_VDEC_PROTO_H

#include <stdint.h>

#define VDEC_SHM_IN_OFF   4096u
/* one compressed packet; the MTK library fails with a bitstream buffer of
 * 2 MiB or more (measured: 1.75 MiB works), so stay at 1.5 MiB */
#define VDEC_SHM_IN_MAX   (1536u << 10)
#define VDEC_SHM_SLOT_OFF (VDEC_SHM_IN_OFF + VDEC_SHM_IN_MAX)
#define VDEC_SLOT_MAX     (1920u * 1088u * 3u / 2u)     /* one 1080p picture */
#define VDEC_NSLOTS       6u
#define VDEC_SHM_SIZE     (VDEC_SHM_SLOT_OFF + VDEC_NSLOTS * VDEC_SLOT_MAX)

#define VDEC_MAX_W 1920
#define VDEC_MAX_H 1088

enum { VDEC_CODEC_MPEG4 = 1, VDEC_CODEC_H264 = 2 };

enum {
	VDEC_CMD_INIT = 1,   /* arg0 codec, arg1 width, arg2 height; len = first packet */
	VDEC_CMD_DECODE,     /* len = packet in the input area */
	VDEC_CMD_FLUSH,      /* end of stream: return held pictures */
	VDEC_CMD_RESET,      /* seek: drop the decoder, next request is INIT */
	VDEC_CMD_QUIT,
};

#define VDEC_PIC_REPEAT 1u   /* no new picture: keep showing the last one */
#define VDEC_MAX_PICS   8

struct vdec_req {
	uint32_t cmd, len, arg0, arg1, arg2;
};

struct vdec_reply {
	int32_t status;      /* < 0: decoder unusable, fall back to software */
	uint32_t npics;
	uint32_t width, height, linesize;
	struct { uint32_t slot, flags; } pic[VDEC_MAX_PICS];
};

#endif
