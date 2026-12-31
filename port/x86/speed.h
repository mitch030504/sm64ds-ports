/* One isolated process per workload. Record presents on the display thread
   and steps on the simulation thread. Neither waits for disk during a sample. */
#include <pthread.h>
#include <unistd.h>
#include <time.h>
#include <sys/resource.h>
static struct {
    int active, scene, warmup, polls, n, steps, skipped, moved, actors, tris, frames, repeats, drops;
    int width, height, screen_w, screen_h, percent, gpu_n, between_n;
    double seconds, gpu, cpu, between, hz, gaps[32768];
    u64 warming, start, last;
    u32 x, z;
} trial;
static pthread_mutex_t trial_lock = PTHREAD_MUTEX_INITIALIZER;
void win_benchmark_end(void);
void bench_present(int fresh, int lost, double hz, double gpu, int w, int h, int percent, int screen_w, int screen_h)
{
    if (!__atomic_load_n(&trial.active, __ATOMIC_RELAXED)) return;
    pthread_mutex_lock(&trial_lock);
    if (trial.start) {
        if (gpu > 0) { trial.gpu += gpu; ++trial.gpu_n; }
        trial.drops += lost;
        if (hz > 0) trial.hz = hz;
        if (fresh > 0) {
            const u64 now = win_now();
            if (trial.frames < 32768) trial.gaps[trial.frames++] = (double)(now - trial.last) / 10000;
            trial.last = now;
            trial.screen_w = screen_w; trial.screen_h = screen_h;
            trial.width = w; trial.height = h;
            if (percent < trial.percent) trial.percent = percent;
        } else if (!fresh) ++trial.repeats;
    }
    pthread_mutex_unlock(&trial_lock);
}
/* The pacing clock is idle with interpolation disabled. Account for all
   simulation-thread work, excluding sleeps and the intermediate frames. */
static double trial_ms(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t)) return 0;
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}
static void trial_save(double elapsed)
{
    FILE *f = fopen("sample.json", "w");
    if (!f) return;
    struct rusage r = {0}; getrusage(RUSAGE_SELF, &r);
    fprintf(f, "{\"warmup_s\":%.6f,\"row_wait_ms\":%.4f,",
            (double)(trial.start - trial.warming) / 1e7, (double)(win_row_wait - 1) / 1e4);
    fprintf(f, "\"elapsed\":%.6f,\"steps\":%d,\"skipped\":%d,\"moves\":%d,\"actors\":%d,\"triangles\":%d,"
               "\"hz\":%.5f,\"cpu\":%.4f,\"between\":%.4f,\"gpu\":%.4f,\"width\":%d,\"height\":%d,\"percent\":%d,"
               "\"screen_w\":%d,\"screen_h\":%d,"
               "\"peak_kib\":%ld,\"repeats\":%d,\"drops\":%d,\"gaps\":[",
            elapsed, trial.steps, trial.skipped, trial.moved, trial.actors, trial.tris, trial.hz,
            (trial_ms() - trial.cpu - trial.between) / (trial.steps ?: 1), trial.between / (trial.between_n ?: 1), trial.gpu / (trial.gpu_n ?: 1),
            trial.width, trial.height, trial.percent, trial.screen_w, trial.screen_h, (long)r.ru_maxrss
#ifdef __APPLE__
            / 1024
#endif
            , trial.repeats, trial.drops);
    for (int i = 0; i < trial.frames; ++i) fprintf(f, "%s%.4f", i ? "," : "", trial.gaps[i]);
    fputs("]}", f); fclose(f);
}
static void speed_step(int scene)
{
    static int checked;
    if (!checked) {
        checked = 1;
        const char *s = getenv("SM64DS_BENCH");
        if (!s || sscanf(s, "%d,%d,%lf", &trial.scene, &trial.warmup, &trial.seconds) != 3) return;
        __atomic_store_n(&trial.active, 1, __ATOMIC_RELAXED);
    }
    if (!trial.active) return;
    if (!(++trial.polls % 10) && (!access("skip", F_OK) || !access("choice", F_OK))) win_benchmark_end();
    if (scene != trial.scene) return;
    if (!trial.n) trial.warming = win_now();
    if (++trial.n < trial.warmup) return;
    const u64 now = win_now();
    if (!trial.start) {
        pthread_mutex_lock(&trial_lock);
        win_row_wait = 1;
        trial.cpu = trial_ms(); trial.percent = 201; trial.start = trial.last = now;
        pthread_mutex_unlock(&trial_lock);
    } else ++trial.steps;
    const double elapsed = (double)(now - trial.start) / 1e7;
    if (elapsed >= trial.seconds) {
        pthread_mutex_lock(&trial_lock);
        trial_save(elapsed);
        trial.start = 0;
        pthread_mutex_unlock(&trial_lock);
        win_benchmark_end();
    }
    if (scene) return;
    const u32 me = L8(AT_me), body = me < 16 ? L32(AT_players + 4 * me) : 0;
    if (body) {
        u32 x = L32(body + 0x5C), z = L32(body + 0x64);
        trial.moved += trial.steps && (trial.x != x || trial.z != z);
        trial.x = x; trial.z = z;
    }
    if (!(trial.steps % 30)) {
        int count = 0;
        for (u32 p = L32(AT_actors); p && count < 4096; p = L32(p + 4)) ++count;
        if (count > trial.actors) trial.actors = count;
    }
}
