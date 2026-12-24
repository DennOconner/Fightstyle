// AutoPunch: tahan tombol pukul = tap otomatis (combo fight style jalan sendiri).
// Hook CPad::MeleeAttackJustDown; sinyalnya dibentuk jadi denyut selama tombol ditahan.
#include <android/log.h>
#include <time.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <signal.h>
#include <ucontext.h>
#include <mod/amlmod.h>

MYMOD(com.tow.autopunch, AutoPunch, 1.0, tow)

#define TAG "AutoPunch"

static char g_dir[512] = {0};
static char g_logPath[560] = {0};

static void Log(const char* fmt, ...) {
    char buf[600];
    va_list ap; va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    __android_log_print(ANDROID_LOG_INFO, TAG, "%s", buf);
    if (g_logPath[0]) {
        FILE* f = fopen(g_logPath, "a");
        if (f) { fprintf(f, "%s\n", buf); fclose(f); }
    }
}

static int g_evBudget = 150;   // batasi jumlah baris log kejadian
#define EV(...) do { if (g_evBudget > 0) { g_evBudget--; Log(__VA_ARGS__); } } while (0)

typedef int32_t (*MeleeJustDown_t)(void*);

static MeleeJustDown_t Orig_MeleeAttackJustDown = nullptr;

static bool             g_down       = false;  // tombol sedang ditahan (menurut game)
static int64_t          g_downStart  = 0;
static bool             g_lastHigh   = true;
static int              g_pulses     = 0;
static unsigned         g_calls      = 0;
static unsigned         g_nonzero    = 0;
static int              g_intervalMs = 200;    // periode satu "tap" penuh
static int              g_highMs     = 90;     // lama sinyal menyala per tap

static int64_t NowMs() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

// Game mengembalikan nilai != 0 di SETIAP frame saat tombol ditahan, jadi combo tidak
// pernah jalan. Kita bentuk sinyal jadi denyut: nyala g_highMs, mati sisanya, diulang.
static int32_t Hook_MeleeAttackJustDown(void* self) {
    static bool first = true;
    if (first) { first = false; EV("[hook terpanggil pertama kali]"); }

    int32_t r = Orig_MeleeAttackJustDown ? Orig_MeleeAttackJustDown(self) : 0;
    int64_t now = NowMs();

    g_calls++;
    if (r != 0) g_nonzero++;
    if (g_calls <= 5 || g_calls % 300 == 0)
        EV("[ringkas] panggilan=%u tidak_nol=%u r_sekarang=%d", g_calls, g_nonzero, r);

    if (r == 0) {                          // tombol tidak ditahan
        if (g_down) EV("[lepas] total denyut=%d", g_pulses);
        g_down = false;
        return 0;
    }
    if (!g_down) {                         // penekanan baru: lewatkan apa adanya
        g_down = true;
        g_downStart = now;
        g_lastHigh = true;
        g_pulses = 1;
        EV("[tekan] r=%d", r);
        return r;
    }
    int64_t t = now - g_downStart;
    bool high = (t % g_intervalMs) < g_highMs;
    if (high && !g_lastHigh) { g_pulses++; EV("[denyut %d] t=%lld ms", g_pulses, (long long)t); }
    g_lastHigh = high;
    return high ? r : 0;
}

static void* Sym(void* h, const char* name) {
    void* p = (void*)aml->GetSym(h, name);
    Log("%s -> %p", name, p);
    return p;
}

static void LoadInterval() {      // opsional: autopunch_ms.txt berisi "periode" dan (opsional) "nyala", dalam ms
    char p[600];
    snprintf(p, sizeof(p), "%s/autopunch_ms.txt", g_dir);
    int period = 0, high = 0;
    FILE* f = fopen(p, "r");
    if (f) {
        int n = fscanf(f, "%d %d", &period, &high);
        fclose(f);
        if (n >= 1 && period >= 60 && period <= 600) g_intervalMs = period;
        if (n >= 2 && high >= 20 && high < g_intervalMs) g_highMs = high;
        else g_highMs = g_intervalMs / 2 < 90 ? g_intervalMs / 2 : 90;
    } else {
        g_highMs = g_intervalMs / 2 < 90 ? g_intervalMs / 2 : 90;
    }
}

ON_MOD_LOAD() {
    snprintf(g_dir, sizeof(g_dir), "%s", aml->GetAndroidDataPath());
    snprintf(g_logPath, sizeof(g_logPath), "%s/AutoPunch.log", g_dir);
    Log("=== AutoPunch mulai ===");
    LoadInterval();
    Log("interval=%d ms, nyala=%d ms", g_intervalMs, g_highMs);

    void* h = aml->GetLibHandle("libGTASA.so");
    if (!h) { Log("libGTASA.so tidak ditemukan"); return; }

    void* justDown = Sym(h, "_ZN4CPad19MeleeAttackJustDownEv");
    if (!justDown) {
        Log("Simbol tidak ketemu, mod tidak aktif");
        return;
    }

    Log("Memasang hook MeleeAttackJustDown...");
    bool ok = aml->Hook(justDown, (void*)Hook_MeleeAttackJustDown, (void**)&Orig_MeleeAttackJustDown);
    Log("Hook=%d orig=%p", ok, (void*)Orig_MeleeAttackJustDown);
}

ON_GAME_CRASH() {
#ifdef AML32
    uintptr_t pc = mcontext ? (uintptr_t)mcontext->arm_pc : 0;
#else
    uintptr_t pc = mcontext ? (uintptr_t)mcontext->pc : 0;
#endif
    Log("CRASH lib=%s sig=%d code=%d libaddr=%p pc=%p pc_offset=0x%lx",
        library ? library : "?", sig, code, (void*)libaddr, (void*)pc,
        (unsigned long)(pc - libaddr));
}
