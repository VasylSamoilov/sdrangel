///////////////////////////////////////////////////////////////////////////////////
// Copyright (C) 2026 Vasyl Samoilov                                             //
//                                                                               //
// This program is free software; you can redistribute it and/or modify          //
// it under the terms of the GNU General Public License as published by          //
// the Free Software Foundation as version 3 of the License, or                  //
// (at your option) any later version.                                           //
//                                                                               //
// This program is distributed in the hope that it will be useful,               //
// but WITHOUT ANY WARRANTY; without even the implied warranty of                //
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the                  //
// GNU General Public License V3 for more details.                               //
//                                                                               //
// You should have received a copy of the GNU General Public License             //
// along with this program. If not, see <http://www.gnu.org/licenses/>.          //
///////////////////////////////////////////////////////////////////////////////////

#ifndef INCLUDE_FMSUBCARRIER_H
#define INCLUDE_FMSUBCARRIER_H

#include <vector>

#include "dsp/dsptypes.h"
#include "dsp/interpolator.h"
#include "export.h"

/**
 * FM subcarriers in the FM broadcast multiplex (SCA, 67 kHz and 92 kHz): a narrow FM channel
 * above the stereo and RDS bands.
 *
 * The rules only set where a subcarrier may sit and how much it may modulate the carrier:
 *   47 CFR 73.319: sidebands within 20 .. 99 kHz (mono programme) or 53 .. 99 kHz (stereo); all
 *     subcarriers together at most 30 % (mono) / 20 % (stereo) of 75 kHz, those above 75 kHz at
 *     most 10 %.
 *   ITU-R BS.450-4 2.2.3: within 53 .. 76 kHz, all supplementary signals at most 10 %.
 *   Practice: 67 kHz +-6 kHz deviation (+-4 kHz beside RDS: its upper half falls in a +-6 kHz
 *     channel), 92 kHz +-5 kHz, about 10 % injection, 5 kHz audio, emphasis from flat to about
 *     150 us (none is fixed).
 * Levels: the audio in units of the rated deviation (1.0 = the rated deviation); the receiver
 * gives it back at 0.5 (-6 dBFS, as the main programme). The multiplex in units of 75 kHz.
 */
struct SDRBASE_API FMSubcarrierSettings
{
    bool m_enabled;
    float m_frequency;      //!< Hz
    float m_deviation;      //!< rated deviation (Hz)
    float m_injection;      //!< transmit: % of 75 kHz
    float m_audioBandwidth; //!< Hz
    float m_emphasis;       //!< pre- / de-emphasis time constant (us), 0 flat
    bool m_squelch;         //!< receive: noise squelch
    float m_squelchOpen;    //!< opens at this SINAD (dB)
    float m_squelchClose;   //!< closes below this SINAD (dB)

    FMSubcarrierSettings();
    //! the defaults at a frequency: above 75 kHz +-5 kHz, so the sidebands end before 99 kHz
    void resetToDefaults(float frequency);
    //! keeps every value in its range (settings from presets and the API)
    void bound();
    //! a subcarrier below 75 kHz deviating more than this puts RDS (57 kHz) into its channel
    static const float m_rdsDeviation;
    bool rdsTooClose() const { return (m_frequency < 75000.0f) && (m_deviation > m_rdsDeviation); }
    //! the highest multiplex frequency it needs (Hz)
    float extent() const;
};

