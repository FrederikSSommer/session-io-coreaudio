/*
 * cadencetest.c — OUT packet sizes must copy IN packet sizes, in order, even when
 * the IN completions are serviced late. No hardware.
 */
#include "../rk3_engine.c"

static struct rk3_engine eng;
static int next_in;

static void push_in(void)      /* one IN transfer; sizes carry a serial number */
{
	struct rk3_iso_xfer *x = &eng.in[0];
	for (int f = 0; f < eng.in_fpx; f++)
		x->frames[f].frActCount = 1000 + next_in++;
	pat_push(&eng, x);
}

static int run(int in_fpx, int out_fpx)
{
	memset(&eng, 0, sizeof(eng));
	next_in = 0;
	eng.rate = 48000;
	eng.bpp = 88;
	eng.in_fpx = eng.pat_stage_off = in_fpx;
	eng.out_fpx = out_fpx;
	pat_prefill(&eng);

	long bytes = 0;
	int lens[RK3_FRAMES_PER_XFER], want = 1000, ok = 1, sent = 0;
	/* 100 ms of OUT; IN is serviced on time except for one 12 ms stall. */
	for (int uf = 0; uf < 800; uf += out_fpx) {
		pat_pop_out(&eng, lens);
		for (int f = 0; f < out_fpx; f++, sent++) {
			if (sent < RK3_PAT_RESERVE)
				bytes += lens[f];
			else if (lens[f] != want++)
				ok = 0;
		}
		int stalled = uf >= 320 && uf < 416;
		while (!stalled && next_in < uf + out_fpx)
			push_in();
	}
	/* 16 ms at 48 kHz = 768 frames of 8 bytes, to within one packet */
	int rate_ok = labs(bytes - 768 * 8) <= 88;
	printf("  in/out %2d/%2d: %s, reserve %ld bytes\n", in_fpx, out_fpx,
	       ok ? "copied in order through a 12 ms stall" : "FAIL: pattern invented",
	       bytes);
	return ok && rate_ok;
}

int main(void)
{
	printf("=== playback cadence tests ===\n");
	int ok = run(8, 8) & run(16, 8) & run(16, 16) & run(32, 16);
	printf(ok ? "\nALL TESTS PASSED\n" : "\nFAILURE\n");
	return ok ? 0 : 1;
}
