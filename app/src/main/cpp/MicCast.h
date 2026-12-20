#pragma once
// PENEBAL (MicCast): dua teknik studio yang dipakai untuk "menebalkan" vokal dan BENAR-BENAR terdengar (menggantikan SIARAN lama).
// Tiga knob:
//
//   ISI     0..1  BASS PSIKOAKUSTIK untuk suara ("missing fundamental" / virtual pitch, prinsip yang sama dengan Waves MaxxBass):
//                 speaker HP & earphone kecil tidak bisa memutar 80-250 Hz (dasar suara pria / dada), jadi menaikkan EQ di 160 Hz
//                 (cara SIARAN lama) hampir tidak terdengar. Di sini nada dasar 80-260 Hz diambil, dibuat harmoniknya (2x, 3x, 4x
//                 = 160-1000 Hz, mudah diputar speaker kecil), harmonik itu ditambahkan ke suara -> telinga "mendengar" dada /
//                 bass yang tidak ada di speaker. Level harmonik DINORMALKAN mengikuti suara (suara kecil pun ikut terisi) dan dikunci
//                 saat senyap (noise tidak ikut jadi harmonik).
//   GANDA   0..1  VOCAL DOUBLER (ADT / double-tracking): dua salinan suara ditunda 16-32 ms, ditala tipis +-7 cent (modulasi
//                 delay pelan 0,5 Hz), dipotong bawahnya (< 200 Hz) supaya dada tidak berbenturan, disebar kiri-kanan, dicampur
//                 pelan. Seperti penyanyi merekam suaranya dua kali: suara jadi tebal, penuh, "banyak". Di bawah ~35 ms telinga
//                 menganggapnya SATU suara (efek Haas), bukan gema. Tombol = jumlah salinan (maks -8 dB).
//   LEBAR   0..1  seberapa lebar & berbeda salinan itu: jarak delay, kedalaman tala, dan pemisahan kiri-kanan.
//
// Jalur suara ASLI tidak pernah ditunda: salinan GANDA hanya TAMBAHAN di keluaran (dry tetap nol latency). Hanya ISI yang memakai
// filter IIR per-sample (nol latency); GANDA memakai buffer pendek 60 ms HANYA untuk salinannya.
// Mono-aman: salinan di bawah -8 dB, tanpa bawah, dimodulasi -> bila speaker HP memutar mono, tidak ada efek kaleng / hollow.
//
// Posisi di KaraokeEngine::onAudioReady:
//   ... -> EQ mic -> NGUK + DENSITY -> [processBass: ISI] -> STUDIO (body/mud/pres/air/exciter/LIMITER) -> KERAS + SILK
//   -> [processDouble: GANDA + LEBAR -> ditambahkan ke keluaran kiri/kanan, TIDAK masuk reverb/echo] .
// processBass sebelum limiter studio -> harmonik tetap dijaga limiter.

#include <atomic>
#include <cmath>
#include <algorithm>
#include <vector>
#include "MicStudio.h"   // Biquad, fastTanh

namespace studio {

class MicCast {
public:
    void prepare(int sampleRate) {
        sr_ = sampleRate > 0 ? (float) sampleRate : 48000.0f;
        mixStep_ = 1.0f / (0.015f * sr_);
        smoothCoef_ = 1.0f - std::exp(-1.0f / (0.030f * sr_));   // knob digeser: halus 30 ms (tanpa zipper)

        // ---- ISI ----
        scHp_.highpass(sr_, 80.0f, 0.7071f);       // sidechain: pita nada dasar suara 80-260 Hz
        scLp_.lowpass(sr_, 260.0f, 0.7071f);
        envAtk_ = 1.0f - std::exp(-1.0f / (0.004f * sr_));
        envRel_ = 1.0f - std::exp(-1.0f / (0.060f * sr_));
        hHp1_.highpass(sr_, 190.0f, 0.7071f);      // buang nada dasar + DC dari hasil harmonik (4 orde)
        hHp2_.highpass(sr_, 190.0f, 0.7071f);
        hLp_.lowpass(sr_, 1400.0f, 0.7071f);       // harmonik atas tidak perlu (menjaga suara tidak kasar)

        // ---- GANDA ----
        bufLen_ = (int) std::ceil(0.060f * sr_) + 8;
        buf_.assign((size_t) bufLen_, 0.0f);
        wr_ = 0;
        wetHpL_.highpass(sr_, 200.0f, 0.7071f); wetHpR_.highpass(sr_, 200.0f, 0.7071f);
        wetLpL_.lowpass(sr_, 7000.0f, 0.7071f); wetLpR_.lowpass(sr_, 7000.0f, 0.7071f);
        lfoIncL_ = 2.0f * (float) M_PI * 0.52f / sr_;
        lfoIncR_ = 2.0f * (float) M_PI * 0.67f / sr_;
        resetStates();
        mix_ = 0.0f;
    }

