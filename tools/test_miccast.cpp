// Uji PC untuk cpp/MicCast.h (ISI = bass psikoakustik, GANDA/LEBAR = doubler).
// Build: g++ -std=c++17 -O2 -I app/src/main/cpp tools/test_miccast.cpp -o /tmp/test_miccast && /tmp/test_miccast
#define _USE_MATH_DEFINES
#include <cstdio>
#include <cmath>
#include <vector>
#include <random>
#include <chrono>
#include "MicCast.h"
using namespace studio;

static const float SR = 48000.0f;
static double rms(const std::vector<float>& v, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += (double) v[i] * v[i]; return std::sqrt(s / (b - a)); }
// level (rms) satu frekuensi via korelasi
static double tone(const std::vector<float>& v, double f, size_t a, size_t b) {
    double sr = 0, si = 0;
    for (size_t i = a; i < b; ++i) { double ph = 2 * M_PI * f * i / SR; sr += v[i] * std::cos(ph); si += v[i] * std::sin(ph); }
    return 2.0 * std::sqrt(sr * sr + si * si) / (b - a) / std::sqrt(2.0);   // rms komponen
}
static double db(double x) { return 20 * std::log10(x + 1e-12); }

// sinyal "suara": nada dasar f0 + harmonik 2..12 dengan amplitudo menurun (buzz vokal), amplop silabel 4 Hz
static std::vector<float> voice(float f0, float amp, int n, bool syl) {
    std::vector<float> x(n);
    for (int i = 0; i < n; ++i) {
        double t = i / SR, s = 0;
        for (int h = 1; h <= 12; ++h) s += std::sin(2 * M_PI * f0 * h * t) / (h * 0.9);
        double env = syl ? 0.5 + 0.5 * std::sin(2 * M_PI * 4 * t - 1.5) : 1.0;
        x[i] = (float) (amp * 0.35 * s * env);
    }
    return x;
}

