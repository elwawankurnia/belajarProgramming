/*
 * info_gambar.c - menampilkan detail file gambar JPEG dan PNG
 *
 * Kompilasi : gcc -std=c99 -Wall -O2 info_gambar.c -o info_gambar -lm
 *             (Windows/MinGW: gcc -std=c99 -Wall -O2 info_gambar.c -o info_gambar.exe)
 * Pakai     : tanpa argumen -> periksa semua JPEG/PNG di folder program
 *             ./info_gambar foto1.jpg  -> periksa file tertentu saja
 */
#define _DEFAULT_SOURCE   /* untuk readlink() di Linux */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <ctype.h>
#include <dirent.h>
#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#else
#include <unistd.h>
#endif

#define MAKS_PATH 4096

/* ---------- pembacaan angka ---------- */
static uint32_t rd(const uint8_t *p, int n, int le)
{
    uint32_t v = 0;
    for (int i = 0; i < n; i++)
        v = (v << 8) | p[le ? n - 1 - i : i];
    return v;
}

static int cari(const uint8_t *d, size_t n, const char *s)
{
    size_t m = strlen(s);
    for (size_t i = 0; i + m <= n; i++)
        if (d[i] == (uint8_t)s[0] && memcmp(d + i, s, m) == 0)
            return 1;
    return 0;
}