    // isi / ganda / lebar = 0..1 (Kotlin memetakan nama; arti nilai di MicCast.kt).
    void setParams(bool enabled, float isi, float ganda, float lebar) {
        enabled_.store(enabled, std::memory_order_relaxed);
        isi_.store(clamp(isi, 0.0f, 1.0f), std::memory_order_relaxed);
        ganda_.store(clamp(ganda, 0.0f, 1.0f), std::memory_order_relaxed);
        lebar_.store(clamp(lebar, 0.0f, 1.0f), std::memory_order_relaxed);
    }

    // Sekali per callback.
    void beginBlock() {
        isiT_ = isi_.load(std::memory_order_relaxed);
        gandaT_ = ganda_.load(std::memory_order_relaxed);
        lebarT_ = lebar_.load(std::memory_order_relaxed);
        if (!enabled_.load(std::memory_order_relaxed) && mix_ <= 0.0f && wasActive_) {
            resetStates();
            wasActive_ = false;
        }
    }

    // ---- ISI: bass psikoakustik (harmonik dari nada dasar suara) ----
    inline float processBass(float x) {
        const bool on = enabled_.load(std::memory_order_relaxed);
        if (on) { mix_ += mixStep_; if (mix_ > 1.0f) mix_ = 1.0f; }
        else    { mix_ -= mixStep_; if (mix_ < 0.0f) mix_ = 0.0f; }
        if (mix_ <= 0.0f) return x;
        wasActive_ = true;
        isiS_ += (isiT_ - isiS_) * smoothCoef_;

        const float b = scLp_.process(scHp_.process(x));           // nada dasar 80-260 Hz
        const float ab = std::fabs(b);
        env_ += ((ab > env_) ? envAtk_ : envRel_) * (ab - env_);
        if (isiS_ < 0.002f) return x;

        // gerbang senyap: di bawah ~-66 dBFS tidak ada harmonik, penuh di atas ~-48 dBFS (noise lantai tidak dikuatkan)
        float t = (env_ - 0.0005f) * (1.0f / 0.0035f);
        t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
        const float gate = t * t * (3.0f - 2.0f * t);

        const float u = b / (env_ + 1.0e-5f);                       // dinormalkan ~ +-1,3: harmonik tidak bergantung keras-pelan
        // tanh -> harmonik ganjil (3f, 5f); |u| (penyearah penuh) -> harmonik genap (2f, 4f). 2f + 3f = bentuk "missing fundamental".
        const float h = fastTanh(2.2f * u) + 0.6f * std::fabs(u);
        float y = hLp_.process(hHp2_.process(hHp1_.process(h)));
        y *= env_ * gate * (kBassGain * isiS_);
        return x + y * mix_;
    }

