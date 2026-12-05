// tasample EXE SECONDS OUT -- an outside sampler for Windows: the instruction pointer of the game thread
// of the process named EXE, read at random intervals (Sleep(1) plus a spin of 0..500 us, so the samples do
// not lock to the system timer) for SECONDS. Nothing runs inside the game. OUT gets the process's modules
// ("M base size name"), a summary line ("T ...") and one hex address a line. The game thread is the thread
// found most often in the exe's own code over the first second: Impure's render thread can be busier, and
// never runs the exe's code. tools/taprof reads OUT and STACKS (.claude/skills/ta-profile/SKILL.md).
//
// Build: i686-w64-mingw32-gcc -O2 -static -Wall -o tasample.exe tasample.c -lwinmm
//
// tasample EXE SECONDS OUT STACKS -- the same, and each sample also copies the top 8 KB of the thread's stack
// while the thread is suspended. STACKS (binary) gets, a sample: eip, esp, ebp (u32 each), the number of stack
// words read (u16), the number kept (u16), then for each kept word its index (u16) and value (u32). A word is
// kept when it points into a module of the process: the return addresses are among those, and a stack walk by
// frame pointer finds nothing in this game (87 of its 4 370 functions begin with push ebp; mov ebp,esp).
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static double now(void)
{
    LARGE_INTEGER c, f;
    QueryPerformanceCounter(&c);
    QueryPerformanceFrequency(&f);
    return (double)c.QuadPart / (double)f.QuadPart;
}

static double cpu(HANDLE th)
{
    FILETIME c, e, k, u;
    if (!GetThreadTimes(th, &c, &e, &k, &u)) return 0;
    return ((((ULONGLONG)k.dwHighDateTime << 32) | k.dwLowDateTime) + (((ULONGLONG)u.dwHighDateTime << 32) | u.dwLowDateTime)) * 1e-7;
}