//! The noise squelch (as TIA-603-E 3.1.13-16): the discriminator's noise above the audio band
//! gives the audio's noise, against 1 kHz at 60 % of the rated deviation that is the SINAD
class SDRBASE_API FMSubcarrierSquelch
{
public:
    FMSubcarrierSquelch();
    //! false if no noise band fits between the audio and the channel's flat part
    bool init(double fs, double audioBandwidth, double channelFlat, double emphasisUs);
    void setThresholds(double openDB, double closeDB) { m_openDB = openDB; m_closeDB = closeDB; }
    //! disc: the discriminator (rated deviation units), power: |iq|^2 of its input
    void process(double disc, double power);
    bool open() const { return m_open; }
    bool ok() const { return m_ok; } //!< false: no noise band fits, no squelch
    double sinadDB() const { return m_sinadDB; }
    void reset();

private:
    struct Biquad
    {
        double b0, b1, b2, a1, a2, z1, z2;
        double run(double x)
        {
            double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        double h2(double w) const;
    };
    static constexpr int m_nbSections = 4;
    Biquad m_hp[m_nbSections], m_lp[m_nbSections];
    double m_fs;
    double m_kAudio;
    double m_sRef;
    double m_openDB, m_closeDB;
    int m_blockLen, m_blockCount;
    double m_blockSum, m_blockPower;
    static constexpr int m_window = 4;
    double m_win[m_window];
    int m_winPos, m_winCount;
    double m_aboveS, m_belowS;
    bool m_open;
    double m_sinadDB;
    bool m_ok;
};

//! Receive one subcarrier: the multiplex (at the demodulator rate) to audio (at the audio rate)
class SDRBASE_API FMSubcarrierRx
{
public:
    FMSubcarrierRx();
    //! fs: multiplex rate, fa: audio rate; false if the subcarrier does not fit
    bool init(int fs, int fa, const FMSubcarrierSettings& settings);
    bool ready() const { return m_ready; }
    void stop() { m_ready = false; }
    //! x: the multiplex (1.0 = 75 kHz); true with an audio sample in *audio
    bool process(Real x, Real *audio);
    //! open also with the squelch off or when it cannot work (no noise band beside the audio)
    bool squelchOpen() const { return !m_settings.m_squelch || !m_squelch.ok() || m_squelch.open(); }
    double sinadDB() const { return m_squelch.sinadDB(); }
    //! measured over the last second: frequency error (Hz), deviation rms (Hz), injection (%)
    double offsetHz() const { return m_offsetHz; }
    double deviationRmsHz() const { return m_devRmsHz; }
    double injectionPercent() const { return m_injection; }

private:
    FMSubcarrierSettings m_settings;
    bool m_ready;
    int m_fs, m_fa;
    double m_ncoRe = 1.0, m_ncoIm = 0.0, m_rotRe = 1.0, m_rotIm = 0.0;
    unsigned int m_ncoCount = 0;
    Interpolator m_stage1;  //!< fs -> fi
    Interpolator m_stage2;  //!< fi -> fa: the channel filter
    Real m_dist1 = 1.0f, m_step1 = 1.0f, m_dist2 = 1.0f, m_step2 = 1.0f;
    Complex m_last;
    double m_k = 0.0;       //!< discriminator to rated deviation units
    // de-emphasis 1 / (1 + s tau), bilinear
    bool m_emph = false;
    double m_eb0 = 0.0, m_eb1 = 0.0, m_ea1 = 0.0, m_ex1 = 0.0, m_ey1 = 0.0;
    std::vector<Real> m_audioTaps; //!< audio low-pass (full, odd length)
    std::vector<Real> m_audioHist;
    unsigned int m_audioPtr;
    FMSubcarrierSquelch m_squelch;
    // measurements
    double m_sum = 0.0, m_sum2 = 0.0, m_mag = 0.0;
    int m_count = 0, m_measLen = 1;
    double m_offsetHz = 0.0, m_devRmsHz = 0.0, m_injection = 0.0;

    Real audioFilter(Real x);
};

//! Transmit one subcarrier: audio (at the audio rate, rated deviation units) into the multiplex
class SDRBASE_API FMSubcarrierTx
{
public:
    FMSubcarrierTx();
    //! fa: audio rate, fs: multiplex rate; false if the subcarrier does not fit
    bool init(int fa, int fs, const FMSubcarrierSettings& settings);
    bool ready() const { return m_ready; }
    void stop() { m_ready = false; }
    //! a new injection without a restart
    void setInjection(float percent) { m_settings.m_injection = percent; m_inj = percent / 100.0; }
    //! the share of the multiplex it takes (1.0 = 75 kHz), 0 while not sent
    double injection() const { return m_ready ? m_inj : 0.0; }
    //! true when an audio sample is wanted before the next modulate()
    bool needAudio() const { return m_dist >= 1.0f; }
    void pushAudio(Real audio);
    //! the subcarrier's next multiplex sample (1.0 = 75 kHz)
    Real modulate();
    double peak() const { return m_peak; } //!< highest deviation sent, rated units

private:
    FMSubcarrierSettings m_settings;
    bool m_ready;
    int m_fa, m_fs;
    double m_inj;
    std::vector<Real> m_audioTaps;
    std::vector<Real> m_audioHist;
    unsigned int m_audioPtr;
    bool m_emph = false;
    double m_eb0 = 0.0, m_eb1 = 0.0, m_ea1 = 0.0, m_ex1 = 0.0, m_ey1 = 0.0;
    // look-ahead scaler: a smooth gain, down before a peak arrives
    std::vector<Real> m_delay;
    std::vector<Real> m_peaks;
    unsigned int m_delayPtr = 0;
    double m_gain = 1.0, m_release = 0.0;
    double m_phi = 0.0, m_k = 0.0;
    Interpolator m_up; //!< fa -> fs, the shaping filter
    Real m_dist = 1.0f, m_step = 1.0f;
    Complex m_cur;
    double m_ncoRe = 1.0, m_ncoIm = 0.0, m_rotRe = 1.0, m_rotIm = 0.0;
    unsigned int m_ncoCount = 0;
    double m_peak;

    Real audioFilter(Real x);
};

#endif // INCLUDE_FMSUBCARRIER_H