/* ---------- MD5 (RFC 1321) ---------- */
static void md5(const uint8_t *d, size_t n, uint8_t out[16])
{
    static const int s[16] = {7,12,17,22, 5,9,14,20, 4,11,16,23, 6,10,15,21};
    uint32_t h[4] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
    size_t total = ((n + 8) / 64 + 1) * 64;

    for (size_t off = 0; off < total; off += 64) {
        uint8_t blk[64];
        for (int i = 0; i < 64; i++) {
            size_t p = off + i;
            blk[i] = p < n ? d[p] : (p == n ? 0x80 : 0);
            if (p >= total - 8)
                blk[i] = (uint8_t)(((uint64_t)n * 8) >> (8 * (p - (total - 8))));
        }
        uint32_t a = h[0], b = h[1], c = h[2], e = h[3];
        for (int i = 0; i < 64; i++) {
            uint32_t f;
            int g;
            if (i < 16)      { f = (b & c) | (~b & e); g = i; }
            else if (i < 32) { f = (e & b) | (~e & c); g = (5 * i + 1) % 16; }
            else if (i < 48) { f = b ^ c ^ e;          g = (3 * i + 5) % 16; }
            else             { f = c ^ (b | ~e);       g = (7 * i) % 16; }
            uint32_t k = (uint32_t)floor(fabs(sin(i + 1.0)) * 4294967296.0);
            uint32_t x = a + f + k + rd(blk + 4 * g, 4, 1);
            int r = s[(i / 16) * 4 + i % 4];
            a = e; e = c; c = b;
            b += (x << r) | (x >> (32 - r));
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += e;
    }
    for (int i = 0; i < 16; i++)
        out[i] = (uint8_t)(h[i / 4] >> (8 * (i % 4)));
}

/* ---------- EXIF (struktur TIFF) ---------- */
static int jumlah_exif;

static void baca_ifd(const uint8_t *t, size_t n, uint32_t off, int le, int gps, int dalam)
{
    static const int uk[13] = {0,1,1,2,4,8,1,1,2,4,8,4,8};
    static const struct { int tag; const char *nama; } daftar[] = {
        {0x010F,"Merek kamera"}, {0x0110,"Model kamera"}, {0x0112,"Orientasi"},
        {0x0131,"Perangkat lunak"}, {0x0132,"Waktu diubah"},
        {0x9003,"Waktu dipotret"}, {0x829A,"Kecepatan rana (s)"},
        {0x829D,"Bukaan (f/)"}, {0x8827,"ISO"}, {0x920A,"Panjang fokus (mm)"},
        {0xC791,"Tag 51089 (ukuran)"}
    };
    static const char *nama_gps[7] = {0,"Lintang (U/S)","Lintang","Bujur (T/B)",
                                      "Bujur","Acuan ketinggian","Ketinggian"};

    if (dalam > 3 || off > n || n - off < 2) return;
    uint32_t jml = rd(t + off, 2, le);

    for (uint32_t i = 0; i < jml; i++) {
        size_t e = (size_t)off + 2 + 12 * (size_t)i;
        if (e + 12 > n) return;
        int tag = (int)rd(t + e, 2, le);
        int tipe = (int)rd(t + e + 2, 2, le);
        uint32_t cnt = rd(t + e + 4, 4, le);
        if (tipe < 1 || tipe > 12 || cnt > n) continue;
        size_t pjg = (size_t)cnt * uk[tipe];
        size_t pos = pjg <= 4 ? e + 8 : rd(t + e + 8, 4, le);
        if (pos > n || pjg > n - pos) continue;

        if (!gps && (tag == 0x8769 || tag == 0x8825)) {
            baca_ifd(t, n, rd(t + e + 8, 4, le), le, tag == 0x8825, dalam + 1);
            continue;
        }
        const char *nama = NULL;
        if (gps) {
            if (tag >= 1 && tag <= 6) nama = nama_gps[tag];
        } else {
            for (size_t k = 0; k < sizeof daftar / sizeof daftar[0]; k++)
                if (daftar[k].tag == tag) nama = daftar[k].nama;
        }
        if (!nama) continue;

        if (tag != 0xC791) jumlah_exif++;
        printf("  %-20s: ", nama);
        if (tipe == 2) {
            for (size_t k = 0; k < pjg && t[pos + k]; k++)
                putchar(t[pos + k] >= 32 && t[pos + k] < 127 ? t[pos + k] : '?');
        } else {
            for (uint32_t k = 0; k < cnt && k < 4; k++) {
                const uint8_t *p = t + pos + k * uk[tipe];
                if (tipe == 5 || tipe == 10) {
                    uint32_t a = rd(p, 4, le), b = rd(p + 4, 4, le);
                    double v = tipe == 10 ? (double)(int32_t)a / (int32_t)b
                                          : (double)a / b;
                    if (b) printf("%g ", v); else printf("- ");
                } else if (uk[tipe] <= 4) {
                    printf("%u ", (unsigned)rd(p, uk[tipe], le));
                }
            }
        }
        putchar('\n');
    }
}

static void baca_exif(const uint8_t *t, size_t n)
{
    if (n < 8) return;
    int le = t[0] == 'I';
    baca_ifd(t, n, rd(t + 4, 4, le), le, 0, 0);
}

/* ---------- JPEG ---------- */
static void baca_jpeg(const uint8_t *d, size_t n, uint32_t *w, uint32_t *h, int *kanal)
{
    size_t i = 2, icc = 0;
    printf("Format                : JPEG\n");
    while (i + 4 <= n && d[i] == 0xFF) {
        int m = d[i + 1];
        if (m == 0xFF) { i++; continue; }
        if (m == 0xDA) break;                   /* awal data gambar */
        size_t len = rd(d + i + 2, 2, 0);
        if (len < 2 || i + 2 + len > n) break;
        const uint8_t *p = d + i + 4;
        size_t isi = len - 2;

        if (m == 0xE0 && isi >= 12 && !memcmp(p, "JFIF", 5)) {
            printf("Versi JFIF            : %d.%02d\n", p[5], p[6]);
            printf("Kerapatan             : %u x %u %s\n", (unsigned)rd(p + 8, 2, 0),
                   (unsigned)rd(p + 10, 2, 0),
                   p[7] == 1 ? "DPI" : p[7] == 2 ? "per cm" : "(rasio)");
        } else if (m == 0xE1 && isi > 6 && !memcmp(p, "Exif\0\0", 6)) {
            printf("Blok EXIF             : ada\n");
            baca_exif(p + 6, isi - 6);
        } else if (m == 0xE2 && isi > 14 && !memcmp(p, "ICC_PROFILE", 12)) {
            icc += isi - 14;
        } else if (m == 0xDB) {                 /* tabel kuantisasi */
            size_t j = 0;
            while (j < isi) {
                int presisi = p[j] >> 4, id = p[j] & 15, b = presisi ? 2 : 1;
                unsigned jml = 0;
                if (j + 1 + 64 * (size_t)b > isi) break;
                for (int k = 0; k < 64; k++)
                    jml += rd(p + j + 1 + k * b, b, 0);
                printf("Tabel kuantisasi %d    : jumlah %u\n", id, jml);
                j += 1 + 64 * (size_t)b;
            }
        } else if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC
                   && isi >= 6) {
            *h = rd(p + 1, 2, 0);
            *w = rd(p + 3, 2, 0);
            *kanal = p[5];
            printf("Mode kompresi         : %s\n",
                   m == 0xC0 ? "baseline" : m == 0xC2 ? "progresif" : "lainnya");
            printf("Bit per kanal         : %d\n", p[0]);
        }
        i += 2 + len;
    }
    if (icc) printf("Profil warna ICC      : %zu byte\n", icc);
}

