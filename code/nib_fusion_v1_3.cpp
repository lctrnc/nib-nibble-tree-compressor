// ============================================================================
// NIB FUSION v1.3 (nib_fusion_v1_3.cpp) — Single-File Standalone Lossless Codec
// Zero external headers (.h). Cxxdroid Bionic-safe (portable 64B allocator,
// no aligned_alloc dependency; supports both AArch64 & ARMv7 128-bit NEON).
//
// Compile commands:
//   Android / Cxxdroid / Termux (ARM64 NEON 128-bit):
//     clang++ -O3 -march=armv8.2-a -std=c++17 -pthread nib_fusion_v1_3.cpp -o nib
//   PC x86_64 (AVX2 / SSE2):
//     g++ -O3 -mavx2 -std=c++17 -pthread nib_fusion_v1_3.cpp -o nib
//
// v1.2: historia de bits por rama, 7 mezcladores y perfiles por tipo de dato (elegidos en una muestra). Formato NF13.
// v1.1 (sobre v1.01): paso del mezclador con 4 bits mas de precision (antes se
// redondeaba a cero en datos muy predecibles) + ausencias empaquetadas por nibble. Formato NF13.
//
// License: PolyForm Noncommercial 1.0.0 (incorporates ideas from Public Domain libzpaq 7.15)
// ============================================================================

#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <vector>
#include <string>
#include <algorithm>
#include <thread>
#include <atomic>
#include <chrono>
#include <iostream>
#include <sys/mman.h>

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
  #include <arm_neon.h>
  #if defined(__aarch64__)
    #define NIB_SIMD_TAG "ARM64 AArch64 NEON 128-bit (int16x8_t / uint8x16_t / int32x4_t)"
  #else
    #define NIB_SIMD_TAG "ARMv7 NEON 128-bit (int16x8_t / uint8x16_t / int32x4_t)"
  #endif
#elif defined(__AVX2__)
  #include <immintrin.h>
  #define NIB_SIMD_TAG "x86_64 AVX2 256-bit + SSE2 128-bit (epi16 / epi8 / epi32)"
#elif defined(__SSE2__)
  #include <emmintrin.h>
  #define NIB_SIMD_TAG "x86_64 SSE2 128-bit (epi16 / epi8 / epi32)"
#else
  #define NIB_SIMD_TAG "Portable Scalar Integer"
#endif

typedef uint8_t  u8;
typedef uint16_t u16;
typedef int16_t  i16;
typedef uint32_t u32;
typedef int32_t  i32;
typedef uint64_t u64;
typedef int64_t  i64;

// Portable 64-byte cache-line aligned allocator (works on all Android Bionic API levels, Cxxdroid, Linux, Windows, macOS)
static inline void* nib_alloc64(size_t bytes) {
    void* raw = std::malloc(bytes + 64 + sizeof(void*));
    if (!raw) { std::perror("malloc"); std::exit(1); }
    uintptr_t addr = ((uintptr_t)raw + sizeof(void*) + 63u) & ~(uintptr_t)63u;
    ((void**)addr)[-1] = raw;
    return (void*)addr;
}

static inline void nib_free64(void* aligned_ptr) {
    if (aligned_ptr) std::free(((void**)aligned_ptr)[-1]);
}

static constexpr int NC = 24;   // Flat L2 Order-1 + 23 hashed 64-byte nibble binary trees
static constexpr int NI = 80;   // 64 contiguous int16_t features = 8 x 128-bit NEON int16x8_t registers (128 B)
static constexpr int NM = 7;    // 4 specialized parallel integer SIMD mixers

static i16 ST_I[4096];
static u16 SQ_I[1537];
static u32 RT_I[1024];
static u32 CRC32_T[256];

