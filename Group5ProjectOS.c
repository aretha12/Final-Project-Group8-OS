#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
static void jeda(int ms) { Sleep(ms); }
static void siapkan_terminal(void) {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (GetConsoleMode(h, &mode))
        SetConsoleMode(h, mode | 0x0004);
}
#else
#include <time.h>
static void jeda(int ms) {
    struct timespec t = { ms / 1000, (ms % 1000) * 1000000L };
    nanosleep(&t, NULL);
}
static void siapkan_terminal(void) {}
#endif

#define MAKS            8
#define QUANTUM_AWAL    100
#define QUANTUM_MIN     20   
#define QUANTUM_MAKS    200  
#define OVERHEAD_CS     5   
#define JEDA_FRAME      50

typedef enum { READY, RUNNING, BLOCKED, DONE } State;
static const char *NAMA_STATE[] = { "READY", "RUNNING", "BLOCKED (I/O)", "FINISH" };

typedef struct {
    const char *nama, *tipe;
    int burst;
    int cpu_burst;
    int io_lama;
    int sisa, sisa_cpu_burst, sisa_io;
    int tunggu, respons, selesai;
    State state;
} Proses;

typedef struct {
    double turnaround, tunggu, respons, utilisasi;
    int switches, makespan;
} Hasil;

typedef struct {
    int data[MAKS], depan, n;
} Antrian;

static void masuk(Antrian *q, int x) { q->data[(q->depan + q->n++) % MAKS] = x; }
static int keluar(Antrian *q) {
    int x = q->data[q->depan];
    q->depan = (q->depan + 1) % MAKS;
    q->n--;
    return x;
}

static void tik(Proses p[], int n, Antrian *q, int *waktu) {
    (*waktu)++;
    for (int i = 0; i < n; i++) {
        if (p[i].state == READY) {
            p[i].tunggu++;
        } else if (p[i].state == BLOCKED && --p[i].sisa_io == 0) {
            p[i].state = READY;
            p[i].sisa_cpu_burst = p[i].cpu_burst;
            masuk(q, i);
        }
    }
}

static void tampilkan(const Proses p[], int n, int waktu, int cur, int prev,
                      double usage, double util, const char *aksi,
                      const char *kejadian) {
    printf("\033[H\033[J");
    printf("--- SIMULASI TIME-SHARING (Quantum Dinamis) ---\n");
    printf("Waktu simulasi     : %d ms\n", waktu);
    printf("Kejadian           : %s\n\n", kejadian);
    printf("Current Quantum    : %d ms\n", cur);
    if (prev > 0) printf("Previous Quantum   : %d ms\n", prev);
    else          printf("Previous Quantum   : -\n");
    if (usage >= 0) printf("CPU Usage (slice)  : %.1f %%\n", usage);
    else            printf("CPU Usage (slice)  : -\n");
    printf("CPU Utilization    : %.1f %%  (keseluruhan)\n", util);
    printf("Quantum Adjustment : %s\n\n", aksi);
    printf("%-5s %-10s %6s %6s  %s\n", "PID", "Tipe", "Burst", "Sisa", "State");
    for (int i = 0; i < n; i++)
        printf("%-5s %-10s %6d %6d  %s\n", p[i].nama, p[i].tipe,
               p[i].burst, p[i].sisa, NAMA_STATE[p[i].state]);
    fflush(stdout);
    jeda(JEDA_FRAME);
}

static Hasil simulasi(const Proses asal[], int n, int dinamis, int overhead,
                      int animasi) {
    Proses p[MAKS];
    Antrian q = { {0}, 0, 0 };
    int waktu = 0, sibuk = 0, selesai = 0, switches = 0, terakhir = -1;
    int quantum = QUANTUM_AWAL, sebelumnya = 0;
    double usage = -1;
    const char *aksi = "-";
    char pesan[96];

    for (int i = 0; i < n; i++) {
        p[i] = asal[i];
        p[i].sisa = p[i].burst;
        p[i].sisa_cpu_burst = p[i].cpu_burst;
        p[i].sisa_io = p[i].tunggu = p[i].selesai = 0;
        p[i].respons = -1;
        p[i].state = READY;
        masuk(&q, i);
    }
    if (animasi)
        tampilkan(p, n, 0, quantum, 0, usage, 0, aksi, "Proses awal dibuat");

    while (selesai < n) {
        if (q.n == 0) {
            tik(p, n, &q, &waktu);
            continue;
        }
        int i = keluar(&q);
        p[i].state = RUNNING;
        if (i != terakhir) {
            for (int t = 0; t < overhead; t++) tik(p, n, &q, &waktu);
            switches++;
            terakhir = i;
        }
        if (p[i].respons < 0) p[i].respons = waktu;

        if (animasi) {
            snprintf(pesan, sizeof pesan, "%s (%s) mendapat CPU", p[i].nama, p[i].tipe);
            tampilkan(p, n, waktu, quantum, sebelumnya, usage,
                      waktu ? 100.0 * sibuk / waktu : 0, aksi, pesan);
        }

        int dipakai = 0;
        while (dipakai < quantum && p[i].sisa > 0 &&
               !(p[i].cpu_burst && p[i].sisa_cpu_burst == 0)) {
            tik(p, n, &q, &waktu);
            dipakai++;
            sibuk++;
            p[i].sisa--;
            if (p[i].cpu_burst) p[i].sisa_cpu_burst--;
        }

        const char *alasan;
        if (p[i].sisa == 0) {
            p[i].state = DONE;
            p[i].selesai = waktu;
            selesai++;
            alasan = "selesai";
        } else if (p[i].cpu_burst && p[i].sisa_cpu_burst == 0) {
            p[i].state = BLOCKED;
            p[i].sisa_io = p[i].io_lama;
            alasan = "menunggu I/O";
        } else {
            p[i].state = READY;
            masuk(&q, i);
            alasan = "quantum habis";
        }

        usage = 100.0 * dipakai / quantum;
        sebelumnya = quantum;
        if (dinamis) {
            if (usage < 40.0) {
                quantum = quantum * 120 / 100;
                aksi = "NAIK 20% (usage < 40%)";
            } else if (usage > 80.0) {
                quantum = quantum * 80 / 100;
                aksi = "TURUN 20% (usage > 80%)";
            } else {
                aksi = "TETAP (usage 40-80%)";
            }
            if (quantum < QUANTUM_MIN) { quantum = QUANTUM_MIN; aksi = "Tertahan di batas MIN"; }
            if (quantum > QUANTUM_MAKS) { quantum = QUANTUM_MAKS; aksi = "Tertahan di batas MAKS"; }
        }

        if (animasi) {
            snprintf(pesan, sizeof pesan, "%s memakai %d ms, %s", p[i].nama, dipakai, alasan);
            tampilkan(p, n, waktu, quantum, sebelumnya, usage,
                      100.0 * sibuk / waktu, aksi, pesan);
        }
    }

    Hasil h = { 0, 0, 0, 100.0 * sibuk / waktu, switches, waktu };
    for (int i = 0; i < n; i++) {
        h.turnaround += (double)p[i].selesai / n;
        h.tunggu     += (double)p[i].tunggu / n;
        h.respons    += (double)p[i].respons / n;
    }
    return h;
}

