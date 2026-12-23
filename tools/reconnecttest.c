/*
 * reconnecttest.c — unplugging the device while an app is playing.
 *
 * No hardware: the real plugin source runs against a fake engine whose device can
 * be "unplugged". A thread plays CoreAudio's part and keeps calling the IO
 * functions throughout. Checks that
 *   1. audio resumes by itself after a replug, without StopIO/StartIO;
 *   2. input is silent while the device is away, and the clock never goes back;
 *   3. no IO callback is inside the engine while it is opened, started or closed;
 *   4. StopIO while unplugged, a replug while idle, and a failed restart all work.
 */

#include "../plugin/rk3_device.c"

#include <stdio.h>

static atomic_int failures;
#define CHECK(cond, msg) do { \
	if (!(cond)) { printf("  FAIL: %s\n", msg); atomic_fetch_add(&failures, 1); } \
} while (0)

/* ---- fake engine ------------------------------------------------------- */

static atomic_int plugged = 1, stale, is_open, streaming, inside, overlaps, bad_use;
static atomic_int opens, starts, closes, fail_starts, reads;

static void io_use(void)
{
	atomic_fetch_add(&inside, 1);
	if (!atomic_load(&is_open) || !atomic_load(&streaming))
		atomic_fetch_add(&bad_use, 1);
	for (volatile int i = 0; i < 2000; i++) ;     /* widen the race window */
	if (!atomic_load(&is_open))
		atomic_fetch_add(&bad_use, 1);
	atomic_fetch_sub(&inside, 1);
}
static void owner_use(void)
{
	for (int i = 0; i < 20; i++) {
		if (atomic_load(&inside)) atomic_fetch_add(&overlaps, 1);
		usleep(100);
	}
}

int rk3_engine_open(struct rk3_engine *e, int rate)
{
	(void)e; (void)rate;
	owner_use();
	if (!atomic_load(&plugged)) return -1;
	atomic_store(&stale, 0); atomic_store(&is_open, 1); atomic_fetch_add(&opens, 1);
	return 0;
}
void rk3_engine_close(struct rk3_engine *e)
{
	(void)e;
	owner_use();
	atomic_store(&streaming, 0); atomic_store(&is_open, 0); atomic_fetch_add(&closes, 1);
}
int rk3_engine_audio_start(struct rk3_engine *e)
{
	(void)e;
	owner_use();
	if (atomic_load(&fail_starts) > 0) { atomic_fetch_sub(&fail_starts, 1); return -1; }
	atomic_store(&streaming, 1); atomic_fetch_add(&starts, 1);
	return 0;
}
void rk3_engine_audio_stop(struct rk3_engine *e) { (void)e; atomic_store(&streaming, 0); }
int  rk3_engine_usb_dead(struct rk3_engine *e) { (void)e; return 0; }
int  rk3_engine_present(const struct rk3_engine *e) { (void)e; return !atomic_load(&stale); }
int  rk3_engine_set_rate(struct rk3_engine *e, int r) { (void)e; (void)r; return 0; }
int  rk3_engine_set_tuning(struct rk3_engine *e, int a, int b, int c, int d, int f)
{ (void)e;(void)a;(void)b;(void)c;(void)d;(void)f; return 0; }
int  rk3_engine_out_latency_frames(const struct rk3_engine *e) { (void)e; return 0; }
int  rk3_engine_in_latency_frames(const struct rk3_engine *e) { (void)e; return 0; }
int  rk3_engine_out_fill_setpoint(struct rk3_engine *e) { (void)e; io_use(); return 72; }
bool rk3_engine_out_trough(struct rk3_engine *e, int *f) { (void)e; io_use(); *f = 72; return 1; }
void rk3_engine_read_input(struct rk3_engine *e, float *d, int n)
{
	(void)e; io_use();
	for (int i = 0; i < 2 * n; i++) d[i] = 0.5f;
	atomic_fetch_add(&reads, 1);
}
void rk3_engine_write_output(struct rk3_engine *e, const float *s, int n)
{ (void)e; (void)s; (void)n; io_use(); }

/* ---- CoreAudio's part --------------------------------------------------- */

static atomic_int io_run, silent, signal_seen, clock_back;