/* ---------- PNG ---------- */
static void baca_png(const uint8_t *d, size_t n, uint32_t *w, uint32_t *h, int *kanal)
{
    size_t i = 8;
    printf("Format                : PNG\n");
    while (i + 12 <= n) {
        size_t len = rd(d + i, 4, 0);
        if (len > n - i - 12) break;
        const uint8_t *t = d + i + 4, *p = d + i + 8;

        if (!memcmp(t, "IHDR", 4) && len >= 13) {
            static const int k[7] = {1,0,3,1,2,0,4};
            *w = rd(p, 4, 0);
            *h = rd(p + 4, 4, 0);
            *kanal = p[9] < 7 ? k[p[9]] : 0;
            printf("Bit per kanal         : %d\n", p[8]);
        } else if (!memcmp(t, "pHYs", 4) && len >= 9 && p[8] == 1) {
            printf("Kerapatan             : %.0f DPI\n", rd(p, 4, 0) * 0.0254);
        } else if (!memcmp(t, "eXIf", 4)) {
            printf("Blok EXIF             : ada\n");
            baca_exif(p, len);
        } else if (!memcmp(t, "iCCP", 4)) {
            printf("Profil warna ICC      : ada\n");
        }
        i += 12 + len;
    }
}

/* ---------- asal-usul ---------- */
static void cek_asal(const uint8_t *d, size_t n)
{
    int c2pa = cari(d, n, "c2pa");
    printf("\nAsal-usul\n");
    printf("  Catatan C2PA        : %s\n", c2pa ? "ADA (belum diverifikasi)" : "tidak ditemukan");
    if (cari(d, n, "trainedAlgorithmicMedia"))
        printf("  Penanda AI          : media hasil algoritma AI\n");
    if (cari(d, n, "ChatGPT"))     printf("  Disebut             : ChatGPT\n");
    if (cari(d, n, "Photoshop"))   printf("  Disebut             : Photoshop\n");
    if (jumlah_exif == 0)
        printf("  Data kamera/GPS     : tidak ada\n");
}

static const char *nama_dasar(const char *path)
{
    const char *hasil = path;
    for (; *path; path++)
        if (*path == '/' || *path == '\\')
            hasil = path + 1;
    return hasil;
}