int main() {
    int fails = 0;
    auto check = [&](bool ok, const char* msg) { printf("  [%s] %s\n", ok ? "OK" : "GAGAL", msg); if (!ok) ++fails; };

    // 1. OFF = identitas persis, dan tanpa NaN
    {
        MicCast c; c.prepare(48000); c.setParams(false, 1, 1, 1); c.beginBlock();
        auto x = voice(120, 0.3f, 48000, true); double maxd = 0; bool nan = false;
        for (size_t i = 0; i < x.size(); ++i) { float y = c.processBass(x[i]); float l, r; c.processDouble(y, l, r); maxd = std::fmax(maxd, std::fabs(y - x[i]) + std::fabs(l) + std::fabs(r)); if (std::isnan(y)) nan = true; }
        printf("1. OFF -> identitas\n"); check(maxd == 0.0 && !nan, "keluaran = masukan, salinan = 0");
    }

    // 2. ISI: nada 130 Hz murni (-20 dBFS) -> harmonik 260/390/520 harus muncul, nada dasar tidak berubah
    {
        printf("2. ISI pada sinus 130 Hz, -20 dBFS (sinus murni = TIDAK ada harmonik di masukan)\n");
        for (float k : {0.25f, 0.5f, 1.0f}) {
            MicCast c; c.prepare(48000); c.setParams(true, k, 0, 0); 
            std::vector<float> x(48000 * 2), y(x.size());
            for (size_t i = 0; i < x.size(); ++i) x[i] = 0.1f * std::sin(2 * M_PI * 130.0 * i / SR);
            for (size_t i = 0; i < x.size(); ++i) { if (i % 256 == 0) c.beginBlock(); y[i] = c.processBass(x[i]); }
            size_t a = 48000, b = 96000;
            double f1 = tone(y, 130, a, b), f2 = tone(y, 260, a, b), f3 = tone(y, 390, a, b), f4 = tone(y, 520, a, b);
            double dryf1 = tone(x, 130, a, b);
            printf("   ISI=%.2f: dasar %+.1f dB (dry %+.1f) | 2x %+.1f | 3x %+.1f | 4x %+.1f dB (relatif dasar: %+.1f / %+.1f / %+.1f)\n",
                   k, db(f1), db(dryf1), db(f2), db(f3), db(f4), db(f2) - db(f1), db(f3) - db(f1), db(f4) - db(f1));
        }
    }

    // 3. ISI: harmonik dinormalkan - nada 130 Hz pada -20 dBFS dan -40 dBFS harus punya rasio harmonik/dasar mirip
    {
        printf("3. ISI konstan terhadap level & gerbang senyap\n");
        double ratio[3]; int idx = 0;
        for (float amp : {0.1f, 0.02f, 0.0004f}) {
            MicCast c; c.prepare(48000); c.setParams(true, 1.0f, 0, 0);
            std::vector<float> x(96000), y(96000);
            for (size_t i = 0; i < x.size(); ++i) x[i] = amp * std::sin(2 * M_PI * 130.0 * i / SR);
            for (size_t i = 0; i < x.size(); ++i) { if (i % 256 == 0) c.beginBlock(); y[i] = c.processBass(x[i]); }
            double h = std::sqrt(std::pow(tone(y, 260, 48000, 96000), 2) + std::pow(tone(y, 390, 48000, 96000), 2));
            double f = tone(y, 130, 48000, 96000);
            ratio[idx++] = h / f;
            printf("   amp %.4f (%.0f dBFS): harmonik/dasar = %.1f dB\n", amp, db(amp), db(h / f));
        }
        check(std::fabs(db(ratio[0]) - db(ratio[1])) < 3.0, "harmonik mengikuti level (-20 vs -34 dBFS beda < 3 dB)");
        check(db(ratio[2]) < db(ratio[0]) - 20.0, "noise lantai (-68 dBFS) TIDAK dijadikan harmonik (turun > 20 dB)");
    }

    // 4. ISI pada "suara" nyata (buzz harmonik + silabel): tidak ada kenaikan puncak berbahaya, tidak NaN
    {
        printf("4. ISI pada sinyal suara bersilabel, f0 = 100 dan 180 Hz\n");
        for (float f0 : {100.0f, 180.0f}) {
            MicCast c; c.prepare(48000); c.setParams(true, 1.0f, 0, 0);
            auto x = voice(f0, 0.5f, 96000, true); std::vector<float> y(x.size()); bool nan = false;
            for (size_t i = 0; i < x.size(); ++i) { if (i % 256 == 0) c.beginBlock(); y[i] = c.processBass(x[i]); if (std::isnan(y[i])) nan = true; }
            double px = 0, py = 0; for (size_t i = 0; i < x.size(); ++i) { px = std::fmax(px, std::fabs(x[i])); py = std::fmax(py, std::fabs(y[i])); }
            printf("   f0 %.0f: rms dry %.1f dB -> %.1f dB (+%.1f dB) | puncak %.2f -> %.2f\n", f0, db(rms(x, 0, x.size())), db(rms(y, 0, y.size())),
                   db(rms(y, 0, y.size())) - db(rms(x, 0, x.size())), px, py);
            check(!nan && py < px * 2.0, "tanpa NaN, puncak naik < 6 dB pada ISI penuh (limiter studio sisanya)");
        }
    }

    // 5. GANDA: delay & stereo & tala
    {
        printf("5. GANDA / LEBAR\n");
        for (float lebar : {0.0f, 0.55f, 1.0f}) {
            MicCast c; c.prepare(48000); c.setParams(true, 0, 1.0f, lebar);
            std::mt19937 rng(1); std::normal_distribution<float> nd(0, 0.1f);
            std::vector<float> x(48000 * 4), wl(x.size()), wr(x.size());
            for (auto& v : x) v = nd(rng);   // derau lebar (voice-like), korelasi jelas
            for (size_t i = 0; i < x.size(); ++i) { if (i % 256 == 0) c.beginBlock(); float l, r; c.processBass(x[i]); c.processDouble(x[i], l, r); wl[i] = l; wr[i] = r; }
            // delay puncak korelasi silang dry -> wetL / wetR
            auto lagOf = [&](const std::vector<float>& w) { int best = 0; double bv = 0; for (int d = 300; d < 2000; ++d) { double s = 0; for (size_t i = 96000; i < 144000; ++i) s += x[i - d] * w[i]; if (s > bv) { bv = s; best = d; } } return best; };
            int dl = lagOf(wl), dr = lagOf(wr);
            double lvl = db(rms(wl, 96000, 192000)) - db(rms(x, 96000, 192000)), lvr = db(rms(wr, 96000, 192000)) - db(rms(x, 96000, 192000));
            // korelasi L-R (lebar stereo): 1 = mono
            double sl = 0, sr_ = 0, slr = 0; for (size_t i = 96000; i < 192000; ++i) { sl += wl[i] * wl[i]; sr_ += wr[i] * wr[i]; slr += wl[i] * wr[i]; }
            // mono-sum: ripple (dry + (wl+wr)) respons rata-rata
            printf("   LEBAR=%.2f: delay L %.1f ms, R %.1f ms | level salinan %+.1f / %+.1f dB vs dry | korelasi L-R %.2f\n", lebar, dl / SR * 1000, dr / SR * 1000, lvl, lvr, slr / std::sqrt(sl * sr_ + 1e-20));
            check(dl / SR * 1000 > 14 && dl / SR * 1000 < 24 && dr / SR * 1000 > 19 && dr / SR * 1000 < 36, "delay dalam 15-35 ms (zona Haas / double-tracking)");
            check(lvl < -5.0 && lvr < -5.0, "salinan <= -5 dB dari dry (tidak jadi gema)");
        }
        // tala: sinus 1 kHz -> frekuensi sesaat salinan (demodulasi kuadratur, blok 10 ms) menyimpang tipis (cent)
        MicCast c; c.prepare(48000); c.setParams(true, 0, 1.0f, 1.0f);
        std::vector<float> wl(48000 * 8), wr(wl.size());
        for (size_t i = 0; i < wl.size(); ++i) { if (i % 256 == 0) c.beginBlock(); float x = 0.2f * std::sin(2 * M_PI * 1000.0 * i / SR), l, r; c.processBass(x); c.processDouble(x, l, r); wl[i] = l; wr[i] = r; }
        for (int side = 0; side < 2; ++side) {
            const std::vector<float>& w = side ? wr : wl;
            std::vector<double> ph; 
            for (size_t s = 48000; s + 480 <= w.size(); s += 480) { double re = 0, im = 0; for (size_t i = s; i < s + 480; ++i) { double a = 2 * M_PI * 1000.0 * i / SR; re += w[i] * std::cos(a); im -= w[i] * std::sin(a); } ph.push_back(std::atan2(im, re)); }
            double mx = 0; for (size_t k = 1; k < ph.size(); ++k) { double d = ph[k] - ph[k - 1]; while (d > M_PI) d -= 2 * M_PI; while (d < -M_PI) d += 2 * M_PI; double f = d / (2 * M_PI * 0.01); mx = std::fmax(mx, std::fabs(f)); }
            double cents = 1200 * std::log2((1000.0 + mx) / 1000.0);
            printf("   penyimpangan tala sisi %c pada 1 kHz (LEBAR=1): maks +-%.1f cent\n", side ? 'R' : 'L', cents);
            check(cents < 12.0, "tala tipis (bukan sumbang), < 12 cent");
        }
    }

    // 6. kompatibilitas mono: dry + 0,5(wl+wr) -> naik-turun level sesaat per frekuensi (kedalaman comb)
    for (float ganda : {0.3f, 1.0f}) {
        printf("6. Mono-sum (speaker HP mono), GANDA=%.1f, LEBAR=0.55: naik-turun level sesaat pada sinus 300 Hz - 6 kHz\n", ganda);
        double gmin = 1e9, gmax = -1e9;
        for (double f = 300; f <= 6000; f *= 1.25) {
            MicCast c; c.prepare(48000); c.setParams(true, 0, ganda, 0.55f);
            size_t N = 48000 * 4; std::vector<float> x(N), m(N);
            for (size_t i = 0; i < N; ++i) { x[i] = 0.2f * std::sin(2 * M_PI * f * i / SR); if (i % 256 == 0) c.beginBlock(); float l, r; c.processBass(x[i]); c.processDouble(x[i], l, r); m[i] = x[i] + 0.5f * (l + r); }
            for (size_t s = 48000; s + 960 <= N; s += 960) { double g = db(rms(m, s, s + 960)) - db(rms(x, s, s + 960)); gmin = std::fmin(gmin, g); gmax = std::fmax(gmax, g); }
        }
        printf("   level sesaat %+.1f .. %+.1f dB (total %.1f dB)\n", gmin, gmax, gmax - gmin);
        check(ganda < 0.5f ? (gmax - gmin < 4.0) : (gmax - gmin < 9.0), ganda < 0.5f ? "bawaan (0,3): comb < 4 dB" : "maksimum: comb < 9 dB");
    }

    // 7. CPU
    {
        MicCast c; c.prepare(48000); c.setParams(true, 1, 1, 1);
        auto x = voice(120, 0.3f, 48000 * 10, true);
        auto t0 = std::chrono::steady_clock::now(); double acc = 0;
        for (size_t i = 0; i < x.size(); ++i) { if (i % 192 == 0) c.beginBlock(); float y = c.processBass(x[i]), l, r; c.processDouble(y, l, r); acc += y + l + r; }
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        printf("7. CPU: 10 detik audio diproses %.1f ms (%.2f%% satu core PC) [acc=%.3f]\n", ms, ms / 100.0, acc);
    }

    // 8. ON -> OFF -> ON: tidak ada klik besar & bersih
    {
        MicCast c; c.prepare(48000); c.setParams(true, 1, 1, 1);
        auto x = voice(120, 0.3f, 48000 * 3, false); double maxStep = 0; float prev = 0; bool nan = false;
        for (size_t i = 0; i < x.size(); ++i) {
            if (i % 128 == 0) { c.setParams(!((i / 48000) % 2), 1, 1, 1); c.beginBlock(); }
            float y = c.processBass(x[i]), l, r; c.processDouble(y, l, r); float o = y + l;
            if (i > 0) maxStep = std::fmax(maxStep, std::fabs(o - prev)); prev = o; if (std::isnan(o)) nan = true;
        }
        double dryStep = 0; for (size_t i = 1; i < x.size(); ++i) dryStep = std::fmax(dryStep, std::fabs(x[i] - x[i - 1]));
        printf("8. ON/OFF bergantian: loncatan sampel terbesar %.3f (dry sendiri %.3f)\n", maxStep, dryStep);
        check(!nan && maxStep < dryStep * 2.0 + 0.05, "tanpa klik / NaN saat dinyalakan-dimatikan");
    }

    printf("\n%s (%d gagal)\n", fails ? "ADA YANG GAGAL" : "SEMUA UJI LULUS", fails);
    return fails ? 1 : 0;
}
