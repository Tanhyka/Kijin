// Kijin - Co Long Phuong engine. GPL-3.0.
// NNUE v1 inference, see nnue.h and reports/nnue_v1_spec.md. The layer arithmetic follows the
// Stockfish halfkp_256x2-32-32 network (int16 feature transformer, int8 x uint8 affine layers with a
// >> 6 shift and ClippedReLU to [0, 127]); the feature set is Kijin's own (stacks, hands, reserve).
#include "nnue.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <fstream>
#include <immintrin.h>
#include <iterator>
#include <mutex>
#include <vector>

#include "search.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace kijin::nnue {

static_assert(N_FEATURES == 6736 && FT_OUT == 256 && L1_OUT == 32 && L2_OUT == 32, "spec dimensions");

namespace {
constexpr char MAGIC[8] = {'K', 'J', 'N', 'N', 'U', 'E', '1', '\n'};   // plain net (v1)
constexpr char MAGIC2[8] = {'K', 'J', 'N', 'N', 'U', 'E', '2', '\n'};  // residual net (v1r, spec 8b), same layout
constexpr int NSLOTS = MAX_PLY + 8;

inline uint8_t crelu8(int32_t v) { return uint8_t(std::clamp(v, 0, 127)); }
}  // namespace

// ---------------------------------------------------------------- features

int features(const Position& p, int persp, uint16_t* out) {
    int n = 0;
    for (int s = 0; s < NSQ; ++s) {
        const int h = p.h[s];
        if (!h) continue;
        for (int j = 0; j < h - 1; ++j) out[n++] = uint16_t(idx_below(persp, p.stk[s][j], s));
        out[n++] = uint16_t(idx_top(persp, p.stk[s][h - 1], s));
    }
    for (int c = 0; c < 2; ++c)
        for (int t = 1; t < NPT; ++t) {
            const int k = std::min<int>(p.pris[c][t], HAND_CAP);
            for (int i = 1; i <= k; ++i) out[n++] = uint16_t(idx_hand(persp, c, t, i));
        }
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 2; ++i)
            if (p.res[c][i]) out[n++] = uint16_t(idx_res(persp, c, i));
    return n;
}

// ---------------------------------------------------------------- file format

namespace {

template <class T>
void put(std::string& b, const T* v, size_t n) {
    b.append(reinterpret_cast<const char*>(v), sizeof(T) * n);  // little endian host (x86-64)
}

std::string serialize(const Network& net) {
    std::string b(net.residual ? MAGIC2 : MAGIC, 8);
    const uint32_t dims[4] = {N_FEATURES, FT_OUT, L1_OUT, L2_OUT};
    put(b, dims, 4);
    put(b, net.ft_bias, FT_OUT);
    put(b, net.ft_w, size_t(N_FEATURES) * FT_OUT);
    put(b, net.l1_bias, L1_OUT);
    put(b, net.l1_w, size_t(L1_OUT) * L1_IN);
    put(b, net.l2_bias, L2_OUT);
    put(b, net.l2_w, size_t(L2_OUT) * L1_OUT);
    put(b, &net.out_bias, 1);
    put(b, net.out_w, L2_OUT);
    uint32_t sum = 0;
    for (unsigned char ch : b) sum += ch;
    put(b, &sum, 1);
    return b;
}

constexpr size_t FILE_SIZE = 8 + 16 + 2 * FT_OUT + 2 * size_t(N_FEATURES) * FT_OUT + 4 * L1_OUT + size_t(L1_OUT) * L1_IN +
                             4 * L2_OUT + size_t(L2_OUT) * L1_OUT + 4 + L2_OUT + 4;

}  // namespace