int main(int argc, char** argv)
{
    if (argc < 4) { fprintf(stderr, "usage: tasample EXE SECONDS OUT [STACKS]\n"); return 2; }
    double seconds = atof(argv[2]);
    DWORD pid = 0;
    PROCESSENTRY32 pe = { sizeof pe };
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    for (BOOL ok = Process32First(snap, &pe); ok; ok = Process32Next(snap, &pe))
        if (!_stricmp(pe.szExeFile, argv[1])) pid = pe.th32ProcessID;
    CloseHandle(snap);
    if (!pid) { fprintf(stderr, "no process %s\n", argv[1]); return 3; }
    FILE* sf = NULL; HANDLE proc = NULL;
    static unsigned char inmod[65536];          // by address >> 16: a module of the process covers it
    DWORD exe_lo = 0, exe_hi = 0;               // the exe's image: the first module of the snapshot
    {
        MODULEENTRY32 m = { sizeof m };
        HANDLE ms = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
        if (ms == INVALID_HANDLE_VALUE) { fprintf(stderr, "the modules could not be listed (%lu)\n", GetLastError()); return 6; }
        for (BOOL ok = Module32First(ms, &m); ok; ok = Module32Next(ms, &m)) {
            DWORD lo = (DWORD)(ULONG_PTR)m.modBaseAddr, hi = lo + m.modBaseSize - 1;
            if (!exe_hi) { exe_lo = lo; exe_hi = hi; }
            for (DWORD a = lo >> 16; a <= hi >> 16; a++) inmod[a] = 1;
        }
        CloseHandle(ms);
    }
    if (argc > 4) {
        proc = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid);
        if (!proc) { fprintf(stderr, "the process could not be opened for reading (%lu)\n", GetLastError()); return 6; }
        sf = fopen(argv[4], "wb");
        if (!sf) { fprintf(stderr, "cannot write %s\n", argv[4]); return 5; }
        setvbuf(sf, NULL, _IOFBF, 1 << 20);
    }

    HANDLE th[256]; DWORD tid[256]; double c0[256]; int n = 0;
    THREADENTRY32 te = { sizeof te };
    snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    for (BOOL ok = Thread32First(snap, &te); ok && n < 256; ok = Thread32Next(snap, &te))
        if (te.th32OwnerProcessID == pid) {
            th[n] = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
            if (th[n]) { tid[n] = te.th32ThreadID; n++; }
        }
    CloseHandle(snap);
    if (!n) { fprintf(stderr, "no thread of %lu could be opened (%lu)\n", pid, GetLastError()); return 4; }
    timeBeginPeriod(1);                         // Sleep(1) and Sleep(2) as asked, not the 15.6 ms default
    static int inexe[256];
    for (int i = 0; i < n; i++) c0[i] = cpu(th[i]);
    for (double t = now(); now() - t < 1.0; ) {
        Sleep(2);
        for (int i = 0; i < n; i++) {
            CONTEXT c; c.ContextFlags = CONTEXT_CONTROL;
            if (SuspendThread(th[i]) == (DWORD)-1) continue;
            if (GetThreadContext(th[i], &c) && c.Eip >= exe_lo && c.Eip <= exe_hi) inexe[i]++;
            ResumeThread(th[i]);
        }
    }
    int best = 0; double bestd = cpu(th[0]) - c0[0];
    for (int i = 1; i < n; i++) if (inexe[i] > inexe[best]) { best = i; bestd = cpu(th[i]) - c0[i]; }
    if (!inexe[best]) { fprintf(stderr, "no thread ran the exe's code in a second: paused, or in a menu?\n"); return 7; }

    size_t cap = (size_t)(seconds * 1200) + 1024, got = 0;
    DWORD* ips = malloc(cap * sizeof *ips);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    srand(GetTickCount());
    DWORD stack_lo = 0, stack_end = 0; unsigned long failed = 0, shortn = 0;
    double t0 = now(), cstart = cpu(th[best]);
    while (now() - t0 < seconds && got < cap) {
        Sleep(1);
        double until = now() + (rand() % 500) * 1e-6;
        while (now() < until) { }
        CONTEXT ctx; ctx.ContextFlags = CONTEXT_CONTROL;
        static DWORD stack[2048]; SIZE_T nread = 0;
        if (SuspendThread(th[best]) == (DWORD)-1) break;      // the game is gone
        BOOL ok = GetThreadContext(th[best], &ctx);
        if (ok && sf) {
            // The stack's committed pages end at its base, so one region query bounds the read; asked again
            // when the stack pointer is found outside what the last query covered.
            if (ctx.Esp < stack_lo || ctx.Esp >= stack_end) {
                MEMORY_BASIC_INFORMATION mbi;
                if (VirtualQueryEx(proc, (LPCVOID)(ULONG_PTR)ctx.Esp, &mbi, sizeof mbi)) {
                    stack_lo = (DWORD)(ULONG_PTR)mbi.BaseAddress; stack_end = stack_lo + (DWORD)mbi.RegionSize;
                } else stack_lo = stack_end = 0;
            }
            DWORD want = stack_end > ctx.Esp ? stack_end - ctx.Esp : 0;
            if (want > sizeof stack) want = sizeof stack;
            if (want && !ReadProcessMemory(proc, (LPCVOID)(ULONG_PTR)ctx.Esp, stack, want & ~3u, &nread)) { nread = 0; failed++; }
        }
        ResumeThread(th[best]);
        if (ok) ips[got++] = ctx.Eip;
        if (ok && sf) {
            static unsigned short idx[2048]; static DWORD val[2048];
            unsigned short words = (unsigned short)(nread / 4), kept = 0;
            for (unsigned short i = 0; i < words; i++) if (inmod[stack[i] >> 16]) { idx[kept] = i; val[kept++] = stack[i]; }
            DWORD head[3] = { ctx.Eip, ctx.Esp, ctx.Ebp };
            fwrite(head, 4, 3, sf); fwrite(&words, 2, 1, sf); fwrite(&kept, 2, 1, sf);
            for (unsigned short i = 0; i < kept; i++) { fwrite(&idx[i], 2, 1, sf); fwrite(&val[i], 4, 1, sf); }
            if (words < 2048) shortn++;
        }
    }
    double wall = now() - t0, used = cpu(th[best]) - cstart;
    timeEndPeriod(1);

    FILE* f = fopen(argv[3], "w");
    if (!f) { fprintf(stderr, "cannot write %s\n", argv[3]); return 5; }
    MODULEENTRY32 me = { sizeof me };
    snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap != INVALID_HANDLE_VALUE) {
        for (BOOL ok = Module32First(snap, &me); ok; ok = Module32Next(snap, &me))
            fprintf(f, "M %08lx %08lx %s\n", (unsigned long)(ULONG_PTR)me.modBaseAddr, (unsigned long)me.modBaseSize, me.szModule);
        CloseHandle(snap);
    }
    fprintf(f, "T pid %lu tid %lu threads %d busy_1s %.3f wall %.3f samples %lu thread_cpu %.3f\n",
            pid, tid[best], n, bestd, wall, (unsigned long)got, used);
    for (size_t i = 0; i < got; i++) fprintf(f, "%08lx\n", (unsigned long)ips[i]);
    fclose(f);
    if (sf) { fclose(sf); printf("stacks: %lu samples with less than 8 KB, %lu reads failed\n", shortn, failed); }
    printf("tid %lu of %d threads (%.0f %% busy in the first second), %lu samples in %.1f s, the thread ran %.1f s of them\n",
           tid[best], n, 100 * bestd, (unsigned long)got, wall, used);
    return 0;
}