static void proses(const char *nama)
{
    FILE *f = fopen(nama, "rb");
    if (!f) { perror(nama); return; }

    long uk = -1;
    if (fseek(f, 0, SEEK_END) == 0) uk = ftell(f);
    if (uk < 8 || uk > 200L * 1024 * 1024) {
        fprintf(stderr, "%s: ukuran file tidak didukung\n", nama);
        fclose(f);
        return;
    }
    rewind(f);
    size_t n = (size_t)uk;
    uint8_t *d = malloc(n);
    if (!d || fread(d, 1, n, f) != n) {
        fprintf(stderr, "%s: gagal membaca\n", nama);
        free(d);
        fclose(f);
        return;
    }
    fclose(f);

    uint8_t hash[16];
    md5(d, n, hash);
    printf("\n========================================\n");
    printf("Nama file             : %s\n", nama_dasar(nama));
    printf("Ukuran file           : %zu byte (%.1f KB)\n", n, n / 1024.0);
    printf("MD5                   : ");
    for (int i = 0; i < 16; i++) printf("%02x", hash[i]);
    putchar('\n');

    /* pola nama kamera: IMG_YYYYMMDD_HHMMSS */
    const char *b = strstr(nama_dasar(nama), "IMG_");
    int th, bl, tg, j, mn, dt;
    if (b && sscanf(b, "IMG_%4d%2d%2d_%2d%2d%2d", &th, &bl, &tg, &j, &mn, &dt) == 6)
        printf("Waktu dari nama file  : %02d-%02d-%04d %02d:%02d:%02d\n",
               tg, bl, th, j, mn, dt);

    uint32_t w = 0, h = 0;
    int kanal = 0;
    jumlah_exif = 0;
    if (d[0] == 0xFF && d[1] == 0xD8)
        baca_jpeg(d, n, &w, &h, &kanal);
    else if (!memcmp(d, "\x89PNG\r\n\x1a\n", 8))
        baca_png(d, n, &w, &h, &kanal);
    else {
        printf("Format                : tidak dikenali (hanya JPEG/PNG)\n");
        free(d);
        return;
    }

    if (w && h) {
        uint32_t a = w, c = h;
        while (c) { uint32_t s = a % c; a = c; c = s; }
        printf("Dimensi               : %u x %u piksel\n", (unsigned)w, (unsigned)h);
        printf("Megapiksel            : %.2f MP\n", (double)w * h / 1e6);
        printf("Rasio aspek           : %u:%u\n", (unsigned)(w / a), (unsigned)(h / a));
        printf("Jumlah kanal          : %d\n", kanal);
        printf("Rasio kompresi        : sekitar %.1f : 1\n", (double)w * h * kanal / n);
    }
    cek_asal(d, n);
    free(d);
}

/* ---------- pemindaian folder ---------- */

/* Mengisi 'folder' dengan folder tempat program ini berada */
static void folder_program(const char *argv0, char *folder, size_t uk)
{
    int ok = 0;
#ifdef _WIN32
    DWORD n = GetModuleFileNameA(NULL, folder, (DWORD)uk);
    ok = n > 0 && n < uk;
#elif defined(__APPLE__)
    uint32_t n = (uint32_t)uk;
    ok = _NSGetExecutablePath(folder, &n) == 0;
#else
    ssize_t n = readlink("/proc/self/exe", folder, uk - 1);
    if (n > 0 && (size_t)n < uk - 1) {
        folder[n] = '\0';
        ok = 1;
    }
#endif
    if (!ok)
        snprintf(folder, uk, "%s", argv0);

    char *akhir = folder + (nama_dasar(folder) - folder);
    if (akhir == folder)
        snprintf(folder, uk, "./");
    else
        *akhir = '\0';             /* sisakan pemisah folder di ujung */
}

static int file_gambar(const char *nama)
{
    const char *titik = strrchr(nama, '.');
    char e[8] = {0};
    if (!titik || strlen(titik) > 5) return 0;
    for (int i = 0; titik[i]; i++)
        e[i] = (char)tolower((unsigned char)titik[i]);
    return !strcmp(e, ".jpg") || !strcmp(e, ".jpeg") || !strcmp(e, ".png");
}

static void pindai(const char *folder)
{
    DIR *dir = opendir(folder);
    if (!dir) { perror(folder); return; }

    printf("Memeriksa folder: %s\n", folder);
    struct dirent *isi;
    int jumlah = 0;
    while ((isi = readdir(dir)) != NULL) {
        if (!file_gambar(isi->d_name)) continue;
        char path[MAKS_PATH];
        int n = snprintf(path, sizeof path, "%s%s", folder, isi->d_name);
        if (n < 0 || (size_t)n >= sizeof path) continue;
        proses(path);
        jumlah++;
    }
    closedir(dir);
    printf("\nSelesai. Jumlah file gambar: %d\n", jumlah);
}

int main(int argc, char *argv[])
{
    if (argc > 1) {
        for (int i = 1; i < argc; i++)
            proses(argv[i]);
        return 0;
    }

    char folder[MAKS_PATH];
    folder_program(argv[0], folder, sizeof folder);
    pindai(folder);

#ifdef _WIN32
    printf("Tekan Enter untuk keluar...");   /* agar jendela tidak langsung tertutup */
    getchar();
#endif
    return 0;
}