bool load_file(const std::string& path, Network& net, std::string* err) {
    auto fail = [&](const char* why) {
        if (err) *err = why;
        return false;
    };
    std::ifstream f(path, std::ios::binary);
    if (!f) return fail("cannot open");
    std::string b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (b.size() < 24) return fail("bad magic");
    if (std::memcmp(b.data(), MAGIC, 8) == 0) net.residual = false;
    else if (std::memcmp(b.data(), MAGIC2, 8) == 0) net.residual = true;
    else return fail("bad magic");
    uint32_t dims[4];
    std::memcpy(dims, b.data() + 8, 16);
    if (dims[0] != N_FEATURES || dims[1] != FT_OUT || dims[2] != L1_OUT || dims[3] != L2_OUT) return fail("unsupported dimensions");
    if (b.size() != FILE_SIZE) return fail("bad file size");
    uint32_t sum = 0, want;
    for (size_t i = 0; i + 4 < b.size(); ++i) sum += static_cast<unsigned char>(b[i]);
    std::memcpy(&want, b.data() + b.size() - 4, 4);
    if (sum != want) return fail("checksum mismatch");
    const char* cur = b.data() + 24;
    auto get = [&](auto* dst, size_t n) {
        std::memcpy(dst, cur, sizeof(*dst) * n);
        cur += sizeof(*dst) * n;
    };
    get(net.ft_bias, FT_OUT);
    get(net.ft_w, size_t(N_FEATURES) * FT_OUT);
    get(net.l1_bias, L1_OUT);
    get(net.l1_w, size_t(L1_OUT) * L1_IN);
    get(net.l2_bias, L2_OUT);
    get(net.l2_w, size_t(L2_OUT) * L1_OUT);
    get(&net.out_bias, 1);
    get(net.out_w, L2_OUT);
    return true;
}

bool save_file(const std::string& path, const Network& net) {
    const std::string b = serialize(net);
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f.write(b.data(), std::streamsize(b.size()));
    return bool(f);
}

void randomize(Network& net, uint64_t seed) {
    uint64_t s = seed * 0x9E3779B97F4A7C15ULL + 0x632BE59BD9B4E019ULL;
    auto rnd = [&]() {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        return s;
    };
    auto uni = [&](int lo, int hi) { return lo + int(rnd() % uint64_t(hi - lo + 1)); };
    for (auto& v : net.ft_bias) v = int16_t(uni(0, 64));
    for (auto& v : net.ft_w) v = int16_t(uni(-24, 24));
    for (auto& v : net.l1_bias) v = uni(-4000, 4000);
    for (auto& v : net.l1_w) v = int8_t(uni(-12, 12));
    for (int i = 0; i < 64; ++i) net.l1_w[rnd() % (L1_OUT * L1_IN)] = int8_t(rnd() & 1 ? 127 : -128);  // int8 extremes
    for (auto& v : net.l2_bias) v = uni(-3000, 3000);
    for (auto& v : net.l2_w) v = int8_t(uni(-64, 64));
    net.out_bias = uni(-2000, 2000);
    for (auto& v : net.out_w) v = int8_t(uni(-40, 40));
}

// ---------------------------------------------------------------- accumulator arithmetic

namespace {

// dst = src + sum(rows add) - sum(rows rem), 256 int16 lanes (AVX2: 16 registers)
void apply_rows(const int16_t* W, const int16_t* src, int16_t* dst, const uint16_t* add, int na, const uint16_t* rem, int nr) {
    __m256i r[16];
    for (int i = 0; i < 16; ++i) r[i] = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src) + i);
    for (int a = 0; a < na; ++a) {
        const __m256i* w = reinterpret_cast<const __m256i*>(W + size_t(add[a]) * FT_OUT);
        for (int i = 0; i < 16; ++i) r[i] = _mm256_add_epi16(r[i], _mm256_loadu_si256(w + i));
    }
    for (int a = 0; a < nr; ++a) {
        const __m256i* w = reinterpret_cast<const __m256i*>(W + size_t(rem[a]) * FT_OUT);
        for (int i = 0; i < 16; ++i) r[i] = _mm256_sub_epi16(r[i], _mm256_loadu_si256(w + i));
    }
    for (int i = 0; i < 16; ++i) _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst) + i, r[i]);
}

inline int final_cp(int32_t raw) { return int(int64_t(raw) * OUT_SCALE / (127 * 64)); }  // truncates toward zero