static void baris(const char *nama, double tetap, double dinamis) {
    double beda = tetap != 0 ? 100.0 * (dinamis - tetap) / tetap : 0;
    printf("%-24s %10.1f %10.1f %+9.1f%%\n", nama, tetap, dinamis, beda);
}

static void bandingkan(const char *judul, const Proses p[], int n, int overhead) {
    Hasil a = simulasi(p, n, 0, overhead, 0);
    Hasil b = simulasi(p, n, 1, overhead, 0);
    printf("\n--- %s (overhead %d ms) ---\n", judul, overhead);
    printf("%-24s %10s %10s %10s\n", "Metrik", "RR tetap", "Dinamis", "Selisih");
    baris("Rata2 turnaround (ms)", a.turnaround, b.turnaround);
    baris("Rata2 waiting (ms)", a.tunggu, b.tunggu);
    baris("Rata2 response (ms)", a.respons, b.respons);
    baris("Context switch", a.switches, b.switches);
    baris("Total waktu (ms)", a.makespan, b.makespan);
    baris("Utilisasi CPU (%)", a.utilisasi, b.utilisasi);
}

int main(int argc, char **argv) {
    /* nama, tipe, total burst, CPU burst, lama I/O */
    const Proses campuran[] = {
        { .nama = "P1", .tipe = "CPU-bound", .burst = 800 },
        { .nama = "P2", .tipe = "I/O-bound", .burst = 200, .cpu_burst = 20, .io_lama = 150 },
        { .nama = "P3", .tipe = "Mixed",     .burst = 500, .cpu_burst = 70, .io_lama = 100 },
        { .nama = "P4", .tipe = "CPU-bound", .burst = 600 },
        { .nama = "P5", .tipe = "I/O-bound", .burst = 150, .cpu_burst = 30, .io_lama = 200 },
    };
    const Proses berat_cpu[] = {
        { .nama = "P1", .tipe = "CPU-bound", .burst = 800 },
        { .nama = "P2", .tipe = "CPU-bound", .burst = 600 },
        { .nama = "P3", .tipe = "CPU-bound", .burst = 400 },
        { .nama = "P4", .tipe = "CPU-bound", .burst = 700 },
    };
    const Proses berat_io[] = {
        { .nama = "P1", .tipe = "I/O-bound", .burst = 200, .cpu_burst = 20, .io_lama = 150 },
        { .nama = "P2", .tipe = "I/O-bound", .burst = 150, .cpu_burst = 30, .io_lama = 200 },
        { .nama = "P3", .tipe = "I/O-bound", .burst = 120, .cpu_burst = 10, .io_lama = 100 },
        { .nama = "P4", .tipe = "CPU-bound", .burst = 600 },
    };

    if (argc > 1 && strcmp(argv[1], "--uji") == 0) {
        const int oh[] = { 0, 5, 10 };
        for (int k = 0; k < 3; k++) {
            bandingkan("Campuran", campuran, 5, oh[k]);
            bandingkan("Dominan CPU", berat_cpu, 4, oh[k]);
            bandingkan("Dominan I/O", berat_io, 4, oh[k]);
        }
        return 0;
    }
    if (!(argc > 1 && strcmp(argv[1], "--cepat") == 0)) {
        siapkan_terminal();
        simulasi(campuran, 5, 1, OVERHEAD_CS, 1);
    }
    bandingkan("Campuran", campuran, 5, OVERHEAD_CS);
    return 0;
}