static void *io_thread(void *arg)
{
	(void)arg;
	float buf[256];
	Float64 last = -1.0;
	while (atomic_load(&io_run)) {
		Float64 st; UInt64 ht, seed;
		Drv_GetZeroTimeStamp(gDriverRef, kObjID_Device, 0, &st, &ht, &seed);
		if (st < last) atomic_fetch_add(&clock_back, 1);
		last = st;
		for (int i = 0; i < 256; i++) buf[i] = 9.0f;
		Drv_DoIOOperation(gDriverRef, kObjID_Device, kObjID_Stream_Input, 0,
				  kAudioServerPlugInIOOperationReadInput, 128, NULL, buf, NULL);
		int zero = 1, sig = 1;
		for (int i = 0; i < 256; i++) { zero &= buf[i] == 0.0f; sig &= buf[i] == 0.5f; }
		CHECK(zero || sig, "input buffer is either all silence or all signal");
		if (zero) atomic_fetch_add(&silent, 1);
		if (sig)  atomic_fetch_add(&signal_seen, 1);
		Drv_DoIOOperation(gDriverRef, kObjID_Device, kObjID_Stream_Output, 0,
				  kAudioServerPlugInIOOperationWriteMix, 128, NULL, buf, NULL);
		usleep(50);
	}
	return NULL;
}

static void unplug(void) { atomic_store(&plugged, 0); atomic_store(&stale, 1); }
static void replug(void) { atomic_store(&plugged, 1); }
static int flows(atomic_int *ctr)
{
	int before = atomic_load(ctr);
	usleep(20 * 1000);
	return atomic_load(ctr) > before;
}

int main(void)
{
	pthread_t t;
	recompute_clock_for_rate(gSampleRate);

	printf("  unplug and replug while playing, 100 times\n");
	supervisor_step();
	CHECK(Drv_StartIO(gDriverRef, kObjID_Device, 0) == 0, "StartIO");
	atomic_store(&io_run, 1);
	pthread_create(&t, NULL, io_thread, NULL);
	CHECK(flows(&signal_seen), "signal before the unplug");
	for (int i = 0; i < 100; i++) {
		unplug();
		CHECK(supervisor_step() == kPollPlayingUS, "polls quickly while playing");
		CHECK(!atomic_load(&is_open), "stale engine closed during playback");
		if (i == 0) {
			usleep(5000);
			CHECK(flows(&silent) && !flows(&signal_seen), "silence while unplugged");
		}
		supervisor_step();               /* still away: must not open */
		CHECK(!atomic_load(&is_open), "nothing opened while unplugged");
		replug();
		supervisor_step();
		CHECK(atomic_load(&streaming), "audio restarted after the replug");
	}
	CHECK(flows(&signal_seen), "signal after the replug, without StopIO/StartIO");

	printf("  replug where the first restart fails\n");
	unplug(); supervisor_step(); replug();
	atomic_store(&fail_starts, 1);
	CHECK(supervisor_step() == kPollIdleUS, "backs off after a failed restart");
	CHECK(!atomic_load(&is_open), "closed again after a failed restart");
	supervisor_step();
	CHECK(flows(&signal_seen), "signal after the second try");

	printf("  app stops while unplugged, replug while idle\n");
	unplug(); supervisor_step();
	atomic_store(&io_run, 0);
	pthread_join(t, NULL);
	CHECK(Drv_StopIO(gDriverRef, kObjID_Device, 0) == 0 && gIOCount == 0, "StopIO while unplugged");
	replug();
	int s = atomic_load(&starts);
	supervisor_step();
	CHECK(atomic_load(&is_open) && atomic_load(&starts) == s, "opened, but not started, while idle");
	CHECK(Drv_StartIO(gDriverRef, kObjID_Device, 0) == 0, "StartIO after an idle replug");
	Drv_StopIO(gDriverRef, kObjID_Device, 0);

	CHECK(atomic_load(&overlaps) == 0, "IO thread inside the engine during open/start/close");
	CHECK(atomic_load(&bad_use) == 0, "IO thread used a closed engine");
	CHECK(atomic_load(&clock_back) == 0, "clock went backwards");
	printf("reconnecttest: %d opens, %d closes, %d reads — %s\n", atomic_load(&opens),
	       atomic_load(&closes), atomic_load(&reads), atomic_load(&failures) ? "FAILED" : "all passed");
	return atomic_load(&failures) != 0;
}