int forward_scalar(const Network& net, const int16_t* us, const int16_t* them) {
    uint8_t in[L1_IN];
    for (int i = 0; i < FT_OUT; ++i) {
        in[i] = crelu8(us[i]);
        in[FT_OUT + i] = crelu8(them[i]);
    }
    uint8_t h1[L1_OUT], h2[L2_OUT];
    for (int o = 0; o < L1_OUT; ++o) {
        int32_t s = net.l1_bias[o];
        const int8_t* w = net.l1_w + o * L1_IN;
        for (int i = 0; i < L1_IN; ++i) s += int32_t(in[i]) * w[i];
        h1[o] = crelu8(s >> 6);
    }
    for (int o = 0; o < L2_OUT; ++o) {
        int32_t s = net.l2_bias[o];
        const int8_t* w = net.l2_w + o * L1_OUT;
        for (int i = 0; i < L1_OUT; ++i) s += int32_t(h1[i]) * w[i];
        h2[o] = crelu8(s >> 6);
    }
    int32_t raw = net.out_bias;
    for (int i = 0; i < L2_OUT; ++i) raw += int32_t(h2[i]) * net.out_w[i];
    return final_cp(raw);
}

int forward_avx2(const Network& net, const int16_t* us, const int16_t* them) {
    alignas(32) uint8_t in[L1_IN];
    const __m256i zero = _mm256_setzero_si256(), c127 = _mm256_set1_epi16(127), ones = _mm256_set1_epi16(1);
    for (int half = 0; half < 2; ++half) {
        const __m256i* src = reinterpret_cast<const __m256i*>(half ? them : us);
        for (int j = 0; j < FT_OUT / 32; ++j) {
            const __m256i a = _mm256_min_epi16(_mm256_max_epi16(_mm256_loadu_si256(src + 2 * j), zero), c127);
            const __m256i b = _mm256_min_epi16(_mm256_max_epi16(_mm256_loadu_si256(src + 2 * j + 1), zero), c127);
            // packus works per 128-bit lane: restore the element order with a qword permute
            const __m256i p = _mm256_permute4x64_epi64(_mm256_packus_epi16(a, b), 0xD8);
            _mm256_store_si256(reinterpret_cast<__m256i*>(in + half * FT_OUT) + j, p);
        }
    }
    // L1: maddubs (u8 x i8 pairs -> i16) cannot saturate here (inputs <= 127, |w| <= 128: 2*127*128 < 32768)
    // four output neurons at a time; haddx4 folds the four int32 x8 sums into one int32 x4 (Stockfish)
    auto haddx4 = [](__m256i s0, __m256i s1, __m256i s2, __m256i s3) {
        s0 = _mm256_hadd_epi32(s0, s1);
        s2 = _mm256_hadd_epi32(s2, s3);
        s0 = _mm256_hadd_epi32(s0, s2);
        return _mm_add_epi32(_mm256_castsi256_si128(s0), _mm256_extracti128_si256(s0, 1));
    };
    const __m128i z128 = _mm_setzero_si128(), m127 = _mm_set1_epi32(127);
    alignas(32) int32_t h1[L1_OUT];
    for (int o = 0; o < L1_OUT; o += 4) {
        const __m256i* w0 = reinterpret_cast<const __m256i*>(net.l1_w + (o + 0) * L1_IN);
        const __m256i* w1 = reinterpret_cast<const __m256i*>(net.l1_w + (o + 1) * L1_IN);
        const __m256i* w2 = reinterpret_cast<const __m256i*>(net.l1_w + (o + 2) * L1_IN);
        const __m256i* w3 = reinterpret_cast<const __m256i*>(net.l1_w + (o + 3) * L1_IN);
        __m256i a0 = zero, a1 = zero, a2 = zero, a3 = zero;
        for (int k = 0; k < L1_IN / 32; ++k) {
            const __m256i x = _mm256_load_si256(reinterpret_cast<const __m256i*>(in) + k);
            a0 = _mm256_add_epi32(a0, _mm256_madd_epi16(_mm256_maddubs_epi16(x, _mm256_loadu_si256(w0 + k)), ones));
            a1 = _mm256_add_epi32(a1, _mm256_madd_epi16(_mm256_maddubs_epi16(x, _mm256_loadu_si256(w1 + k)), ones));
            a2 = _mm256_add_epi32(a2, _mm256_madd_epi16(_mm256_maddubs_epi16(x, _mm256_loadu_si256(w2 + k)), ones));
            a3 = _mm256_add_epi32(a3, _mm256_madd_epi16(_mm256_maddubs_epi16(x, _mm256_loadu_si256(w3 + k)), ones));
        }
        __m128i s = _mm_add_epi32(haddx4(a0, a1, a2, a3), _mm_loadu_si128(reinterpret_cast<const __m128i*>(net.l1_bias + o)));
        s = _mm_min_epi32(_mm_max_epi32(_mm_srai_epi32(s, 6), z128), m127);
        _mm_store_si128(reinterpret_cast<__m128i*>(h1 + o), s);
    }
    // h1 (int32, already in [0, 127]) -> 32 x u8, in order
    const __m256i p0 = _mm256_packs_epi32(_mm256_load_si256(reinterpret_cast<const __m256i*>(h1)),
                                          _mm256_load_si256(reinterpret_cast<const __m256i*>(h1 + 8)));
    const __m256i p1 = _mm256_packs_epi32(_mm256_load_si256(reinterpret_cast<const __m256i*>(h1 + 16)),
                                          _mm256_load_si256(reinterpret_cast<const __m256i*>(h1 + 24)));
    // packs/packus interleave the 128-bit lanes; the dword permute restores h1[0..31]
    const __m256i x1 = _mm256_permutevar8x32_epi32(_mm256_packus_epi16(p0, p1), _mm256_setr_epi32(0, 4, 1, 5, 2, 6, 3, 7));
    alignas(32) int32_t h2[L2_OUT];
    for (int o = 0; o < L2_OUT; o += 4) {
        auto dot = [&](int r) {
            return _mm256_madd_epi16(_mm256_maddubs_epi16(x1, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(net.l2_w + r * L1_OUT))), ones);
        };
        __m128i s = _mm_add_epi32(haddx4(dot(o), dot(o + 1), dot(o + 2), dot(o + 3)),
                                  _mm_loadu_si128(reinterpret_cast<const __m128i*>(net.l2_bias + o)));
        s = _mm_min_epi32(_mm_max_epi32(_mm_srai_epi32(s, 6), z128), m127);
        _mm_store_si128(reinterpret_cast<__m128i*>(h2 + o), s);
    }
    int32_t raw = net.out_bias;
    for (int i = 0; i < L2_OUT; ++i) raw += h2[i] * net.out_w[i];
    return final_cp(raw);
}

}  // namespace

