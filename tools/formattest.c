/*
 * formattest.c — which devices the engine accepts, and what it sends them.
 *
 * No hardware: this links the real rk3_engine.c and caiaq_protocol.c against a
 * fake USB layer that replies with a chosen device spec and records every
 * command. Checks that rk3_engine_open
 *   1. accepts data_alignment 2 with one stereo stream each way;
 *   2. refuses every other format, and releases USB when it does;
 *   3. sends GET_DEVICE_INFO and nothing else (no AUTO_MSG / WRITE_IO, which
 *      carry RigKontrol 3 payloads).
 */

#include "../rk3_engine.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(cond, msg) do { \
	if (!(cond)) { printf("  FAIL: %s\n", msg); failures++; } \
} while (0)

/* ---- fake USB layer (replaces usb_iokit.c) --------------------------- */

static struct caiaq_device_spec fake_spec;
static int info_cmds, other_cmds, async_calls, opens, closes;

static void src_perform(void *info) { (void)info; }

static IOReturn fake_event_source(void *self, CFRunLoopSourceRef *src)
{
	(void)self;
	CFRunLoopSourceContext ctx = { .perform = src_perform };
	*src = CFRunLoopSourceCreate(NULL, 0, &ctx);
	return kIOReturnSuccess;
}
static IOReturn fake_abort(void *self, UInt8 pipe)
{ (void)self; (void)pipe; return kIOReturnSuccess; }
static IOReturn fake_async(void *self, UInt8 pipe, void *buf, UInt32 size,
			   IOAsyncCallback1 cb, void *refcon)
{
	(void)self; (void)pipe; (void)buf; (void)size; (void)cb; (void)refcon;
	async_calls++;
	return kIOReturnSuccess;
}

static IOUSBInterfaceInterface300 fake_vtable = {
	.CreateInterfaceAsyncEventSource = fake_event_source,
	.AbortPipe = fake_abort,
	.ReadPipeAsync = fake_async,
	.WritePipeAsync = fake_async,
};
static IOUSBInterfaceInterface300 *fake_intf = &fake_vtable;

int rk3_usb_open(struct rk3_usb *u)
{
	memset(u, 0, sizeof(*u));
	u->intf = &fake_intf;
	opens++;
	return 0;
}
void rk3_usb_close(struct rk3_usb *u) { u->intf = NULL; closes++; }
int  rk3_usb_present(const struct rk3_usb *u) { (void)u; return 1; }
void rk3_clear_stall(struct rk3_usb *u, uint8_t pipe) { (void)u; (void)pipe; }

int rk3_bulk_write(struct rk3_usb *u, const void *buf, size_t len, unsigned ms)
{
	(void)u; (void)len; (void)ms;
	if (*(const uint8_t *)buf == EP1_CMD_GET_DEVICE_INFO)
		info_cmds++;
	else
		other_cmds++;
	return 0;
}
int rk3_bulk_read(struct rk3_usb *u, void *buf, size_t *len, unsigned ms)
{
	(void)u; (void)ms;
	uint8_t *b = buf;
	b[0] = EP1_CMD_GET_DEVICE_INFO;
	memcpy(b + 1, &fake_spec, sizeof(fake_spec));
	*len = 1 + sizeof(fake_spec);
	return 0;
}

/* ---- tests ------------------------------------------------------------ */

static struct rk3_engine eng;   /* ~1 MB; keep off the stack */

static void expect(const char *name, struct caiaq_device_spec spec, int accept)
{
	printf("  %-34s -> %s\n", name, accept ? "accept" : "refuse");
	fake_spec = spec;
	info_cmds = other_cmds = async_calls = opens = closes = 0;
	memset(&eng, 0, sizeof(eng));

	int rc = rk3_engine_open(&eng, 48000);
	CHECK((rc == 0) == accept, "engine open result");
	if (rc == 0) {
		CHECK(eng.n_streams == 1 && eng.bpp == 88, "one stream, 88-byte packets");
		usleep(100 * 1000);     /* anything the engine thread starts, starts now */
		rk3_engine_close(&eng);
	}
	CHECK(opens == 1 && closes == 1, "USB released exactly once");
	CHECK(info_cmds == 1, "GET_DEVICE_INFO sent once");
	CHECK(other_cmds == 0 && async_calls == 0, "no other command or async transfer");
}

int main(void)
{
	/* What the Session I/O (17cc:1915, firmware 8) reported in the handshake. */
	const struct caiaq_device_spec sio = {
		.fw_version = 8, .hw_subtype = 2,
		.num_digital_in = 4, .num_digital_out = 3,
		.num_analog_audio_out = 2, .num_analog_audio_in = 2,
		.data_alignment = 2,
	};
	struct caiaq_device_spec s;

	printf("=== device format tests ===\n");
	expect("Session I/O", sio, 1);

	s = sio; s.data_alignment = 0; expect("data_alignment 0", s, 0);
	s = sio; s.data_alignment = 1; expect("data_alignment 1", s, 0);
	s = sio; s.data_alignment = 3; expect("data_alignment 3", s, 0);
	s = sio; s.num_analog_audio_in = s.num_analog_audio_out = 4;
	expect("two stereo streams", s, 0);
	s = sio; s.num_analog_audio_out = 4; expect("2 in / 4 out", s, 0);
	s = sio; s.num_digital_audio_in = 4; expect("4 digital in", s, 0);
	s = sio; s.num_analog_audio_in = 0; expect("no inputs", s, 0);
	s = sio; s.num_analog_audio_in = 3; expect("odd channel count", s, 0);

	if (failures == 0)
		printf("\nALL TESTS PASSED\n");
	else
		printf("\n%d FAILURE(S)\n", failures);
	return failures ? 1 : 0;
}
