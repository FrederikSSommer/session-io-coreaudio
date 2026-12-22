/*
 * draintest.c — the capture ring must shed excess fill without a click.
 *
 * No hardware: feeds a sine through the capture ring of the real engine with too
 * much standing fill, reads it back as CoreAudio would, and checks that the
 * excess goes away while the waveform stays smooth (a skipped block shows up as
 * a large second difference) and the channels stay apart.
 */
#include "../rk3_engine.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define FRAMES_TOTAL (48000 * 8)
#define EXCESS 500
#define AMP 0.25

static struct rk3_engine eng;
static long produced;
static int failures;
#define CHECK(cond, msg) do { \
	if (!(cond)) { printf("  FAIL: %s\n", msg); failures++; } \
} while (0)

/* Device channel order: input 2 first, then input 1. Input 2 stays silent. */
static void produce(int n)
{
	unsigned w = atomic_load(&eng.cap_w);
	while (n--) {
		int v = (int)(AMP * 8388607 * sin(2 * M_PI * 440 * produced++ / 48000));
		uint8_t f[6] = { 0, 0, 0, (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v };
		memcpy(eng.cap_buf + w, f, 6);
		w = (w + 6) % RK3_RING_BYTES;
	}
	atomic_store(&eng.cap_w, w);
}

static void run(int buf)
{
	memset(&eng, 0, sizeof(eng));
	produced = 0;
	eng.rate = 48000;
	eng.cap_fill_floor = RK3_CAP_FILL_FLOOR;
	eng.cap_measure_left = 4800;
	eng.cap_redrain_init = 48000;
	eng.cap_redrain_hyst = RK3_CAP_REDRAIN_HYST;
	eng.cap_meas_min = eng.cap_fill_min = ~0u;
	atomic_store(&eng.pb_started, 1);
	produce(EXCESS);

	static float in[2048];
	double p1 = 0, p2 = 0, worst = 0, other = 0;
	long n = 0;
	for (long t = 0; t < FRAMES_TOTAL; t += buf) {
		produce(buf);
		rk3_engine_read_input(&eng, in, buf);
		for (int i = 0; i < buf; i++, n++) {
			double x = in[2 * i], d2 = fabs(x - 2 * p1 + p2);
			if (n >= 2 && d2 > worst) worst = d2;
			if (fabs(in[2 * i + 1]) > other) other = fabs(in[2 * i + 1]);
			p2 = p1; p1 = x;
		}
	}
	unsigned left = (atomic_load(&eng.cap_w) + RK3_RING_BYTES - atomic_load(&eng.cap_r))
			% RK3_RING_BYTES / RK3_BYTES_PER_FRAME;
	double clean = AMP * pow(2 * M_PI * 440 / 48000, 2);   /* of the sine itself */
	printf("  buf %4d: fill %d -> %u frames, roughness %.1fx a clean sine\n",
	       buf, EXCESS, left, worst / clean);
	CHECK(left <= RK3_CAP_FILL_FLOOR + RK3_CAP_REDRAIN_HYST, "excess fill shed");
	CHECK(worst < clean * 3, "no discontinuity");
	CHECK(other == 0, "silent channel stays silent");
	CHECK(atomic_load(&eng.cap_underruns) == 0, "no underrun");
}

int main(void)
{
	printf("=== capture drain tests ===\n");
	const int bufs[] = { 32, 64, 128, 256, 512, 1024 };
	for (unsigned i = 0; i < sizeof(bufs) / sizeof(bufs[0]); i++)
		run(bufs[i]);
	printf(failures ? "\n%d FAILURE(S)\n" : "\nALL TESTS PASSED\n", failures);
	return failures ? 1 : 0;
}