void refresh_acc(const Network& net, const Position& p, int persp, int16_t* acc) {
    uint16_t f[MAX_ACTIVE + 8];
    const int n = features(p, persp, f);
    apply_rows(net.ft_w, net.ft_bias, acc, f, n, nullptr, 0);
}

int forward(const Network& net, const int16_t* us, const int16_t* them, bool scalar) {
    return scalar ? forward_scalar(net, us, them) : forward_avx2(net, us, them);
}

int final_eval(const Network& net, const Position& p, int nn_cp) {
    const int v = net.residual ? evaluate(p) + nn_cp : nn_cp;  // summed before the clamp (spec 8b)
    return std::clamp(v, -(VALUE_MATE_BOUND - 1), VALUE_MATE_BOUND - 1);
}

bool same(const Network& a, const Network& b) {
    auto eq = [](const auto& x, const auto& y) { return std::memcmp(&x, &y, sizeof x) == 0; };
    return a.residual == b.residual && eq(a.ft_bias, b.ft_bias) && eq(a.ft_w, b.ft_w) && eq(a.l1_bias, b.l1_bias) && eq(a.l1_w, b.l1_w) &&
           eq(a.l2_bias, b.l2_bias) && eq(a.l2_w, b.l2_w) && a.out_bias == b.out_bias && eq(a.out_w, b.out_w);
}