    // ---- GANDA + LEBAR: salinan suara (stereo) untuk DITAMBAHKAN ke keluaran kiri / kanan ----
    inline void processDouble(float x, float& wl, float& wr) {
        wl = 0.0f; wr = 0.0f;
        if (mix_ <= 0.0f) return;
        buf_[(size_t) wr_] = x;
        gandaS_ += (gandaT_ - gandaS_) * smoothCoef_;
        lebarS_ += (lebarT_ - lebarS_) * smoothCoef_;

        lfoL_ += lfoIncL_; if (lfoL_ > 6.2831853f) lfoL_ -= 6.2831853f;
        lfoR_ += lfoIncR_; if (lfoR_ > 6.2831853f) lfoR_ -= 6.2831853f;

        if (gandaS_ > 0.0005f) {
            const float depthMs = 0.5f + 0.7f * lebarS_;                    // 0,5..1,2 ms @ ~0,5 Hz = +-4..9 cent
            const float dL = (16.0f + 5.0f * lebarS_ + depthMs * std::sin(lfoL_)) * 0.001f * sr_;
            const float dR = (21.0f + 8.0f * lebarS_ + depthMs * std::sin(lfoR_ + 3.1415927f)) * 0.001f * sr_;
            const float vL = wetLpL_.process(wetHpL_.process(readDelay(dL)));
            const float vR = wetLpR_.process(wetHpR_.process(readDelay(dR)));
            const float c = 0.5f * (1.0f - lebarS_);                        // LEBAR kecil: dua salinan saling bocor ke sisi lain
            const float ng = 1.0f / std::sqrt(1.0f + c * c);
            const float g = kDoubleMax * gandaS_ * mix_;
            wl = (vL + c * vR) * ng * g;
            wr = (vR + c * vL) * ng * g;
        }
        if (++wr_ >= bufLen_) wr_ = 0;
    }

    /** Disimpan supaya tampilan lama (meter COMP) tetap terhubung: efek ini tidak meredam apa pun. */
    void publish() {}
    float getReductionDb() const { return 0.0f; }

private:
    static float clamp(float v, float lo, float hi) { return std::fmax(lo, std::fmin(hi, v)); }

    // baca buffer dengan interpolasi linear
    inline float readDelay(float delaySamples) const {
        float p = (float) wr_ - delaySamples;
        if (p < 0.0f) p += (float) bufLen_;
        int i0 = (int) p;
        if (i0 >= bufLen_) i0 -= bufLen_;
        const float fr = p - (float) i0;
        const int i1 = (i0 + 1 >= bufLen_) ? 0 : i0 + 1;
        return buf_[(size_t) i0] + (buf_[(size_t) i1] - buf_[(size_t) i0]) * fr;
    }

    void resetStates() {
        scHp_.reset(); scLp_.reset(); hHp1_.reset(); hHp2_.reset(); hLp_.reset();
        wetHpL_.reset(); wetHpR_.reset(); wetLpL_.reset(); wetLpR_.reset();
        env_ = 0.0f;
        std::fill(buf_.begin(), buf_.end(), 0.0f);
        wr_ = 0;
        lfoL_ = 0.0f; lfoR_ = 1.7f;
        isiS_ = isiT_; gandaS_ = gandaT_; lebarS_ = lebarT_;
    }

    static constexpr float kBassGain = 3.0f;      // ditetapkan lewat uji PC (tools/test_miccast.cpp)
    static constexpr float kDoubleMax = 0.4f;     // GANDA penuh = -8 dB per sisi

    std::atomic<bool> enabled_{false};
    std::atomic<float> isi_{0.5f}, ganda_{0.3f}, lebar_{0.55f};

    float isiT_ = 0.5f, gandaT_ = 0.3f, lebarT_ = 0.55f;
    float isiS_ = 0.5f, gandaS_ = 0.3f, lebarS_ = 0.55f;
    float sr_ = 48000.0f, smoothCoef_ = 0.0007f;
    float mix_ = 0.0f, mixStep_ = 0.0014f;
    bool wasActive_ = false;

    // ISI
    Biquad scHp_, scLp_, hHp1_, hHp2_, hLp_;
    float env_ = 0.0f, envAtk_ = 0.05f, envRel_ = 0.001f;

    // GANDA
    std::vector<float> buf_;
    int bufLen_ = 2900, wr_ = 0;
    Biquad wetHpL_, wetHpR_, wetLpL_, wetLpR_;
    float lfoL_ = 0.0f, lfoR_ = 1.7f, lfoIncL_ = 0.0f, lfoIncR_ = 0.0f;
};

} // namespace studio