static void init_globals() {
    static bool inited = false;
    if (inited) return;
    for (int i = 0; i < 4096; i++) {
        double p = (i + 0.5) / 4096.0;
        ST_I[i] = (i16)lrint(64.0 * std::log(p / (1.0 - p)));
    }
    for (int i = 0; i <= 1536; i++) {
        double x = (double)(i - 768) / 64.0;
        int q = (int)lrint(65536.0 / (1.0 + std::exp(-x)));
        SQ_I[i] = (u16)(q < 1 ? 1 : (q > 65535 ? 65535 : q));
    }
    for (int i = 0; i < 1024; i++) {
        RT_I[i] = (u32)(65536.0 / (i + 1.55));
    }
    for (u32 i = 0; i < 256; i++) {
        u32 c = i;
        for (int k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        CRC32_T[i] = c;
    }
    inited = true;
}

static inline u32 crc32_buf(const u8* d, size_t n) {
    u32 c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) c = CRC32_T[(c ^ d[i]) & 0xFFu] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

static inline int squash64(i32 d) {
    if (d > 768) d = 768;
    if (d < -768) d = -768;
    return SQ_I[d + 768];
}

static const char BUILTIN_MICRO_CART[] =
    " the of and to in a is that for it as was with be by on not he i this are or his from at which "
    "but have an had they you were their one all we can her has there been if more when will would who "
    "so no out what up said about into than them some could other time only two may then do first any "
    "my now such like our over man me even most made after also did many before must through back years "
    " de la que el en y a los se del las un por con no una su para es al lo como mas o pero sus le ha "
    "The In It He This But For On With As When If From By At They We There She What One All Would "
    "tion ment ness able ible ence ance cion miento dad mente endo iendo ado ido ed ing er est ly "
    "n. v. adj. adv. pl. sing. cf. e.g. i.e. etc. Fig. Vol. No. Chapter Section Page Abstract "
    "#include <cstdio>\n#include <cstdlib>\n#include <cstdint>\n#include <cstring>\n#include <vector>\n"
    "int main(int argc, char** argv) {\n    if (argc < 2) return 0;\n    for (size_t i = 0; i < n; ++i) {\n"
    "        const uint8_t c = buf[i];\n        if (c == 0) continue;\n    }\n    return 0;\n}\n"
    "static inline void struct class public private template typename namespace std::vector const char* "
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<html><head><title></title></head><body><div class=\"\">\n"
    "</div><p></p><span></span><a href=\"https://\"></a><table><tr><td></td></tr></table></body></html>\n";

struct alignas(64) NibNode { u32 s[16]; };

static inline void reset_nib_node(NibNode* b, u32 ck) {
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
    uint32x4_t half = vdupq_n_u32((1u << 31) | 1u);
    vst1q_u32(&b->s[0], half);
    vst1q_u32(&b->s[4], half);
    vst1q_u32(&b->s[8], half);
    vst1q_u32(&b->s[12], half);
    b->s[0] = ck;
#elif defined(__SSE2__)
    __m128i half = _mm_set1_epi32((int)((1u << 31) | 1u));
    _mm_store_si128((__m128i*)&b->s[0], half);
    _mm_store_si128((__m128i*)&b->s[4], half);
    _mm_store_si128((__m128i*)&b->s[8], half);
    _mm_store_si128((__m128i*)&b->s[12], half);
    b->s[0] = ck;
#else
    b->s[0] = ck;
    for (int k = 1; k < 16; k++) b->s[k] = (1u << 31) | 1u;
#endif
}

static inline int scan_match_back_simd(const u8* a_end, const u8* b_end, int max_l) {
    int l = 0;
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
    while (l + 16 <= max_l) {
        uint8x16_t va = vld1q_u8(a_end - l - 16);
        uint8x16_t vb = vld1q_u8(b_end - l - 16);
        uint8x16_t eq = vceqq_u8(va, vb);
  #if defined(__aarch64__)
        if (vminvq_u8(eq) == 0xFF) l += 16;
        else break;
  #else
        uint64x2_t eq64 = vreinterpretq_u64_u8(eq);
        if ((vgetq_lane_u64(eq64, 0) & vgetq_lane_u64(eq64, 1)) == ~0ULL) l += 16;
        else break;
  #endif
    }
#elif defined(__SSE2__)
    while (l + 16 <= max_l) {
        __m128i va = _mm_loadu_si128((const __m128i*)(a_end - l - 16));
        __m128i vb = _mm_loadu_si128((const __m128i*)(b_end - l - 16));
        if (_mm_movemask_epi8(_mm_cmpeq_epi8(va, vb)) == 0xFFFF) l += 16;
        else break;
    }
#endif
    while (l < max_l && a_end[-1 - l] == b_end[-1 - l]) l++;
    return l;
}

struct IntAPM {
    std::vector<u16> t;
    u32 idx = 0;
    explicit IntAPM(u32 n) : t(n * 33) {
        u16 init_row[33];
        for (int j = 0; j < 33; j++) init_row[j] = (u16)squash64((j - 16) * 32);
        for (u32 a = 0; a < n; a++) memcpy(&t[a * 33], init_row, sizeof(init_row));
    }
    inline int p(i32 d, u32 c) {
        if (d > 511) d = 511;
        if (d < -511) d = -511;
        int f = d + 512;
        int j = f >> 5;
        int w = f & 31;
        u32 base = c * 33 + (u32)j;
        idx = base + (u32)(w > 16);
        return ((int)t[base] * (32 - w) + (int)t[base + 1] * w) >> 5;
    }
    inline void up(int y) {
        int g = y ? 65535 : 0;
        t[idx] = (u16)((int)t[idx] + ((g - (int)t[idx]) >> 6));
    }
};

struct IntMix2 {
    std::vector<u16> w;
    u32 cxt = 0;
    int p0 = 32768, p1 = 32768, pout = 32768;
    explicit IntMix2(size_t n) : w(n, 32768) {}
    inline int mix(int a, int b, u32 c) {
        cxt = c & (u32)(w.size() - 1);
        p0 = a; p1 = b;
        i64 wt = w[cxt];
        pout = (int)((wt * (i64)a + (65536 - wt) * (i64)b) >> 16);
        return pout;
    }
    inline void up(int y, int rate = 20) {
        i64 err = (((i64)(y ? 65535 : 0) - (i64)pout) * rate) >> 5;
        i64 nw = (i64)w[cxt] + ((err * (i64)(p0 - p1) + (1 << 13)) >> 14);
        if (nw < 0) nw = 0;
        if (nw > 65535) nw = 65535;
        w[cxt] = (u16)nw;
    }
};

static inline i32 dot64_epi16_neon(const i16* __restrict x, const i16* __restrict w) {
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
    int32x4_t acc0 = vdupq_n_s32(0), acc1 = vdupq_n_s32(0);
    int32x4_t acc2 = vdupq_n_s32(0), acc3 = vdupq_n_s32(0);
    for (int j = 0; j < NI; j += 16) {
        int16x8_t x0 = vld1q_s16(x + j),     w0 = vld1q_s16(w + j);
        int16x8_t x1 = vld1q_s16(x + j + 8), w1 = vld1q_s16(w + j + 8);
        acc0 = vmlal_s16(acc0, vget_low_s16(x0),  vget_low_s16(w0));
        acc1 = vmlal_s16(acc1, vget_high_s16(x0), vget_high_s16(w0));
        acc2 = vmlal_s16(acc2, vget_low_s16(x1),  vget_low_s16(w1));
        acc3 = vmlal_s16(acc3, vget_high_s16(x1), vget_high_s16(w1));
    }
    int32x4_t tot = vaddq_s32(vaddq_s32(acc0, acc1), vaddq_s32(acc2, acc3));
  #if defined(__aarch64__)
    return vaddvq_s32(tot);
  #else
    int32x2_t p = vadd_s32(vget_low_s32(tot), vget_high_s32(tot));
    return vget_lane_s32(vpadd_s32(p, p), 0);
  #endif
#elif defined(__AVX2__)
    __m256i s256 = _mm256_setzero_si256();
    for (int j = 0; j < NI; j += 16) s256 = _mm256_add_epi32(s256, _mm256_madd_epi16(_mm256_load_si256((const __m256i*)(x + j)), _mm256_load_si256((const __m256i*)(w + j))));
    __m128i s128 = _mm_add_epi32(_mm256_castsi256_si128(s256), _mm256_extracti128_si256(s256, 1));
    s128 = _mm_add_epi32(s128, _mm_shuffle_epi32(s128, _MM_SHUFFLE(1, 0, 3, 2)));
    s128 = _mm_add_epi32(s128, _mm_shuffle_epi32(s128, _MM_SHUFFLE(2, 3, 0, 1)));
    return _mm_cvtsi128_si32(s128);
#elif defined(__SSE2__)
    __m128i acc = _mm_setzero_si128();
    for (int j = 0; j < NI; j += 8) {
        acc = _mm_add_epi32(acc, _mm_madd_epi16(_mm_load_si128((const __m128i*)(x + j)),
                                                _mm_load_si128((const __m128i*)(w + j))));
    }
    acc = _mm_add_epi32(acc, _mm_shuffle_epi32(acc, _MM_SHUFFLE(1, 0, 3, 2)));
    acc = _mm_add_epi32(acc, _mm_shuffle_epi32(acc, _MM_SHUFFLE(2, 3, 0, 1)));
    return _mm_cvtsi128_si32(acc);
#else
    i32 s = 0;
    for (int j = 0; j < NI; j++) s += (i32)x[j] * (i32)w[j];
    return s;
#endif
}

static inline void update64_epi16_neon(const i16* __restrict x, i32* __restrict w32, i16* __restrict w16, i32 e) {
    if (e == 0) return;
#if defined(__ARM_NEON) || defined(__ARM_NEON__)
    int32x4_t ve = vdupq_n_s32(e), v512 = vdupq_n_s32(8192);
    int32x4_t vmax = vdupq_n_s32(524287), vmin = vdupq_n_s32(-524287);
    for (int j = 0; j < NI; j += 8) {
        int16x8_t vx = vld1q_s16(x + j);
        int32x4_t dl = vshrq_n_s32(vmlaq_s32(v512, vmovl_s16(vget_low_s16(vx)),  ve), 14);
        int32x4_t dh = vshrq_n_s32(vmlaq_s32(v512, vmovl_s16(vget_high_s16(vx)), ve), 14);
        int32x4_t wl = vminq_s32(vmax, vmaxq_s32(vmin, vaddq_s32(vld1q_s32(w32 + j),     dl)));
        int32x4_t wh = vminq_s32(vmax, vmaxq_s32(vmin, vaddq_s32(vld1q_s32(w32 + j + 4), dh)));
        vst1q_s32(w32 + j,     wl);
        vst1q_s32(w32 + j + 4, wh);
        int16x8_t pk = vcombine_s16(vshrn_n_s32(wl, 8), vshrn_n_s32(wh, 8));
        vst1q_s16(w16 + j, pk);
    }
#elif defined(__AVX2__)
    __m256i ve = _mm256_set1_epi32(e), v512 = _mm256_set1_epi32(8192);
    __m256i vmax = _mm256_set1_epi32(524287), vmin = _mm256_set1_epi32(-524287);
    for (int j = 0; j < NI; j += 16) {
        __m256i xl = _mm256_cvtepi16_epi32(_mm_load_si128((const __m128i*)(x + j)));
        __m256i xh = _mm256_cvtepi16_epi32(_mm_load_si128((const __m128i*)(x + j + 8)));
        __m256i dl = _mm256_srai_epi32(_mm256_add_epi32(_mm256_mullo_epi32(xl, ve), v512), 14);
        __m256i dh = _mm256_srai_epi32(_mm256_add_epi32(_mm256_mullo_epi32(xh, ve), v512), 14);
        __m256i wl = _mm256_min_epi32(vmax, _mm256_max_epi32(vmin, _mm256_add_epi32(_mm256_load_si256((const __m256i*)(w32 + j)),     dl)));
        __m256i wh = _mm256_min_epi32(vmax, _mm256_max_epi32(vmin, _mm256_add_epi32(_mm256_load_si256((const __m256i*)(w32 + j + 8)), dh)));
        _mm256_store_si256((__m256i*)(w32 + j),     wl);
        _mm256_store_si256((__m256i*)(w32 + j + 8), wh);
        __m256i pk = _mm256_packs_epi32(_mm256_srai_epi32(wl, 8), _mm256_srai_epi32(wh, 8));
        _mm256_store_si256((__m256i*)(w16 + j), _mm256_permute4x64_epi64(pk, _MM_SHUFFLE(3, 1, 2, 0)));
    }
#else
    for (int j = 0; j < NI; j++) {
        i32 nw = w32[j] + (((i32)x[j] * e + 8192) >> 14);
        if (nw > 524287) nw = 524287;
        if (nw < -524287) nw = -524287;
        w32[j] = nw;
        w16[j] = (i16)(nw >> 8);
    }
#endif
}

struct FusionModel {
    int BITS;
    u32 S = 4;
    int LIM = 127;
    bool be = false;
    int prof = 0;      // 0 texto, 1 imagen 16 bits, 2 programa, 3 registros
    i32 lr_min = 80;

    NibNode* arena = nullptr;
    size_t arena_bytes = 0;
    NibNode* T[NC];
    NibNode* cur[NC];
    u32 h[NC];

    std::vector<u32> o0;
    std::vector<u32> o1_flat;
    std::vector<u8>  buf;
    std::vector<u32> mh;
    u32 mp = 0;
    int ml = 0, mb = -1;

    i32* W32[NM] = {nullptr};
    i16* W16[NM] = {nullptr};
    size_t W_rows[NM] = { 256 * 3 * 4, 2048, 1024, 2048, 2048, 2048, 2048 };

    alignas(64) i16 x[NI];
    u32 mix_c[NM];
    i32 dotp[NM];
    int pp[NM];

    std::vector<i32> W2;
    u32 w2c = 0;
    int pf = 32768;

    std::vector<u32> MM;
    u32 mmi = 0;
    IntAPM a1, a2;
    IntMix2 mix2;
    std::vector<u32> I1, I2;

    // Ausencias (A. S. Pirolo): 2 bits por rama = se vio un 0 / se vio un 1,
    // en 4 contextos de palabra. Las 15 ramas de un nibble van juntas en un u32: 4 accesos por nibble, no por bit.
    std::vector<u32> seen;
    u32 seen_mask = 0;
    u32* sw[4] = {nullptr, nullptr, nullptr, nullptr};

    int c0 = 1, nb = 0;
    u32 c4 = 0, c8 = 0;
    u32 word = 0, pw = 0, ppw = 0, hw2 = 0, hw1 = 0;
    u8  word_len = 0, cap_state = 0;
    u32 dist_nl = 255;

    std::vector<u32> icm = std::vector<u32>(NC * 512, 1u << 31);
    u32* ip[NC];
    u32 rnd = 12345;
    u32* np[NC];
    u32* n0;
    u32* n1;
    u64 pos = 0;
    int po = 32768;
    i32 lr_i = 983;

    FusionModel(int bits, u32 stride, size_t reserve_n, int profile = 0, bool bigend = false)
        : BITS(bits), S(stride ? stride : 4), be(bigend), prof(profile),
          o0(512, 1u << 31),
          o1_flat(256 * 256, 1u << 31),
          mh(1 << 21, 0),
          W2(512 * NM, 65536 / NM),
          MM(128, 1u << 31),
          a1(65536), a2(65536),
          mix2(8192),
          I1(256, 0), I2(65536, 0)
    {
        size_t per_tab = sizeof(NibNode) << BITS;
        arena_bytes = per_tab * (NC - 1);
        arena = (NibNode*)mmap(0, arena_bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (arena == MAP_FAILED) { std::perror("mmap"); std::exit(1); }
        T[0] = nullptr;
        for (int i = 1; i < NC; i++) T[i] = arena + ((size_t)(i - 1) << BITS);

        for (int m = 0; m < NM; m++) {
            size_t cnt = W_rows[m] * NI;
            W32[m] = (i32*)nib_alloc64(cnt * sizeof(i32));
            W16[m] = (i16*)nib_alloc64(cnt * sizeof(i16));
            for (size_t j = 0; j < cnt; j++) {
                int iv = (j % NI) >= 72 ? 5120 : ((j % NI) % 3 == 1 ? 2560 : 5120);
                W32[m][j] = iv;
                W16[m][j] = (i16)(iv >> 8);
            }
        }
        memset(x, 0, sizeof(x));
        buf.reserve(reserve_n + 64);
        seen.assign((size_t)4 << (BITS + 2), 0);
        seen_mask = (1u << (BITS + 2)) - 1;
        if (const char* e = getenv("LRM")) lr_min = atoi(e);
        ctx();
        sel();
        predict();
    }

    ~FusionModel() {
        if (arena && arena != MAP_FAILED) munmap(arena, arena_bytes);
        for (int m = 0; m < NM; m++) {
            nib_free64(W32[m]);
            nib_free64(W16[m]);
        }
    }

    static inline u32 H(u32 a, u32 b) {
        u64 z = (a * 0x9E3779B97F4A7C15ull) ^ ((u64)b * 0xD6E8FEB86659FD93ull);
        z ^= z >> 32;
        z *= 0xD6E8FEB86659FD93ull;
        z ^= z >> 29;
        return (u32)(z >> 16);
    }

    inline u32 at(u32 k) const { return (k && pos >= k) ? buf[pos - k] : 0; }   // k = 0 seria el byte aun no codificado

    inline void ctx() {
        u32 c1 = c4 & 255;
        h[0]  = 0;
        h[1]  = H(c4 & 0xffff, 2);
        h[2]  = H(c4 & 0xffffff, 3);
        h[3]  = H(c4, 4);
        h[4]  = H(c4, (c8 & 0xff) * 16 + 5);
        h[5]  = H(c4, (c8 & 0xffff) * 16 + 6);
        h[6]  = H(word, c1 * 16 + 7);
        h[7]  = H(word, pw * 31 + 8);
        h[8]  = H(c4 & 0xffff00, 9);
        h[9]  = H(c4 & 0xff0000ff, 10);
        h[10] = H(c4 & 0xf0f0f0ff, 11);
        h[11] = H(H(c4, c8), 12);

        hw2 = H(word, pw); hw1 = H(word, c1);

        u32 R = S, N = at(R), N1 = at(R - 1), al4 = (u32)(pos & 3);
        int g = (int)at(2) + (int)N - (int)at(R + 2);
        g = g < 0 ? 0 : (g > 255 ? 255 : g);
        h[12] = H(N | ((u32)(pos % R) << 8), 13);
        h[13] = H(N | (c1 << 8) | (N1 << 16), 14);
        h[14] = H((u32)g | ((at(1) >> 4) << 8) | ((N >> 5) << 12) | (((u32)(pos & 1)) << 16), 15);
        h[15] = H((c4 >> 24) | ((c8 >> 24) << 8) | (al4 << 16), 16);
        h[16] = H(H((c4 & (al4 ? ((1u << (8 * al4)) - 1) : 0)), al4), H(c4 >> 24, 17));
        h[17] = H((u32)(pos % R) | (at(2 * R) << 16) | (N << 24), 18);

        u32 t1 = I1[c1], t2 = I2[c4 & 0xffff];
        h[18] = H(t1 & 0xffffff, (c1 << 8) | 19);
        h[19] = H(t2 & 0xffff, ((c4 & 0xffff) << 8) | 20);
        h[20] = H(t2 & 0xffffff, 21);
        h[21] = H(H(word, pw), H(ppw, 22));

        u32 nl_bin = dist_nl < 16 ? dist_nl : (16 + std::min(47u, (dist_nl - 16) >> 2));
        h[22] = H((c4 & 0xffff) | (nl_bin << 16), 23);
        h[23] = H(word ^ (pw * 131u), ((u32)cap_state << 12) | ((u32)std::min((u8)15, word_len) << 8) | c1);
        if (prof == 1) {            // vecinos como enteros de 16 bits
            u32 o = (u32)(pos & 1);
            auto V = [&](u32 k) -> int { u32 a = at(k + o), b = at(k + o - 1); return (int)(be ? (a << 8 | b) : (b << 8 | a)); };
            int W = V(2), Nn = V(R), NW = V(R + 2), NE = V(R - 2), WW = V(4), NN = V(2 * R), NNE = V(2 * R - 2);
            u32 k = o ? (c1 + 1) : 0;
            auto P = [&](int v, u32 id) { return H((u32)(v & 0xffff), k * 64 + id); };
            h[5]  = P(W + Nn - NW, 31);
            h[6]  = P((W + Nn + 1) >> 1, 32);
            h[7]  = P(W + NE - Nn, 33);
            h[8]  = P((W + NE + 1) >> 1, 34);
            h[10] = P(Nn + NE - NNE, 35);
            h[11] = P((W * 3 - WW * 3 + V(6)), 36);
            h[21] = P((3 * (W + Nn) - 2 * NW + 2) >> 2, 37);
            h[22] = P(2 * Nn - NN, 38);
            h[23] = P((2 * W + Nn + NE + 2 - NW + Nn) >> 2, 39);
            h[4]  = H((u32)(W >> 2) | ((u32)(Nn >> 2) << 16), k * 64 + 40);
        } else if (prof == 2) {     // programas: opcodes y campos salteados
            h[6]  = H(c4 & 0xffff0000, 41);
            h[7]  = H((c4 & 0xff00) | (c8 << 16), 42);
            h[21] = H(c4 & 0x00ffff00, 43 + ((c8 & 0xff) << 8));
            h[22] = H(c4 & 0xf8f8f8f8, (c8 & 0xf8f8) * 64 + 44);
            h[23] = H((c4 & 0xffff00ff), 45);
            h[17] = H(c4 & 0xff000000, (c8 & 0xffff) * 64 + 46);
        } else if (prof == 3) {     // registros: columna y filas previas
            u32 col = (u32)(pos % R), N2 = at(2 * R), N3 = at(3 * R);
            h[6]  = H(N | N2 << 8 | N3 << 16, 51);
            h[7]  = H(col, c1 * 64 + 52);
            h[21] = H(col | N << 16 | N2 << 24, c1 * 64 + 53);
            h[22] = H(col, (c4 & 0xffff) * 64 + 54);
            h[23] = H((u32)((c1 - at(R + 1)) & 255) | N << 8, col * 64 + 55);
            h[10] = H((2 * N - N2) & 255, col * 64 + 56);
        }
    }

    inline void sel() {
        int nibctx = (nb >= 4) ? c0 : 0;
        u32 mask = (1u << BITS) - 1;
        const u32 aw[4] = { word, pw, hw2, hw1 };
        for (int j = 0; j < 4; j++) {
            sw[j] = &seen[(H(aw[j], (u32)nibctx + (u32)j * 512u) & seen_mask) + ((u32)j << (BITS + 2))];
            __builtin_prefetch(sw[j], 1, 1);
        }
        u32 ixs[NC], cks[NC];
        for (int i = 1; i < NC; i++) {
            u32 z = H(h[i], (u32)(nibctx + i * 977));
            ixs[i] = z & mask;
            cks[i] = (((z * 0x2545F491u) | 1u) ^ (h[i] * 2u)) | 1u;
            __builtin_prefetch(&T[i][ixs[i]], 1, 1);
        }
        for (int i = 1; i < NC; i++) {
            u32 ix = ixs[i], ck = cks[i];
            NibNode* b0 = &T[i][ix];
            if (b0->s[0] == ck) { cur[i] = b0; continue; }
            NibNode* b1 = &T[i][ix ^ 1];
            if (b1->s[0] == ck) { cur[i] = b1; continue; }
            NibNode* b2 = &T[i][(ix ^ 2) & mask];
            if (b2->s[0] == ck) { cur[i] = b2; continue; }

            u32 c0n = (b0->s[1] >> 8) & 15u, c1n = (b1->s[1] >> 8) & 15u, c2n = (b2->s[1] >> 8) & 15u;
            NibNode* victim = (c0n <= c1n && c0n <= c2n) ? b0 : (c1n <= c2n ? b1 : b2);
            reset_nib_node(victim, ck);
            cur[i] = victim;
        }
    }

    inline void predict() {
        int k = (nb < 4) ? c0 : ((c0 & ((1 << (nb - 4)) - 1)) | (1 << (nb - 4)));
        u32 c1 = c4 & 255;

        n1 = &o1_flat[(c1 << 8) | c0];
        int cnt1 = *n1 & 1023;
        x[2] = 0;
        if (!cnt1) { x[0] = 0; x[1] = 0; }
        else {
            int q = *n1 >> 20;
            x[0] = ST_I[q];
            x[1] = (i16)(cnt1 > 3 ? ((q - 2048) >> 3) : (((q - 2048) * 3) >> 6));
        }
        int conf = 0;
        for (int i = 1; i < NC; i++) {
            u32* p = np[i] = &cur[i]->s[k];
            u32 hi = *p & 255u;
            ip[i] = &icm[(size_t)i * 512 + hi + (nb >= 4 ? 256 : 0)];
            if (hi == 1) { x[3 * i] = 0; x[3 * i + 1] = 0; x[3 * i + 2] = (i16)(ST_I[*ip[i] >> 20] >> 1); }
            else {
                int q = *p >> 20;
                if (i >= 2 && i < 6) conf++;
                x[3 * i]     = ST_I[q];
                x[3 * i + 1] = (i16)(hi > 7 ? ((q - 2048) >> 3) : (((q - 2048) * 3) >> 6));
                x[3 * i + 2] = ST_I[*ip[i] >> 20];
            }
        }
        n0 = &o0[c0];
        x[72] = ST_I[*n0 >> 20];
        x[73] = x[74] = 0;
        mb = -1;
        int lb = 0;
        if (ml > 0) {
            int e = buf[mp] | 256;
            if ((e >> (8 - nb)) == c0) {
                mb = (e >> (7 - nb)) & 1;
                lb = ml < 16 ? ml : (ml < 32 ? 16 + (ml - 16) / 4 : (ml < 64 ? 20 + (ml - 32) / 8 : (ml < 512 ? 24 + (ml - 64) / 64 : 31)));
                mmi = lb * 2;
                int q = MM[mmi] >> 20;
                i16 s = ST_I[q];
                i16 lin = (i16)((q - 2048) >> 3);
                x[73] = mb ? s : (i16)-s;
                x[74] = mb ? lin : (i16)-lin;
            } else ml = 0;
        }
        x[75] = 19;
        for (int j = 0; j < 4; j++) {
            u32 f = (*sw[j] >> (2 * k)) & 3u;
            x[76 + j] = (i16)(f == 1 ? -64 : (f == 2 ? 64 : 0));
        }

        mix_c[0] = (u32)c0 + 256u * (mb < 0 ? 0 : (lb < 16 ? 1 : 2)) + 768u * (u32)(pos & 3);
        mix_c[1] = c1 * 8u + (u32)nb;
        mix_c[2] = std::min(1023u, (u32)(conf * 32 + lb));
        u32 char_cls = (c1 >= 'a' && c1 <= 'z') ? 1u : ((c1 >= 'A' && c1 <= 'Z') ? 2u : (c1 == ' ' || c1 == '\n' ? 3u : 0u));
        mix_c[3] = (((char_cls | ((u32)(cap_state & 3) << 2) | ((dist_nl == 0 ? 1u : 0u) << 4)) << 5) | ((u32)(nb << 2) | (u32)(c0 & 3))) & 2047u;

        mix_c[4] = (((c4 >> 8) & 255u) << 3) | (u32)nb;
        mix_c[5] = (*np[1] & 255u) | ((*np[3] & 7u) << 8);
        mix_c[6] = (((u32)(pos % S) & 255u) << 3) | (u32)nb;
        for (int m = 0; m < NM; m++) {
            i32 sum = dot64_epi16_neon(x, &W16[m][mix_c[m] * NI]);
            i32 d = sum >> 8;
            if (d > 764) d = 764;
            if (d < -764) d = -764;
            dotp[m] = d;
            pp[m] = squash64(d);
        }

        w2c = ((u32)c0 + 256u * (word_len > 0)) * NM;
        i64 d2 = 0;
        for (int m = 0; m < NM; m++) d2 += (i64)W2[w2c + m] * (i64)dotp[m];
        i32 dm = (i32)(d2 >> 16);
        if (dm > 764) dm = 764;
        if (dm < -764) dm = -764;
        pf = squash64(dm);

        int q1 = a1.p(dm, (u32)c0 | (c1 << 8));
        int q2 = a2.p(dm, (H(c4 & 0xffff, 77) ^ ((u32)c0 * 0x9E37u)) & 0xffffu);
        int q_apm = (q1 + q2) >> 1;

        po = mix2.mix(pf, q_apm, ((u32)c0 << 4) | ((conf > 2 ? 1u : 0u) << 3) | ((mb >= 0 ? 1u : 0u) << 2) | (u32)(nb >> 1));
        if (po < 16) po = 16;
        if (po > 65520) po = 65520;
    }

    static inline void upd(u32& p, int y, int lim) {
        u32 n = p & 1023u;
        i64 t = y ? 0xFFFFFFFFll : 0ll;
        i64 v = p & ~1023u;
        v += ((t - v) >> 16) * (i64)RT_I[n];
        if (v < 0) v = 0;
        if (v > 0xFFFFFC00ll) v = 0xFFFFFC00ll;
        if (n < (u32)lim) n++;
        p = ((u32)v & ~1023u) | n;
    }

    static inline void updh(u32& p, int y, u32 rn) {
        static const u16 RL[16] = {42000,25600,18400,14300,11800,10000,7700,5700,3750,2790,1900,1440,970,730,490,490};
        static const u8  PL[16] = {0,0,0,0,0,1,1,2,2,3,3,4,4,5,5,31};   // sube de nivel con prob. 2^-PL
        u32 l = (p >> 8) & 15u, h = p & 255u;
        i64 v = p >> 12, t = y ? 0xFFFFF : 0;
        v += ((t - v) * (i64)RL[l]) >> 16;
        if (l < 15 && !(rn >> 8 & ((1u << PL[l]) - 1u))) l++;
        h = (h << 1) | (u32)y; if (h > 255u) h = (h & 127u) | 128u;
        p = ((u32)v << 12) | (l << 8) | h;
    }

    inline void update(int y) {
        int target = y ? 65535 : 0;
        {
            int k = (nb < 4) ? c0 : ((c0 & ((1 << (nb - 4)) - 1)) | (1 << (nb - 4)));
            for (int j = 0; j < 4; j++) *sw[j] |= 1u << (2 * k + y);
        }
        for (int m = 0; m < NM; m++) {
            i32 err = target - pp[m];
            i32 e = (i32)(((i64)err * (i64)lr_i) >> 8);
            size_t off = (size_t)mix_c[m] * NI;
            update64_epi16_neon(x, &W32[m][off], &W16[m][off], e);
        }
        {
            i64 err2 = target - pf;
            for (int m = 0; m < NM; m++) W2[w2c + m] += (i32)(((i64)dotp[m] * err2 * 131) >> 22);
        }
        mix2.up(y, 18);
        a1.up(y);
        a2.up(y);

        upd(*n1, y, 250);
        rnd = rnd * 1664525u + 1013904223u;
        for (int i = 1; i < NC; i++) { upd(*ip[i], y, 1000); updh(*np[i], y, rnd >> (i & 15)); }
        upd(*n0, y, 250);
        if (mb >= 0) { upd(MM[mmi], y == mb, 250); if (y != mb) ml = 0; }

        if (nb == 7 && lr_i > lr_min && ((pos & 255) == 255)) {
            lr_i -= std::max(1, lr_i >> 10);
            if (lr_i < lr_min) lr_i = lr_min;
        }

        c0 = (c0 << 1) | y;
        nb++;
        if (nb == 8) {
            u8 c = (u8)c0;
            buf.push_back(c);
            pos++;
            {
                u32& a = I1[c4 & 255]; a = (a << 8) | c;
                u32& b = I2[c4 & 0xffff]; b = (b << 8) | c;
            }
            c8 = (c8 << 8) | (c4 >> 24);
            c4 = (c4 << 8) | c;
            c0 = 1;
            nb = 0;

            if (c == '\n') dist_nl = 0;
            else if (dist_nl < 255) dist_nl++;

            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 128) {
                if (word_len == 0) cap_state = (c >= 'A' && c <= 'Z') ? 1 : 0;
                else if (c >= 'A' && c <= 'Z' && cap_state == 1) cap_state = 2;
                if (word_len < 255) word_len++;
                word = (word + (u32)(c >= 'A' && c <= 'Z' ? c + 32 : c) + 1) * 0x2F0B4C47u;
            } else if (word) {
                ppw = pw; pw = word; word = 0;
                word_len = 0; cap_state = 0;
            }

            u32 hh = H(c4, (c8 & 0xffff) + 99) >> 11;
            if (ml > 0) { mp++; if (ml < 65535) ml++; }
            else {
                mp = mh[hh];
                if (mp && mp < pos) {
                    int max_l = (int)std::min((u64)400, (u64)mp);
                    ml = scan_match_back_simd(buf.data() + mp, buf.data() + pos, max_l);
                    if (ml < 5) ml = 0;
                }
            }
            mh[hh] = (u32)pos;
            ctx();
            sel();
        } else if (nb == 4) {
            sel();
        }
        predict();
    }

    inline void warm_up(const u8* d, size_t n) {
        i32 saved = lr_i;
        for (size_t i = 0; i < n; i++) {
            u8 c = d[i];
            for (int k = 7; k >= 0; k--) update((c >> k) & 1);
        }
        lr_i = saved;
    }
};

struct RangeEnc {
    u32 a = 0, b = ~0u;
    std::vector<u8>& o;
    explicit RangeEnc(std::vector<u8>& o) : o(o) {}
    inline void e(int y, int p) {
        u32 m = a + (u32)(((u64)(b - a) * (u32)p) >> 16);
        if (y) b = m; else a = m + 1;
        while (!((a ^ b) >> 24)) { o.push_back((u8)(b >> 24)); a <<= 8; b = (b << 8) | 255u; }
    }
    inline void f() { for (int i = 0; i < 4; i++) { o.push_back((u8)(a >> 24)); a <<= 8; } }
};

struct RangeDec {
    u32 a = 0, b = ~0u, x = 0;
    const u8* d; size_t n, i = 0;
    RangeDec(const u8* d, size_t n) : d(d), n(n) { for (int k = 0; k < 4; k++) x = (x << 8) | g(); }
    inline u8 g() { return i < n ? d[i++] : 0; }
    inline int e(int p) {
        u32 m = a + (u32)(((u64)(b - a) * (u32)p) >> 16);
        int y = (x <= m);
        if (y) b = m; else a = m + 1;
        while (!((a ^ b) >> 24)) { a <<= 8; b = (b << 8) | 255u; x = (x << 8) | g(); }
        return y;
    }
};

static u32 detect_stride(const u8* d, size_t n) {
    if (n < 64) return 4;
    u32 best = 4;
    double bc = 1e30;
    size_t Q = n < 400000 ? n : 400000, o = (n - Q) / 2;
    int LG[256];
    for (int i = 0; i < 256; i++) { int k = 0; while ((1 << k) <= i) k++; LG[i] = k * 256; }
    for (u32 R = 3; R <= 8192 && R * 4 < n; R++) {
        double c = 0;
        size_t a = o > R ? o : R, m = 0, step = R < 256 ? 1 : 5;
        for (size_t i = a; i < o + Q; i += step, m++) {
            int e = (signed char)(d[i] - d[i - R]);
            c += LG[e < 0 ? -e : e];
        }
        c /= (m ? m : 1);
        if (c < bc * 0.995) { bc = c; best = R; }
    }
    return best;
}

static bool detect_x86_exe(const u8* d, size_t n) {
    if (n < 512) return false;
    if (d[0] == 'M' && d[1] == 'Z') {
        u32 o = d[60] | (d[61] << 8) | (d[62] << 16);
        if (o + 6 < n) { int k = d[o + 4] | (d[o + 5] << 8); return k == 0x14c || k == 0x8664; }
    }
    if (d[0] == 0x7f && d[1] == 'E') { int k = d[18] | (d[19] << 8); return k == 3 || k == 62; }
    return false;
}

static void transform_e8e9(u8* b, size_t sz, bool enc) {
    long n = (long)sz;
    for (long j = 0; j < n - 4; j++) {
        long i = enc ? (n - 5 - j) : j;
        if ((b[i] & 254) == 0xe8 && ((b[i + 4] + 1) & 254) == 0) {
            u32 a = (b[i + 1] | (b[i + 2] << 8) | (b[i + 3] << 16)) + (enc ? (u32)i : -(u32)i);
            b[i + 1] = (u8)a; b[i + 2] = (u8)(a >> 8); b[i + 3] = (u8)(a >> 16);
        }
    }
}

// ZPAQ-style bucket sizing (`sb - 6` for 64-byte rows) + mobile-friendly multi-thread RAM cap (<= ~850 MB total)
static int choose_hbits(size_t total_bytes, int active_threads = 1) {
    if (const char* env = getenv("NB")) return std::clamp(atoi(env), 13, 20);
    int b = 14; // 16K * 64B = 1 MB per table (~23 MB total arena on <=256KB blocks -> zero page-fault lag!)
    size_t target_buckets = total_bytes / 4;
    while ((1ull << b) < target_buckets && b < 20) b++;
    while (active_threads > 1 && b > 14 && ((size_t)active_threads * (NC - 1) * (64ull << b)) > (850ull << 20)) {
        b--;
    }
    return b;
}

// ============================================================================
// Modo JPEG (v1.3): deshace el codigo Huffman de un JPEG baseline, modela los coeficientes DCT con mezcla de
// contextos y reconstruye el archivo original bit a bit. Si algo no se puede rehacer identico, se usa el modo general.
// Escrito desde la norma ITU-T T.81. La idea de recomprimir JPEG es conocida (PAQ8, packJPG, Lepton).
// ============================================================================
struct JpgInfo {
    int nc = 0, W = 0, H = 0, ri = 0, hmax = 1, vmax = 1, mx = 0, my = 0, pad = 1;
    int id[4], h[4], v[4], tq[4], td[4], ta[4], bw[4], bh[4];
    u16 q[4][64];
    bool hasq[4] = {false, false, false, false};
    struct Huf { bool ok = false; u8 bits[17]; u8 val[256]; int minc[18], maxc[18], ptr[18]; u16 code[256]; u8 len[256]; } hf[2][4];
    size_t scan0 = 0, scan1 = 0;
    std::vector<i16> co[4];
};
static const u8 JZZ[64] = {0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63};

static bool jpg_header(const u8* d, size_t n, JpgInfo& J) {
    if (n < 100 || d[0] != 0xFF || d[1] != 0xD8) return false;
    size_t p = 2; bool sof = false;
    while (p + 4 <= n) {
        if (d[p] != 0xFF) return false;
        int m = d[p + 1];
        if (m == 0xFF) { p++; continue; }
        size_t L = ((size_t)d[p + 2] << 8) | d[p + 3];
        if (L < 2 || p + 2 + L > n) return false;
        const u8* s = d + p + 4; size_t l = L - 2;
        if (m == 0xDB) {
            size_t i = 0;
            while (i < l) { int pq = s[i] >> 4, t = s[i] & 15; i++; if (t > 3 || pq > 1 || i + 64 * (pq + 1) > l) return false;
                for (int k = 0; k < 64; k++) { J.q[t][JZZ[k]] = pq ? (u16)(s[i] << 8 | s[i + 1]) : s[i]; i += pq + 1; } J.hasq[t] = true; }
        } else if (m == 0xC4) {
            size_t i = 0;
            while (i < l) { if (i + 17 > l) return false; int c = s[i] >> 4, t = s[i] & 15; if (c > 1 || t > 3) return false;
                JpgInfo::Huf& h = J.hf[c][t]; int tot = 0; h.bits[0] = 0; for (int k = 1; k <= 16; k++) tot += h.bits[k] = s[i + k];
                i += 17; if (tot > 256 || i + tot > l) return false;
                memcpy(h.val, s + i, tot); i += tot; memset(h.len, 0, 256);
                int code = 0, k = 0;
                for (int b = 1; b <= 16; b++) { h.ptr[b] = k; h.minc[b] = code; for (int j = 0; j < h.bits[b]; j++) { h.code[h.val[k]] = (u16)code++; h.len[h.val[k]] = (u8)b; k++; } h.maxc[b] = h.bits[b] ? code - 1 : -1; if (code > (1 << b)) return false; code <<= 1; }
                h.ok = true; }
        } else if (m == 0xC0 || m == 0xC1) {
            if (sof || l < 6 || s[0] != 8) return false;
            J.H = s[1] << 8 | s[2]; J.W = s[3] << 8 | s[4]; J.nc = s[5];
            if (!J.H || !J.W || (J.nc != 1 && J.nc != 3) || l < 6 + 3u * J.nc) return false;
            for (int c = 0; c < J.nc; c++) { J.id[c] = s[6 + 3 * c]; J.h[c] = s[7 + 3 * c] >> 4; J.v[c] = s[7 + 3 * c] & 15; J.tq[c] = s[8 + 3 * c];
                if (J.h[c] < 1 || J.h[c] > 4 || J.v[c] < 1 || J.v[c] > 4 || J.tq[c] > 3) return false; }
            if (J.nc == 1) J.h[0] = J.v[0] = 1;
            for (int c = 0; c < J.nc; c++) { J.hmax = std::max(J.hmax, J.h[c]); J.vmax = std::max(J.vmax, J.v[c]); }
            J.mx = (J.W + 8 * J.hmax - 1) / (8 * J.hmax); J.my = (J.H + 8 * J.vmax - 1) / (8 * J.vmax);
            for (int c = 0; c < J.nc; c++) { J.bw[c] = J.mx * J.h[c]; J.bh[c] = J.my * J.v[c]; }
            sof = true;
        } else if (m == 0xDD) { if (l < 2) return false; J.ri = s[0] << 8 | s[1]; }
        else if (m == 0xDA) {
            if (!sof || l < 1 || s[0] != J.nc || l < 4u + 2 * J.nc) return false;
            for (int c = 0; c < J.nc; c++) { if (s[1 + 2 * c] != J.id[c]) return false; J.td[c] = s[2 + 2 * c] >> 4; J.ta[c] = s[2 + 2 * c] & 15;
                if (J.td[c] > 3 || J.ta[c] > 3 || !J.hf[0][J.td[c]].ok || !J.hf[1][J.ta[c]].ok || !J.hasq[J.tq[c]]) return false; }
            if (s[1 + 2 * J.nc] != 0 || s[2 + 2 * J.nc] != 63 || s[3 + 2 * J.nc] != 0) return false;
            J.scan0 = p + 2 + L;
            size_t tb = 0; for (int c = 0; c < J.nc; c++) tb += (size_t)J.bw[c] * J.bh[c];
            if (tb > (1u << 23)) return false;
            for (int c = 0; c < J.nc; c++) J.co[c].assign((size_t)J.bw[c] * J.bh[c] * 64, 0);
            return true;
        } else if (m == 0xD8 || m == 0xD9 || (m >= 0xC2 && m <= 0xCF && m != 0xC8 && m != 0xCC)) return false;
        p += 2 + L;
    }
    return false;
}

static bool jpg_scan_decode(const u8* d, size_t n, JpgInfo& J) {
    size_t p = J.scan0; u32 bb = 0; int nb = 0; bool bad = false, padset = false;
    auto bit = [&]() -> int {
        if (!nb) { if (p >= n) { bad = true; return 0; } bb = d[p]; if (bb == 0xFF) { if (p + 1 >= n || d[p + 1] != 0) { bad = true; return 0; } p += 2; } else p++; nb = 8; }
        return (bb >> --nb) & 1; };
    auto huf = [&](const JpgInfo::Huf& h) -> int { int c = 0; for (int b = 1; b <= 16; b++) { c = c << 1 | bit(); if (bad) return 0; if (h.bits[b] && c <= h.maxc[b] && c >= h.minc[b]) return h.val[h.ptr[b] + c - h.minc[b]]; } bad = true; return 0; };
    auto ext = [&](int s) -> int { int v = 0; for (int i = 0; i < s; i++) v = v << 1 | bit(); return s && v < (1 << (s - 1)) ? v - (1 << s) + 1 : v; };
    auto align = [&]() { while (nb) { int b = bit(); if (!padset) { J.pad = b; padset = true; } else if (b != J.pad) bad = true; } };
    int dc[4] = {0, 0, 0, 0}, rst = 0, cnt = 0;
    for (int my = 0; my < J.my; my++) for (int mx = 0; mx < J.mx; mx++) {
        if (J.ri && cnt == J.ri) { align(); if (bad || p + 2 > n || d[p] != 0xFF || d[p + 1] != 0xD0 + rst) return false; p += 2; rst = (rst + 1) & 7; cnt = 0; dc[0] = dc[1] = dc[2] = dc[3] = 0; }
        cnt++;
        for (int c = 0; c < J.nc; c++) for (int y = 0; y < J.v[c]; y++) for (int x = 0; x < J.h[c]; x++) {
            i16* B = &J.co[c][((size_t)(my * J.v[c] + y) * J.bw[c] + mx * J.h[c] + x) * 64];
            int s = huf(J.hf[0][J.td[c]]); if (bad || s > 11) return false;
            dc[c] += ext(s); if (dc[c] > 32767 || dc[c] < -32768) return false; B[0] = (i16)dc[c];
            for (int k = 1; k < 64;) { int rs = huf(J.hf[1][J.ta[c]]); if (bad) return false; int r = rs >> 4; s = rs & 15;
                if (!s) { if (r == 15) { k += 16; if (k > 63) return false; continue; } if (r) return false; break; }
                k += r; if (k > 63 || s > 10) return false; B[JZZ[k++]] = (i16)ext(s); if (bad) return false; }
        }
    }
    align(); if (bad) return false;
    J.scan1 = p; return true;
}

static bool jpg_scan_encode(const JpgInfo& J, std::vector<u8>& o) {
    u64 acc = 0; int nb = 0;
    auto put = [&](u32 v, int l) { acc = acc << l | v; nb += l; while (nb >= 8) { u8 b = (u8)(acc >> (nb - 8)); o.push_back(b); if (b == 0xFF) o.push_back(0); nb -= 8; } };
    auto align = [&]() { if (nb) { int k = 8 - nb; put(J.pad ? (1u << k) - 1 : 0, k); } };
    auto sz = [](int v) { v = v < 0 ? -v : v; int s = 0; while (v) { s++; v >>= 1; } return s; };
    int dc[4] = {0, 0, 0, 0}, rst = 0, cnt = 0;
    for (int my = 0; my < J.my; my++) for (int mx = 0; mx < J.mx; mx++) {
        if (J.ri && cnt == J.ri) { align(); o.push_back(0xFF); o.push_back((u8)(0xD0 + rst)); rst = (rst + 1) & 7; cnt = 0; dc[0] = dc[1] = dc[2] = dc[3] = 0; }
        cnt++;
        for (int c = 0; c < J.nc; c++) for (int y = 0; y < J.v[c]; y++) for (int x = 0; x < J.h[c]; x++) {
            const i16* B = &J.co[c][((size_t)(my * J.v[c] + y) * J.bw[c] + mx * J.h[c] + x) * 64];
            const JpgInfo::Huf &D = J.hf[0][J.td[c]], &A = J.hf[1][J.ta[c]];
            int v = B[0] - dc[c]; dc[c] = B[0]; int s = sz(v);
            if (s > 15 || !D.len[s]) return false;
            put(D.code[s], D.len[s]); if (s) put((u32)(v < 0 ? v + (1 << s) - 1 : v), s);
            int run = 0;
            for (int k = 1; k < 64; k++) { v = B[JZZ[k]]; if (!v) { run++; continue; }
                while (run > 15) { if (!A.len[0xF0]) return false; put(A.code[0xF0], A.len[0xF0]); run -= 16; }
                s = sz(v); int rs = run << 4 | s; if (s > 15 || !A.len[rs]) return false; put(A.code[rs], A.len[rs]); put((u32)(v < 0 ? v + (1 << s) - 1 : v), s); run = 0; }
            if (run) { if (!A.len[0]) return false; put(A.code[0], A.len[0]); }
        }
    }
    align(); return true;
}

// Modelo binario entero de los coeficientes; Coder = RangeEnc o RangeDec
template <class F> struct JpgModel {
    static constexpr int N = 14, TB = 20;
    F code;                       // int code(int y, int p): codifica y (o lo ignora y devuelve el bit leido)
    std::vector<u32> t; std::vector<i32> w; IntAPM a1, a2;
    u32 hb[N]; i32 msel = 0, msel2 = 0; u32 asel = 0;
    explicit JpgModel(F f) : code(f), t((size_t)N << TB, 1u << 31), w((size_t)2 * 4096 * (2 * N + 1), 0), a1(4096), a2(4096) {
        for (size_t i = 0; i < w.size(); i++) w[i] = (i % (2 * N + 1)) < N ? 7000 : 0; }
    int bit(int y, u32 node) {
        i32 x[2 * N + 1]; u32* s[N];
        for (int i = 0; i < N; i++) { u32 z = (hb[i] + node * 0x9E3779B1u) * 0x2545F491u; z ^= z >> 15; z *= 0xD6E8FEB9u; s[i] = &t[((size_t)i << TB) + (z >> (32 - TB))];
            int q = *s[i] >> 20, c = *s[i] & 1023; x[i] = c ? ST_I[q] : 0; x[N + i] = c > 2 ? (q - 2048) >> 3 : 0; }
        x[2 * N] = 64;
        i32* W[2] = { &w[(size_t)(((u32)msel * 64 + (node & 63)) & 4095) * (2 * N + 1)], &w[(size_t)(4096 + (((u32)msel2 * 16 + std::min(15u, node & 63)) & 4095)) * (2 * N + 1)] };
        int pr[2]; i64 sd = 0;
        for (int m = 0; m < 2; m++) { i64 d = 0; for (int i = 0; i < 2 * N + 1; i++) d += (i64)W[m][i] * x[i]; d >>= 16; if (d > 764) d = 764; if (d < -764) d = -764; pr[m] = squash64((i32)d); sd += d; }
        i32 dm = (i32)(sd >> 1); int p = squash64(dm);
        int q1 = a1.p(dm, ((asel & 63) << 6 | (node & 63))), q2 = a2.p(dm, (hb[1] * 0x9E3779B1u ^ node * 0x2545F491u) >> 20);
        int po = (2 * p + q1 + q2) >> 2; if (po < 48) po = 48; if (po > 65488) po = 65488;
        y = code(y, po);
        for (int m = 0; m < 2; m++) { i64 e = (y ? 65535 : 0) - pr[m]; for (int i = 0; i < 2 * N + 1; i++) W[m][i] += (i32)((e * x[i] * 3 + (1 << 15)) >> 16); }
        a1.up(y); a2.up(y);
        for (int i = 0; i < N; i++) FusionModel::upd(*s[i], y, i < 3 ? 255 : 160);
        return y;
    }
    static inline u32 h2(u32 a, u32 b) { u32 z = (a + 0x7F4A7C15u) * 0x9E3779B1u ^ (b + 0x1656667Bu) * 0xC2B2AE3Du; return z ^ z >> 15; }
    static inline int lg(int v) { int a = v < 0 ? -v : v; if (a < 5) return a; int k = 0; while (a >> (k + 1)) k++; return 3 + 2 * (k - 2) + ((a >> (k - 1)) & 1) + (k > 1 ? 2 : 0) - 1; }
    // valor entero: cero?, signo, longitud unaria, mantisa
    int value(int v, u32 sgnctx) {
        int a = v < 0 ? -v : v;
        if (!bit(a != 0, 1)) return 0;
        u32 sv[N]; memcpy(sv, hb, sizeof(sv));
        hb[2] = h2(sgnctx, 901); int sg = bit(v < 0, 2); memcpy(hb, sv, sizeof(sv));
        int L = 0, l = 1; while (a >> (L + 1)) L++;                  // a tiene L+1 bits
        for (l = 0; l < 14; l++) if (!bit(L > l, 3 + (u32)l)) break;
        int r = 1;
        for (int k = l - 1; k >= 0; k--) r = r << 1 | bit((a >> k) & 1, l - k <= 2 ? 18u + (u32)l * 3 + (l - k == 1 ? 0 : 1 + (r & 1)) : 62u);
        return sg ? -r : r;
    }
    int tree(int v, int nbits, u32 base) { int c = 1; for (int k = nbits - 1; k >= 0; k--) c = c << 1 | bit((v >> k) & 1, base + (u32)c); return c - (1 << nbits); }

    void run(JpgInfo& J) {
        for (int c = 0; c < J.nc; c++) {
            const int bw = J.bw[c], bh = J.bh[c]; const u16* q = J.q[J.tq[c]]; const u32 cc = c ? 1 : 0;
            std::vector<u8> nz((size_t)bw * bh), ne((size_t)bw * bh); std::vector<i16> rs((size_t)bw * bh); static const i16 Z[64] = {0};
            const bool col = c == 2 && J.bw[1] == bw && J.bh[1] == bh;
            for (int by = 0; by < bh; by++) for (int bx = 0; bx < bw; bx++) {
                size_t id = (size_t)by * bw + bx; i16* B = &J.co[c][id * 64];
                i16 src[64]; memcpy(src, B, sizeof(src)); memset(B, 0, sizeof(src));   // B solo contiene lo ya codificado: igual en ambos lados
                const i16 *L = bx ? B - 64 : Z, *A = by ? B - 64 * (size_t)bw : Z, *D = bx && by ? A - 64 : Z, *R = by && bx + 1 < bw ? A + 64 : Z, *K = col ? &J.co[1][id * 64] : Z;
                int nl = bx ? nz[id - 1] : 0, na = by ? nz[id - bw] : 0, nd = bx && by ? nz[id - bw - 1] : 0, nk = 0;
                if (!bx) nl = na; if (!by) na = nl;
                if (col) for (int i = 0; i < 64; i++) nk += K[i] != 0;
                int cnt = 0; for (int v = 1; v < 8; v++) for (int u = 1; u < 8; u++) cnt += src[v * 8 + u] != 0;
                msel = 60; msel2 = 200 + (int)cc; asel = cc * 16 + (u32)std::min(15, (nl + na) / 6);
                { int e1 = bx ? ne[id - 1] : 0, e2 = by ? ne[id - bw] : 0;
                  u32 f[N] = { (u32)(nl + na) / 2, (u32)(nl << 6 | na), (u32)((nl + na + nd) / 3), (u32)nl, (u32)na, (u32)(e1 << 4 | e2), (u32)nk << 1 | 1, (u32)((nl + na) / 2 << 7 | nk), (u32)((nl + na) / 4 << 8 | (e1 + e2)), 0, (u32)(nd << 6 | na), (u32)(nd << 6 | nl), (u32)std::max(nl, na), (u32)(nk / 2 << 8 | (e1 + e2)) };
                  for (int i = 0; i < N; i++) hb[i] = h2(f[i] << 1 | cc, 100 + (u32)i); }
                cnt = tree(cnt, 6, 64); nz[id] = (u8)cnt;
                int rem = cnt, left = 49, sum = 0, p1 = 0, p2 = 0;
                for (int k = 1; k < 64 && rem; k++) {
                    int z = JZZ[k], u = z & 7, v = z >> 3; if (!u || !v) continue;
                    auto ab = [](int x) { return x < 0 ? -x : x; };
                    int al = ab(L[z]), aa = ab(A[z]), ad = ab(D[z]), ar = ab(R[z]);
                    int avg = 13 * (al + aa) + 6 * ad; int qa = lg(avg / 4);
                    int nb = 0; if (u < 7) nb += ab(L[z + 1]) + ab(A[z + 1]); if (v < 7) nb += ab(L[z + 8]) + ab(A[z + 8]); if (u > 1) nb += ab(L[z - 1]) + ab(A[z - 1]); if (v > 1) nb += ab(L[z - 8]) + ab(A[z - 8]);
                    int n1 = u > 1 ? ab(B[z - 1]) : 0, n2 = v > 1 ? ab(B[z - 8]) : 0, n3 = u > 1 && v > 1 ? ab(B[z - 9]) : 0, n4 = (u > 2 ? ab(B[z - 2]) : 0) + (v > 2 ? ab(B[z - 16]) : 0) + (v > 1 && u < 7 ? ab(B[z - 7]) : 0) + (u > 1 && v < 7 ? ab(B[z + 7]) : 0);
                    int dens = left ? rem * 16 / left : 16; u32 P = (u32)k << 1 | cc;
                    int loc = lg(2 * (n1 + n2) + n3 + n4);
                    u32 f[N] = { P | (u32)rem << 8, P | (u32)qa << 8, P | (u32)qa << 8 | (u32)dens << 16, P | (u32)std::min(al, 15) << 8 | (u32)std::min(aa, 15) << 12, P | (u32)std::min(n1, 7) << 8 | (u32)std::min(n2, 7) << 11 | (u32)std::min(n3, 7) << 14,
                        (u32)dens | (u32)lg(sum) << 8 | (u32)(u + v) << 16 | cc << 24, P | (u32)qa << 8 | (u32)loc << 16, P | (u32)std::min(ab(K[z]), 15) << 8 | (u32)lg(ar + aa) << 12 | (u32)std::min(rem, 15) << 20,
                        (u32)rem | (u32)left << 8 | cc << 16, P | (u32)(nl + na) / 4 << 8 | (u32)rem / 2 << 16, (u32)lg(nb) | (u32)qa << 8 | (u32)dens << 16 | cc << 24, P | (u32)std::min(ab(p1), 15) << 8 | (u32)std::min(ab(p2), 15) << 12 | (u32)dens << 16,
                        P | (u32)lg(nb) << 8 | (u32)loc << 16, (u32)qa | (u32)loc << 8 | (u32)dens << 16 | (u32)lg(ab(K[z])) << 24 };
                    for (int i = 0; i < N; i++) hb[i] = h2(f[i], 200 + (u32)i);
                    msel = std::min(48, k) ; msel2 = 16 * (int)std::min(7, qa) + std::min(15, dens); asel = (u32)std::min(63, loc * 8 + std::min(7, qa));
                    int s1 = L[z] ? (L[z] > 0 ? 1 : 2) : 0, s2 = A[z] ? (A[z] > 0 ? 1 : 2) : 0, s3 = K[z] ? (K[z] > 0 ? 1 : 2) : 0;
                    int x = value(src[z], P | (u32)(s1 * 9 + s2 * 3 + s3) << 8); B[z] = (i16)x;
                    left--; if (x) rem--; sum += ab(x); p2 = p1; p1 = x;
                }
                // bordes: F(v,0) desde el bloque izquierdo y F(0,u) desde el de arriba, por continuidad en la frontera
                int edges = 0; int predDC[2] = {0, 0}; bool has[2] = { bx > 0, by > 0 };
                for (int e = 0; e < 2; e++) {
                    const i16* Nb = e ? A : L; const i16* Ot = e ? L : A; const int st = e ? 1 : 8, in = e ? 8 : 1;    // st: paso a lo largo del borde
                    int ec = 0; for (int i = 1; i < 8; i++) ec += src[i * st] != 0;
                    int nn = 0, no = 0; for (int i = 1; i < 8; i++) { nn += Nb[i * st] != 0; no += Ot[i * st] != 0; }
                    msel = 61 + e; msel2 = 210 + e; asel = 32 + (u32)std::min(15, cnt / 3);
                    { u32 E = (u32)e << 1 | cc; u32 f[N] = { (u32)cnt, (u32)(nn << 3 | no), (u32)(cnt / 3 << 6 | nn << 3 | no), (u32)nn, (u32)no, (u32)edges << 8 | (u32)cnt / 2, (u32)(edges << 6 | nn << 3 | no), (u32)nk / 2 << 3 | nn, (u32)(cnt << 3 | nn), (u32)(cnt << 3 | no), (u32)edges, 0, (u32)(nl + na) / 3 << 3 | nn, (u32)lg(sum) << 6 | nn << 3 | no };
                      for (int i = 0; i < N; i++) hb[i] = h2(f[i] << 2 | E, 300 + (u32)i); }
                    ec = tree(ec, 3, 56); edges += ec; int r = ec; p1 = p2 = 0;
                    for (int i = 1; i < 8 && r; i++) {
                        int z = i * st; i64 pr = 0;
                        if (has[e]) { i64 sm = 0; for (int j = 1; j < 8; j++) { i64 nq = (i64)Nb[z + j * in] * q[z + j * in], bq = (i64)B[z + j * in] * q[z + j * in]; sm += ((j & 1) ? -nq : nq) - bq; } pr = (i64)Nb[z] * q[z] + ((sm * 181) >> 7); }
                        int Q = q[z] ? q[z] : 1, pv = (int)((pr >= 0 ? pr * 2 + Q : pr * 2 - Q) / (2 * Q)); int ph = (int)(pr * 4 / Q); pv = std::clamp(pv, -40, 40); ph = std::clamp(ph, -60, 60);
                        auto ab = [](int x) { return x < 0 ? -x : x; };
                        int al = ab(Nb[z]), aa = ab(Ot[z]); u32 P = (u32)i | (u32)e << 3 | cc << 4; int dens = r * 8 / (8 - i);
                        u32 S = (u32)(ph + 64), V = (u32)(pv + 64);
                        u32 f[N] = { P | S << 8, P | V << 8 | (u32)r << 16, P | (u32)r << 8 | (u32)dens << 12, P | (u32)std::min(al, 15) << 8 | (u32)std::min(aa, 15) << 12, P | S << 8 | (u32)dens << 16, P | V << 8 | (u32)cnt / 4 << 16, P | (u32)std::min(ab(p1), 15) << 8 | (u32)std::min(ab(p2), 7) << 12 | (u32)r << 16,
                            V | (u32)i << 8 | cc << 12 | (u32)std::min(ab(p1), 7) << 16, P | V << 8 | (u32)lg(aa + al) << 16, P | (u32)lg(ab(ph)) << 8 | (u32)lg(sum) << 16, P | (u32)std::min(ab(K[z]), 15) << 8 | V << 16, P | (u32)lg(2 * al + 2 * aa + ab(D[z])) << 8 | (u32)dens << 16, S | (u32)dens << 8 | cc << 12, P | (u32)lg(ab(B[z + in]) + ab(B[z + 2 * in])) << 8 | (u32)lg(ab(ph)) << 16 };
                        for (int m = 0; m < N; m++) hb[m] = h2(f[m], 400 + (u32)m);
                        msel = 49 + std::min(7, i) + 0; msel2 = 128 + 16 * std::min(3, lg(ab(pv))) + std::min(8, dens); asel = 48 + (u32)std::min(15, lg(ab(ph)));
                        int x = value(src[z], P | S << 8); B[z] = (i16)x; if (x) r--; p2 = p1; p1 = x; sum += ab(x);
                    }
                }
                for (int e = 0; e < 2; e++) if (has[e]) { const i16* Nb = e ? A : L; const int in = e ? 8 : 1; i64 sm = 0; for (int j = 1; j < 8; j++) { i64 nq = (i64)Nb[j * in] * q[j * in], bq = (i64)B[j * in] * q[j * in]; sm += ((j & 1) ? -nq : nq) - bq; } int Q = q[0] ? q[0] : 1; i64 pr = (i64)Nb[0] * q[0] + ((sm * 181) >> 7); predDC[e] = (int)(pr >= 0 ? (pr + Q / 2) / Q : (pr - Q / 2) / Q); }
                int pd = has[0] && has[1] ? (predDC[0] + predDC[1]) / 2 : has[0] ? predDC[0] : has[1] ? predDC[1] : 0; pd = std::clamp(pd, -16000, 16000);
                int df = has[0] && has[1] ? predDC[0] - predDC[1] : 0, rl = bx ? rs[id - 1] : 0, ra = by ? rs[id - bw] : 0, tot = cnt + edges, rk = 0;
                auto sq = [](int x) { return (u32)(x < 0 ? 32 - lg(x) : 32 + lg(x)); };
                if (col) rk = J.co[1][id * 64] - (bx ? J.co[1][id * 64 - 64] : 0);
                u32 f[N] = { (u32)lg(df), (u32)lg(df) | (u32)tot / 3 << 8, sq(rl) | sq(ra) << 8, (u32)lg(std::abs(rl) + std::abs(ra)), (u32)lg(std::abs(rl) + std::abs(ra)) | (u32)lg(df) << 8, (u32)tot, (u32)lg(sum), (u32)lg(sum) | (u32)lg(df) << 8, sq(rk), sq(rk) | (u32)lg(df) << 8, sq(rl), sq(ra), sq(df) | sq(rl + ra) << 8, 0 };
                for (int i = 0; i < N; i++) hb[i] = h2(f[i] << 2 | (u32)c, 500 + (u32)i);
                msel = 63; msel2 = 216 + std::min(15, lg(df)); asel = (u32)std::min(63, 40 + lg(std::abs(rl) + std::abs(ra)));
                int x = value(src[0] - pd, sq(df) | sq(rk) << 8 | (u32)c << 16); B[0] = (i16)(x + pd); rs[id] = (i16)std::clamp(x, -30000, 30000); ne[id] = (u8)edges;
            }
        }
    }
};

static std::vector<u8> compress_one_block(const u8*, size_t, const u8*, size_t, bool, int);
static std::vector<u8> decompress_one_block(const u8*, size_t, const u8*, size_t);

static bool is_jpeg(const u8* d, size_t n) { return n >= 100 && d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF; }

static bool jpg_compress(const u8* d, size_t n, std::vector<u8>& out) {
    JpgInfo J; if (!jpg_header(d, n, J) || !jpg_scan_decode(d, n, J)) return false;
    std::vector<u8> chk; if (!jpg_scan_encode(J, chk) || chk.size() != J.scan1 - J.scan0 || memcmp(chk.data(), d + J.scan0, chk.size())) return false;
    std::vector<u8> side(d, d + J.scan0); side.insert(side.end(), d + J.scan1, d + n);
    auto sc = compress_one_block(side.data(), side.size(), nullptr, 0, false, 1);
    out.clear(); for (int k = 0; k < 4; k++) out.push_back((u8)(n >> (8 * k)));
    out.push_back(0); out.push_back(0); out.push_back((u8)(32 | (J.pad ? 1 : 0))); out.push_back(0);
    for (u32 v : { (u32)J.scan0, (u32)sc.size() }) for (int k = 0; k < 4; k++) out.push_back((u8)(v >> (8 * k)));
    out.insert(out.end(), sc.begin(), sc.end());
    RangeEnc enc(out); auto f = [&](int y, int p) { enc.e(y, p); return y; };
    JpgModel<decltype(f)> m(f); m.run(J); enc.f(); return true;
}
static std::vector<u8> jpg_decompress(const u8* c, size_t cl) {
    auto g = [&](size_t o) { return (u32)c[o] | (u32)c[o + 1] << 8 | (u32)c[o + 2] << 16 | (u32)c[o + 3] << 24; };
    u32 h0 = g(8), sl = g(12); auto side = decompress_one_block(c + 16, sl, nullptr, 0);
    JpgInfo J; if (!jpg_header(side.data(), side.size(), J)) return {}; J.pad = c[6] & 1;
    RangeDec dec(c + 16 + sl, cl - 16 - sl); auto f = [&](int, int p) { return dec.e(p); };
    JpgModel<decltype(f)> m(f); m.run(J);
    std::vector<u8> out(side.begin(), side.begin() + h0); jpg_scan_encode(J, out); out.insert(out.end(), side.begin() + h0, side.end()); return out;
}

// prueba cada perfil sobre una muestra del centro y elige el que menos bits gasta (bit 2: imagen big-endian)
static int choose_profile(const u8* d, size_t n, u32 stride) {
    if (const char* e = getenv("PROF")) return atoi(e);
    if (n < 65536) return 0;
    // muestra repartida: 8 tramos a lo largo del archivo, alineados a la fila
    const size_t al = (size_t)std::max(1u, stride) * 4, part = std::max<size_t>(al, std::min<size_t>(n / 32, 50000) / al * al);
    std::vector<u8> smp;
    for (int t = 0; t < 8; t++) { size_t o = (size_t)((double)(n - part) * t / 7.0); o -= o % al; smp.insert(smp.end(), d + o, d + o + part); }
    const size_t q = smp.size();
    double best = 1e300; int bp = 0;
    for (int p : {0, 1, 5, 2, 3}) {
        FusionModel m(15, stride, q + 64, p & 3, (p & 4) != 0);
        double c = 0;
        for (size_t i = 0; i < q; i++) for (int k = 7; k >= 0; k--) { int y = (smp[i] >> k) & 1; if (i > q / 4) c -= std::log2((y ? m.po : 65536 - m.po) / 65536.0); m.update(y); }
        if (c < best * (p ? 0.998 : 1)) { best = c; bp = p; }
    }
    return bp;
}

static std::vector<u8> compress_one_block(const u8* raw, size_t n, const u8* cart, size_t cart_len,
                                          bool builtin_cart, int active_threads) {
    if (is_jpeg(raw, n)) { std::vector<u8> jo; if (jpg_compress(raw, n, jo)) return jo; }
    std::vector<u8> work(raw, raw + n);
    bool x86 = detect_x86_exe(work.data(), n);
    if (x86) transform_e8e9(work.data(), n, true);
    u32 stride = detect_stride(work.data(), n);
    int bits = choose_hbits(n + cart_len + (builtin_cart ? sizeof(BUILTIN_MICRO_CART) : 0), active_threads);

    std::vector<u8> out;
    out.reserve(n / 2 + 32);
    for (int k = 0; k < 4; k++) out.push_back((u8)(n >> (8 * k)));
    out.push_back((u8)(stride & 0xff));
    out.push_back((u8)((stride >> 8) & 0xff));
    int pr = choose_profile(work.data(), n, stride);
    out.push_back((u8)((x86 ? 1 : 0) | (builtin_cart ? 2 : 0) | (pr << 2)));
    out.push_back((u8)bits);

    FusionModel m(bits, stride, n + cart_len + 4096, pr & 3, (pr & 4) != 0);
    if (builtin_cart && !x86) m.warm_up((const u8*)BUILTIN_MICRO_CART, sizeof(BUILTIN_MICRO_CART) - 1);
    if (cart && cart_len > 0) m.warm_up(cart, cart_len);

    RangeEnc enc(out);
    for (size_t i = 0; i < n; i++) {
        u8 byte = work[i];
        for (int k = 7; k >= 0; k--) {
            int y = (byte >> k) & 1;
            enc.e(y, m.po);
            m.update(y);
        }
    }
    enc.f();
    return out;
}

static std::vector<u8> decompress_one_block(const u8* comp, size_t clen, const u8* cart, size_t cart_len) {
    if (clen < 8) return {};
    size_t n = (size_t)comp[0] | ((size_t)comp[1] << 8) | ((size_t)comp[2] << 16) | ((size_t)comp[3] << 24);
    if (comp[6] & 32) return jpg_decompress(comp, clen);
    u32 stride = (u32)comp[4] | ((u32)comp[5] << 8);
    u8 flags = comp[6];
    bool x86 = (flags & 1) != 0;
    bool builtin_cart = (flags & 2) != 0;
    int bits = comp[7], pr = (flags >> 2) & 7;

    FusionModel m(bits, stride, n + cart_len + 4096, pr & 3, (pr & 4) != 0);
    if (builtin_cart && !x86) m.warm_up((const u8*)BUILTIN_MICRO_CART, sizeof(BUILTIN_MICRO_CART) - 1);
    if (cart && cart_len > 0) m.warm_up(cart, cart_len);

    RangeDec dec(comp + 8, clen - 8);
    std::vector<u8> out(n);
    for (size_t i = 0; i < n; i++) {
        int c = 0;
        for (int k = 0; k < 8; k++) {
            int y = dec.e(m.po);
            m.update(y);
            c = (c << 1) | y;
        }
        out[i] = (u8)c;
    }
    if (x86) transform_e8e9(out.data(), n, false);
    return out;
}

static std::vector<u8> compress_stream(const u8* data, size_t n, const u8* cart, size_t cart_len,
                                       bool builtin_cart, int threads = 1, size_t block_sz = 0) {
    init_globals();
    u32 crc = crc32_buf(data, n);
    if (threads <= 1 || n < 524288 || is_jpeg(data, n)) {
        block_sz = n ? n : 1;
        threads = 1;
    } else if (block_sz == 0) {
        block_sz = std::max((size_t)262144, (n + threads - 1) / threads);
    }
    size_t nb = n ? ((n + block_sz - 1) / block_sz) : 0;
    std::vector<std::vector<u8>> chunks(nb);
    std::atomic<size_t> next_b{0};
    int nt = std::min((int)nb, std::max(1, threads));
    if (nt <= 1) {
        for (size_t b = 0; b < nb; b++) {
            size_t s = b * block_sz;
            chunks[b] = compress_one_block(data + s, std::min(block_sz, n - s), cart, cart_len, builtin_cart, 1);
        }
    } else {
        std::vector<std::thread> pool;
        for (int t = 0; t < nt; t++) {
            pool.emplace_back([&]() {
                while (true) {
                    size_t b = next_b.fetch_add(1);
                    if (b >= nb) break;
                    size_t s = b * block_sz;
                    chunks[b] = compress_one_block(data + s, std::min(block_sz, n - s), cart, cart_len, builtin_cart, nt);
                }
            });
        }
        for (auto& th : pool) th.join();
    }

    std::vector<u8> out = {'N', 'F', '1', '3'};
    for (int k = 0; k < 4; k++) out.push_back((u8)(crc >> (8 * k)));
    for (int k = 0; k < 4; k++) out.push_back((u8)(nb >> (8 * k)));
    for (size_t b = 0; b < nb; b++) {
        u32 cl = (u32)chunks[b].size();
        for (int k = 0; k < 4; k++) out.push_back((u8)(cl >> (8 * k)));
        out.insert(out.end(), chunks[b].begin(), chunks[b].end());
    }
    return out;
}

static std::vector<u8> decompress_stream(const u8* comp, size_t clen, const u8* cart = nullptr,
                                         size_t cart_len = 0, int threads = 4) {
    init_globals();
    if (clen < 12 || memcmp(comp, "NF13", 4) != 0) {
        fprintf(stderr, "[ERROR] Invalid NF13 stream header\n");
        exit(1);
    }
    u32 expected_crc = (u32)comp[4] | ((u32)comp[5] << 8) | ((u32)comp[6] << 16) | ((u32)comp[7] << 24);
    u32 nb = (u32)comp[8] | ((u32)comp[9] << 8) | ((u32)comp[10] << 16) | ((u32)comp[11] << 24);
    if (nb == 0) return {};

    std::vector<std::pair<const u8*, size_t>> slices(nb);
    size_t off = 12;
    for (u32 b = 0; b < nb; b++) {
        u32 cl = (u32)comp[off] | ((u32)comp[off+1] << 8) | ((u32)comp[off+2] << 16) | ((u32)comp[off+3] << 24);
        off += 4;
        slices[b] = { comp + off, cl };
        off += cl;
    }
    std::vector<std::vector<u8>> parts(nb);
    int nt = std::min((int)nb, std::max(1, threads));
    if (nt <= 1) {
        for (u32 b = 0; b < nb; b++) parts[b] = decompress_one_block(slices[b].first, slices[b].second, cart, cart_len);
    } else {
        std::atomic<u32> next_b{0};
        std::vector<std::thread> pool;
        for (int t = 0; t < nt; t++) {
            pool.emplace_back([&]() {
                while (true) {
                    u32 b = next_b.fetch_add(1);
                    if (b >= nb) break;
                    parts[b] = decompress_one_block(slices[b].first, slices[b].second, cart, cart_len);
                }
            });
        }
        for (auto& th : pool) th.join();
    }

    size_t tot = 0;
    for (auto& p : parts) tot += p.size();
    std::vector<u8> out;
    out.reserve(tot);
    for (auto& p : parts) out.insert(out.end(), p.begin(), p.end());
    if (crc32_buf(out.data(), out.size()) != expected_crc) {
        fprintf(stderr, "[ERROR] CRC32 mismatch on decompression!\n");
        exit(1);
    }
    return out;
}

static std::vector<u8> read_file_bytes(const char* f) {
    FILE* p = fopen(f, "rb");
    if (!p) { perror(f); exit(1); }
    fseek(p, 0, SEEK_END);
    size_t sz = ftell(p);
    rewind(p);
    std::vector<u8> v(sz);
    if (sz && fread(v.data(), 1, sz, p) != sz) exit(1);
    fclose(p);
    return v;
}

static void write_file_bytes(const char* f, const std::vector<u8>& v) {
    FILE* p = fopen(f, "wb");
    if (!p) { perror(f); exit(1); }
    if (!v.empty()) fwrite(v.data(), 1, v.size(), p);
    fclose(p);
}

static void run_self_benchmark() {
    printf("=================================================================\n");
    printf(" NIB FUSION v1.3 — Standalone Nibble Context-Mixing Compressor\n");
    printf(" SIMD Backend : %s\n", NIB_SIMD_TAG);
    printf(" Hardware Thr : %u cores detected\n", std::thread::hardware_concurrency());
    printf("=================================================================\n");

    std::vector<u8> sample;
    sample.reserve(262144);
    const char* para =
        "On-Device Nibble Lookup-Table Adaptation and Sub-Byte Context Mixing on ARMv8.2 NEON 128-bit registers. "
        "Los arboles binarios de 16 entradas por nibble (64 bytes = 1 linea de cache L1D) capturan la estructura "
        "estadistica sin sobrecosto de coma flotante, manteniendo paridad exacta bit a bit entre x86_64 y Android.\n";
    while (sample.size() < 196608) {
        size_t idx = sample.size() / 256;
        sample.insert(sample.end(), (const u8*)para, (const u8*)para + strlen(para));
        sample.insert(sample.end(), (const u8*)BUILTIN_MICRO_CART, (const u8*)BUILTIN_MICRO_CART + 512);
        char numline[64];
        int nl = snprintf(numline, sizeof(numline), "Record[%05zu]: val=%06zu delta=%+04d\n", idx, idx * 37, (int)(idx % 29) - 14);
        sample.insert(sample.end(), (const u8*)numline, (const u8*)numline + nl);
    }
    for (int y = 0; y < 256; y++)
        for (int x = 0; x < 256; x++)
            sample.push_back((u8)((x * 3 + y * 5 + ((x ^ y) & 3)) & 0xFF));

    auto t0 = std::chrono::high_resolution_clock::now();
    auto comp_cold = compress_stream(sample.data(), sample.size(), nullptr, 0, false, 1);
    auto t1 = std::chrono::high_resolution_clock::now();
    auto dec_cold  = decompress_stream(comp_cold.data(), comp_cold.size(), nullptr, 0, 1);
    auto t2 = std::chrono::high_resolution_clock::now();

    double sc = std::chrono::duration<double>(t1 - t0).count();
    double sd = std::chrono::duration<double>(t2 - t1).count();
    printf("[1-Thread Max-Ratio] %zu B -> %zu B (%.2f%%, %.2fx)\n",
           sample.size(), comp_cold.size(), 100.0 * comp_cold.size() / sample.size(),
           (double)sample.size() / comp_cold.size());
    printf("  Comp Speed   : %.2f MB/s | Decomp Speed: %.2f MB/s | CRC32: %s\n",
           (sample.size() / 1e6) / sc, (sample.size() / 1e6) / sd, (dec_cold == sample) ? "OK" : "FAIL");

    std::vector<u8> big;
    big.reserve(sample.size() * 4);
    for (int k = 0; k < 4; k++) big.insert(big.end(), sample.begin(), sample.end());
    int nt = std::max(2, std::min(8, (int)std::thread::hardware_concurrency()));
    auto tp0 = std::chrono::high_resolution_clock::now();
    auto comp_mt = compress_stream(big.data(), big.size(), nullptr, 0, true, nt, 262144);
    auto tp1 = std::chrono::high_resolution_clock::now();
    auto dec_mt  = decompress_stream(comp_mt.data(), comp_mt.size(), nullptr, 0, nt);
    auto tp2 = std::chrono::high_resolution_clock::now();
    double smc = std::chrono::duration<double>(tp1 - tp0).count();
    double smd = std::chrono::duration<double>(tp2 - tp1).count();
    printf("[%d-Threads + 3.4KB MicroCart] %zu B -> %zu B (%.2f%%)\n",
           nt, big.size(), comp_mt.size(), 100.0 * comp_mt.size() / big.size());
    printf("  MT Comp      : %.2f MB/s | MT Decomp   : %.2f MB/s | CRC32: %s\n",
           (big.size() / 1e6) / smc, (big.size() / 1e6) / smd, (dec_mt == big) ? "OK" : "FAIL");
    printf("=================================================================\n");
}

int main(int argc, char** argv) {
    init_globals();
    if (argc == 1) {
        run_self_benchmark();
        printf("\nModo interactivo Cxxdroid (o presiona Enter para terminar):\n");
        printf("Comandos: c <in> <out> | cb <in> <out> | d <in> <out>\n> ");
        fflush(stdout);
        std::string cmd, f_in, f_out;
        if (!(std::cin >> cmd) || cmd.empty()) return 0;
        if (!(std::cin >> f_in >> f_out)) return 0;
        int nt = std::max(1, (int)std::thread::hardware_concurrency());
        if (cmd == "c" || cmd == "cb") {
            auto in = read_file_bytes(f_in.c_str());
            auto out = compress_stream(in.data(), in.size(), nullptr, 0, cmd == "cb", 1);
            write_file_bytes(f_out.c_str(), out);
            printf("OK: %zu -> %zu bytes (%.2f%%)\n", in.size(), out.size(), 100.0 * out.size() / std::max<size_t>(1, in.size()));
        } else if (cmd == "d") {
            auto in = read_file_bytes(f_in.c_str());
            auto out = decompress_stream(in.data(), in.size(), nullptr, 0, nt);
            write_file_bytes(f_out.c_str(), out);
            printf("OK descomprimido: %zu bytes\n", out.size());
        }
        return 0;
    }

    std::string mode = argv[1];
    if (mode == "bench") { run_self_benchmark(); return 0; }
    if (argc < 4) {
        fprintf(stderr,
            "Usage:\n"
            "  Cold max-ratio:   %s c  <in> <out> [threads=1]\n"
            "  Built-in 3.4KB:   %s cb <in> <out> [threads=1]\n"
            "  Decompress:       %s d  <in> <out> [threads=4]\n"
            "  External Cart:    %s ct <cart> <in> <out> [threads=1]\n"
            "  Decomp w/ Cart:   %s dt <cart> <in> <out> [threads=4]\n"
            "  Self-Benchmark:   %s bench\n",
            argv[0], argv[0], argv[0], argv[0], argv[0], argv[0]);
        return 1;
    }

    if (mode == "c" || mode == "cb") {
        int threads = (argc >= 5) ? atoi(argv[4]) : 1;
        auto in = read_file_bytes(argv[2]);
        auto out = compress_stream(in.data(), in.size(), nullptr, 0, mode == "cb", threads);
        write_file_bytes(argv[3], out);
    } else if (mode == "d") {
        int threads = (argc >= 5) ? atoi(argv[4]) : 4;
        auto in = read_file_bytes(argv[2]);
        auto out = decompress_stream(in.data(), in.size(), nullptr, 0, threads);
        write_file_bytes(argv[3], out);
    } else if (mode == "ct" && argc >= 5) {
        int threads = (argc >= 6) ? atoi(argv[5]) : 1;
        auto cart = read_file_bytes(argv[2]);
        auto in = read_file_bytes(argv[3]);
        auto out = compress_stream(in.data(), in.size(), cart.data(), cart.size(), false, threads);
        write_file_bytes(argv[4], out);
    } else if (mode == "dt" && argc >= 5) {
        int threads = (argc >= 6) ? atoi(argv[5]) : 4;
        auto cart = read_file_bytes(argv[2]);
        auto in = read_file_bytes(argv[3]);
        auto out = decompress_stream(in.data(), in.size(), cart.data(), cart.size(), threads);
        write_file_bytes(argv[4], out);
    }
    return 0;
}