int evaluate_full(const Network& net, const Position& p, bool scalar) {
    alignas(64) int16_t a[2][FT_OUT];
    if (scalar) {  // reference path: plain int16 sums
        for (int persp = 0; persp < 2; ++persp) {
            uint16_t f[MAX_ACTIVE + 8];
            const int n = features(p, persp, f);
            for (int i = 0; i < FT_OUT; ++i) {
                int16_t v = net.ft_bias[i];
                for (int k = 0; k < n; ++k) v = int16_t(v + net.ft_w[size_t(f[k]) * FT_OUT + i]);
                a[persp][i] = v;
            }
        }
    } else {
        refresh_acc(net, p, CAM, a[CAM]);
        refresh_acc(net, p, XANH, a[XANH]);
    }
    return forward(net, a[p.stm], a[other(p.stm)], scalar);
}

// ---------------------------------------------------------------- global state

namespace {
std::mutex g_mu;
std::atomic<const Network*> g_net{nullptr};
std::vector<std::unique_ptr<Network>> g_nets;  // every network ever installed stays alive (no use-after-free)
std::string g_name;
std::atomic<bool> g_use{true};
std::once_flag g_default_once;
}  // namespace

bool load(const std::string& path, std::string* err) {
    std::unique_ptr<Network> net(new Network);
    const bool ok = load_file(path, *net, err);
    std::lock_guard<std::mutex> lk(g_mu);
    if (!ok) {
        g_net = nullptr;
        g_name.clear();
        return false;
    }
    g_net = net.get();
    g_name = path;
    g_nets.push_back(std::move(net));
    return true;
}

void install(std::unique_ptr<Network> net, const std::string& name) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_net = net.get();
    g_name = name;
    g_nets.push_back(std::move(net));
}

void set_use(bool on) { g_use = on; }
bool use() { return g_use; }
const Network* loaded() { return g_net.load(); }
const Network* active() { return g_use.load() ? g_net.load() : nullptr; }
const std::string& loaded_name() { return g_name; }

std::string default_path() {
#ifdef _WIN32
    char buf[MAX_PATH * 2];
    const DWORD n = GetModuleFileNameA(nullptr, buf, DWORD(sizeof buf));
    if (n > 0 && n < sizeof buf) {
        std::string p(buf, n);
        const size_t sl = p.find_last_of("\\/");
        if (sl != std::string::npos) return p.substr(0, sl + 1) + "kijin.nn";
    }
#endif
    return "kijin.nn";
}

void load_default_once() {
    std::call_once(g_default_once, []() {
        std::string err;
        load(default_path(), &err);
    });
}

// ---------------------------------------------------------------- accumulator stack

AccStack::AccStack() : s_(new Slot[NSLOTS]) {}

void AccStack::refresh(int ply, const Network& net, const Position& p) {
    Slot& sl = s_[ply];
    refresh_acc(net, p, CAM, sl.acc[CAM]);
    refresh_acc(net, p, XANH, sl.acc[XANH]);
    sl.computed = true;
}

void AccStack::push_null(int ply) {
    Slot& sl = s_[ply];
    sl.computed = false;
    sl.n_add = sl.n_rem = 0;
}

