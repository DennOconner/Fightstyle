// AutoPunch: tahan tombol pukul = tap otomatis (combo fight style jalan sendiri).
// Hook CPad::MeleeAttackJustDown; pakai CPad::GetMeleeAttack untuk cek "sedang ditahan".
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

static int g_evBudget = 80;   // batasi jumlah baris log kejadian
#define EV(...) do { if (g_evBudget > 0) { g_evBudget--; Log(__VA_ARGS__); } } while (0)

typedef int32_t (*MeleeJustDown_t)(void*);
typedef bool    (*GetMelee_t)(void*);

static MeleeJustDown_t Orig_MeleeAttackJustDown = nullptr;
static GetMelee_t      g_GetMeleeAttack         = nullptr;

static volatile bool    g_session  = false;   // mulai setelah tap asli, berakhir saat tombol dilepas
static volatile int64_t g_lastTap  = 0;
static volatile int32_t g_lastVal  = 1;
static int              g_intervalMs = 150;

static int64_t NowMs() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static int32_t Hook_MeleeAttackJustDown(void* self) {
    static bool first = true;
    if (first) { first = false; EV("[hook terpanggil pertama kali]"); }
    int32_t r = Orig_MeleeAttackJustDown ? Orig_MeleeAttackJustDown(self) : 0;
    int64_t now = NowMs();

    if (r != 0) {                 // tap asli dari pemain: mulai sesi, lewatkan apa adanya
        EV("[tap asli] r=%d held=%d", r, g_GetMeleeAttack && self ? (int)g_GetMeleeAttack(self) : -1);
        g_lastVal = r;
        g_lastTap = now;
        g_session = true;
        return r;
    }
    if (!g_session || !self || !g_GetMeleeAttack) return 0;

    bool held = g_GetMeleeAttack(self);
    if (!held) {                  // tombol dilepas: sesi selesai
        EV("[sesi berakhir] held=0 (selang %lld ms sejak tap)", (long long)(now - g_lastTap));
        g_session = false;
        return 0;
    }
    if (now - g_lastTap >= g_intervalMs) {   // tombol masih ditahan: suntik tap
        g_lastTap = now;
        EV("[suntik] val=%d", (int)(g_lastVal ? g_lastVal : 1));
        return g_lastVal ? g_lastVal : 1;
    }
    return 0;
}

static void* Sym(void* h, const char* name) {
    void* p = (void*)aml->GetSym(h, name);
    Log("%s -> %p", name, p);
    return p;
}

static void LoadInterval() {      // opsional: file autopunch_ms.txt berisi angka milidetik
    char p[600];
    snprintf(p, sizeof(p), "%s/autopunch_ms.txt", g_dir);
    FILE* f = fopen(p, "r");
    if (!f) return;
    int v = 0;
    if (fscanf(f, "%d", &v) == 1 && v >= 60 && v <= 500) g_intervalMs = v;
    fclose(f);
}

ON_MOD_LOAD() {
    snprintf(g_dir, sizeof(g_dir), "%s", aml->GetAndroidDataPath());
    snprintf(g_logPath, sizeof(g_logPath), "%s/AutoPunch.log", g_dir);
    Log("=== AutoPunch mulai ===");
    LoadInterval();
    Log("interval=%d ms", g_intervalMs);

    void* h = aml->GetLibHandle("libGTASA.so");
    if (!h) { Log("libGTASA.so tidak ditemukan"); return; }

    void* justDown = Sym(h, "_ZN4CPad19MeleeAttackJustDownEv");
    g_GetMeleeAttack = (GetMelee_t)Sym(h, "_ZN4CPad14GetMeleeAttackEv");
    if (!justDown || !g_GetMeleeAttack) {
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
