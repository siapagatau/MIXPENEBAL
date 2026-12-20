package com.kendang.realpads

import kotlin.math.roundToInt

// ---------------------------------------------------------------------------------------------------------------------
// PENEBAL: penebal suara mic (mesin native: cpp/MicCast.h). Menggantikan SIARAN lama (PADAT / HANGAT / JERNIH) yang hanya
// EQ tipis + pemerata level yang sudah dikerjakan LEVELER / DENSITY / kompresor, jadi hampir tidak terdengar (dan boost 160 Hz
// tidak bisa diputar speaker HP / earphone kecil).
//
//   ISI     0..1   BASS PSIKOAKUSTIK ("missing fundamental"): nada dasar suara 80-260 Hz dibuatkan harmoniknya (2x, 3x, 4x) sehingga
//                  speaker kecil pun "terdengar" punya dada. Level harmonik mengikuti suara, terkunci saat senyap.
//   GANDA   0..1   VOCAL DOUBLER: dua salinan suara (delay 16-32 ms, tala +-7 cent, tanpa bawah < 200 Hz, kiri-kanan), maks -8 dB.
//                  Efek "direkam dua kali": tebal, penuh, tidak seperti gema. Suara asli tidak ditunda.
//   LEBAR   0..1   selebar apa salinan menyebar: jarak delay, kedalaman tala, pemisahan kiri-kanan.
//
// KUNCI LAMA DIPERTAHANKAN supaya pengaturan tersimpan, preset, strip channel dan skin yang sudah ada tidak rusak:
//   mcast.padat  = ISI,   mcast.hangat = GANDA,   mcast.jernih = LEBAR   (castPadat / castHangat / castJernih di ReverbSettings).
//
// Urutan di jalur mic: ... EQ mic -> NGUK + DENSITY -> [ISI] -> STUDIO (limiter) -> KERAS + SILK -> [GANDA + LEBAR -> keluaran L/R] -> ...
// ---------------------------------------------------------------------------------------------------------------------
object MicCast {
    const val TOGGLE = "mcast.toggle"
    const val PADAT = "mcast.padat"     // ISI
    const val HANGAT = "mcast.hangat"   // GANDA
    const val JERNIH = "mcast.jernih"   // LEBAR

    /** Nama baru untuk kunci lama (dipakai UI). */
    const val ISI = PADAT
    const val GANDA = HANGAT
    const val LEBAR = JERNIH

    /** Urutan = urutan knob di panel klasik. */
    val VALUES: List<String> = listOf(ISI, GANDA, LEBAR)

    /** GANDA penuh = salinan -8 dB per sisi (sama dengan kDoubleMax di MicCast.h). */
    const val DOUBLE_MAX_DB = -8f

    // Bawaan = preset PREMIUM (lihat MicPresets).
    val DEFAULTS: Map<String, Float> = mapOf(
        ISI to 0.5f,
        GANDA to 0.3f,
        LEBAR to 0.55f,
    )

    fun display(fn: String, k: Float): String {
        val v = k.coerceIn(0f, 1f)
        return when (fn) {
            ISI, GANDA, LEBAR -> "${(v * 100).roundToInt()}%"
            else -> ""
        }
    }

    fun push(s: ReverbSettings) {
        AudioEngine.nativeSetMicCast(
            s.castEnabled, s.castPadat.coerceIn(0f, 1f), s.castHangat.coerceIn(0f, 1f), s.castJernih.coerceIn(0f, 1f)
        )
    }
}