void AccStack::push(int ply, const MoveDelta& d, const Position& after) {
    Slot& sl = s_[ply];
    sl.computed = false;
    int na = 0, nr = 0;
    auto add_top = [&](Piece q, int s) {
        if (na < MAX_ACTIVE) { sl.add[CAM][na] = uint16_t(idx_top(CAM, q, s)); sl.add[XANH][na++] = uint16_t(idx_top(XANH, q, s)); }
    };
    auto add_below = [&](Piece q, int s) {
        if (na < MAX_ACTIVE) { sl.add[CAM][na] = uint16_t(idx_below(CAM, q, s)); sl.add[XANH][na++] = uint16_t(idx_below(XANH, q, s)); }
    };
    auto rem_top = [&](Piece q, int s) {
        if (nr < MAX_ACTIVE) { sl.rem[CAM][nr] = uint16_t(idx_top(CAM, q, s)); sl.rem[XANH][nr++] = uint16_t(idx_top(XANH, q, s)); }
    };
    auto rem_below = [&](Piece q, int s) {
        if (nr < MAX_ACTIVE) { sl.rem[CAM][nr] = uint16_t(idx_below(CAM, q, s)); sl.rem[XANH][nr++] = uint16_t(idx_below(XANH, q, s)); }
    };
    for (int i = 0; i < d.n; ++i) {
        const int s = d.c[i].sq;
        const Piece* o = d.c[i].old_stk;
        const Piece* nw = after.stk[s];
        const int oh = d.c[i].old_h, nh = after.h[s];
        // below-top pieces shared by the old and the new stack (same colour and type from the bottom up)
        // contribute the same features: skip them
        const int lim = std::max(0, std::min(oh, nh) - 1);
        int L = 0;
        while (L < lim && (o[L] & 15) == (nw[L] & 15)) ++L;
        if (oh && nh && oh == nh && L == oh - 1 && o[oh - 1] == nw[nh - 1]) continue;  // unchanged square
        for (int j = L; j < oh - 1; ++j) rem_below(o[j], s);
        if (oh) rem_top(o[oh - 1], s);
        for (int j = L; j < nh - 1; ++j) add_below(nw[j], s);
        if (nh) add_top(nw[nh - 1], s);
    }
    for (int c = 0; c < 2; ++c)
        for (int t = 1; t < NPT; ++t) {
            const int a = std::min<int>(d.pris_before[c][t], HAND_CAP), b = std::min<int>(after.pris[c][t], HAND_CAP);
            for (int k = a + 1; k <= b; ++k)
                if (na < MAX_ACTIVE) { sl.add[CAM][na] = uint16_t(idx_hand(CAM, c, t, k)); sl.add[XANH][na++] = uint16_t(idx_hand(XANH, c, t, k)); }
            for (int k = b + 1; k <= a; ++k)
                if (nr < MAX_ACTIVE) { sl.rem[CAM][nr] = uint16_t(idx_hand(CAM, c, t, k)); sl.rem[XANH][nr++] = uint16_t(idx_hand(XANH, c, t, k)); }
        }
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < 2; ++i) {
            const bool was = d.res_before[c][i] != 0, now = after.res[c][i] != 0;
            if (was == now) continue;
            if (now) {
                if (na < MAX_ACTIVE) { sl.add[CAM][na] = uint16_t(idx_res(CAM, c, i)); sl.add[XANH][na++] = uint16_t(idx_res(XANH, c, i)); }
            } else if (nr < MAX_ACTIVE) {
                sl.rem[CAM][nr] = uint16_t(idx_res(CAM, c, i));
                sl.rem[XANH][nr++] = uint16_t(idx_res(XANH, c, i));
            }
        }
    sl.n_add = uint8_t(na);
    sl.n_rem = uint8_t(nr);
}

void AccStack::ensure(int ply, const Network& net) {
    if (s_[ply].computed) return;
    int j = ply;
    while (j > 0 && !s_[j].computed) --j;  // slot 0 is refreshed at the root of every search
    for (int k = j + 1; k <= ply; ++k) {
        Slot& sl = s_[k];
        const Slot& pr = s_[k - 1];
        for (int persp = 0; persp < 2; ++persp)
            apply_rows(net.ft_w, pr.acc[persp], sl.acc[persp], sl.add[persp], sl.n_add, sl.rem[persp], sl.n_rem);
        sl.computed = true;
    }
}

const int16_t* AccStack::acc(int ply, const Network& net, int persp) {
    ensure(ply, net);
    return s_[ply].acc[persp];
}

int AccStack::evaluate(int ply, const Network& net, const Position& p, bool scalar) {
    ensure(ply, net);
    const Slot& sl = s_[ply];
    return forward(net, sl.acc[p.stm], sl.acc[other(p.stm)], scalar);
}

}  // namespace kijin::nnue
