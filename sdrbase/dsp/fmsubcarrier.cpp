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

#include <algorithm>
#include <cmath>

#include "fmsubcarrier.h"

// Filters: 80 dB. The transmit shaping filter is flat to deviation + 3 kHz and stops from
// deviation + 5 kHz; the receive channel filter is flat to deviation + 3 kHz and stops from
// deviation + 4 kHz below 75 kHz (RDS beside it), + 5 kHz above. Audio low-pass stops from 1.3 x
// its bandwidth.
static const double filterAttenuation = 80.0;
static const double txPassGuard = 3000.0;
static const double txStopGuard = 5000.0;
static const double rxPassGuard = 3000.0;
static const double rxStopGuard = 4000.0;
static const double rxStopGuardHigh = 5000.0;
static const double audioStop = 1.3;
static const double emphasisPole = 20000.0; //!< the pre-emphasis' upper pole (Hz)
static const double rxLevel = 0.5;          //!< the rated deviation comes back at -6 dBFS
static const double intermediateRate = 64000.0; //!< first receive stage: down to about this
static const int phaseSteps = 64;

const float FMSubcarrierSettings::m_rdsDeviation = 4000.0f;

FMSubcarrierSettings::FMSubcarrierSettings()
{
    resetToDefaults(67000.0f);
}

void FMSubcarrierSettings::resetToDefaults(float frequency)
{
    m_enabled = false;
    m_frequency = frequency;
    m_deviation = frequency > 75000.0f ? 5000.0f : 6000.0f;
    m_injection = 10.0f;
    m_audioBandwidth = 5000.0f;
    m_emphasis = 0.0f;
    m_squelch = true;
    m_squelchOpen = 12.0f;
    m_squelchClose = 8.0f;
}

void FMSubcarrierSettings::bound()
{
    m_frequency = std::clamp(m_frequency, 20000.0f, 99000.0f);
    m_deviation = std::clamp(m_deviation, 1000.0f, 15000.0f);
    m_injection = std::clamp(m_injection, 0.5f, 30.0f);
    m_audioBandwidth = std::clamp(m_audioBandwidth, 1000.0f, 10000.0f);
    m_emphasis = std::clamp(m_emphasis, 0.0f, 300.0f);
    m_squelchOpen = std::clamp(m_squelchOpen, 0.0f, 40.0f);
    m_squelchClose = std::clamp(m_squelchClose, 0.0f, m_squelchOpen);
}

float FMSubcarrierSettings::extent() const
{
    return m_frequency + m_deviation + txStopGuard;
}

// Kaiser low-pass taps (odd length, full), flat to pass, attenuation from stop (Hz at fs)
static std::vector<Real> kaiserLowPass(double fs, double pass, double stop, double attenuation)
{
    double beta = attenuation > 50.0 ? 0.1102 * (attenuation - 8.7) : 0.5842 * std::pow(attenuation - 21.0, 0.4) + 0.07886 * (attenuation - 21.0);
    int n = (int) std::ceil((attenuation - 8.0) / (2.285 * 2.0 * M_PI * (stop - pass) / fs));
    n |= 1;
    double fc = 0.5 * (pass + stop) / fs;
    double center = 0.5 * (n - 1);
    auto i0 = [](double x) {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 60; k++)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
            if (term < sum * 1e-15) {
                break;
            }
        }
        return sum;
    };
    double i0beta = i0(beta);
    std::vector<Real> taps(n);

    for (int i = 0; i < n; i++)
    {
        double t = i - center;
        double r = t / center;
        double sinc = (t == 0.0) ? 2.0 * fc : std::sin(2.0 * M_PI * fc * t) / (M_PI * t);
        taps[i] = sinc * i0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / i0beta;
    }

    return taps;
}

static Real firRun(const std::vector<Real>& taps, std::vector<Real>& hist, unsigned int& ptr, Real x)
{
    const unsigned int n = taps.size();
    hist[ptr] = x;
    hist[ptr + n] = x; // doubled history: a contiguous window
    ptr = (ptr + 1) % n;
    const Real *h = &hist[ptr];
    Real acc = 0;

    for (unsigned int i = 0; i < n; i++) {
        acc += taps[i] * h[i];
    }

    return acc;
}

// first order emphasis, bilinear: pre (1 + s tau) / (1 + s tau2), de 1 / (1 + s tau); 1 at DC
static bool emphasisInit(double fs, double tauUs, bool pre, double& b0, double& b1, double& a1)
{
    double tau = tauUs * 1e-6;

    if (tau <= 0.0) {
        return false;
    }

    double k = 2.0 * fs;
    double nb0, nb1, a0, na1;

    if (pre)
    {
        double pole = std::min(emphasisPole, 0.4 * fs);
        double tau2 = 1.0 / (2.0 * M_PI * pole);
        nb0 = 1.0 + tau * k;
        nb1 = 1.0 - tau * k;
        a0 = 1.0 + tau2 * k;
        na1 = 1.0 - tau2 * k;
    }
    else
    {
        nb0 = 1.0;
        nb1 = 1.0;
        a0 = 1.0 + tau * k;
        na1 = 1.0 - tau * k;
    }

    b0 = nb0 / a0;
    b1 = nb1 / a0;
    a1 = na1 / a0;
    return true;
}

// ---------------------------------------------------------------- squelch

static const double sqlAudioLow = 300.0;  //!< the SINAD's audio band: 300 Hz .. bandwidth
static const double sqlMinBand = 500.0;
static const double sqlRef = 0.6;         //!< the test modulation: 60 % of the rated deviation
static const double sqlAttackS = 0.030;
static const double sqlCloseS = 0.060;
static const double sqlBlockS = 0.005;
static const double sqlNoInput = 1e-12;

double FMSubcarrierSquelch::Biquad::h2(double w) const
{
    double nr = b0 + b1 * std::cos(w) + b2 * std::cos(2.0 * w);
    double ni = -b1 * std::sin(w) - b2 * std::sin(2.0 * w);
    double dr = 1.0 + a1 * std::cos(w) + a2 * std::cos(2.0 * w);
    double di = -a1 * std::sin(w) - a2 * std::sin(2.0 * w);
    return (nr * nr + ni * ni) / (dr * dr + di * di);
}

FMSubcarrierSquelch::FMSubcarrierSquelch() :
    m_fs(48000.0),
    m_kAudio(0.0),
    m_sRef(sqlRef * sqlRef / 2.0),
    m_openDB(12.0),
    m_closeDB(8.0),
    m_blockLen(1),
    m_ok(false)
{
    reset();
}

bool FMSubcarrierSquelch::init(double fs, double audioBandwidth, double channelFlat, double emphasisUs)
{
    double lo = audioBandwidth + 800.0;
    double hi = std::min(channelFlat, 0.45 * fs);
    m_fs = fs;
    m_ok = (hi - lo >= sqlMinBand) && (audioBandwidth > sqlAudioLow);
    reset();

    if (!m_ok) {
        return false;
    }

    // the noise band: two cascades of second order Butterworth sections (8th order each)
    auto design = [](Biquad& s, double f, double fs, bool high) {
        double w0 = 2.0 * M_PI * f / fs, c = std::cos(w0), alpha = std::sin(w0) / (2.0 * M_SQRT1_2);
        double a0 = 1.0 + alpha;
        s.b0 = (high ? (1.0 + c) : (1.0 - c)) / 2.0 / a0;
        s.b1 = (high ? -(1.0 + c) : (1.0 - c)) / a0;
        s.b2 = s.b0;
        s.a1 = -2.0 * c / a0;
        s.a2 = (1.0 - alpha) / a0;
        s.z1 = s.z2 = 0.0;
    };

    for (int i = 0; i < m_nbSections; i++)
    {
        design(m_hp[i], lo, fs, true);
        design(m_lp[i], hi, fs, false);
    }

    // FM noise (density ~ f^2) in the audio band (after the de-emphasis, 1 at 1 kHz) per what the
    // band filters pass
    double wt = 2.0 * M_PI * emphasisUs * 1e-6, d1k = 1.0 + (wt * 1000.0) * (wt * 1000.0);
    double num = 0.0, den = 0.0, df = 10.0;

    for (double f = df / 2.0; f < fs / 2.0; f += df)
    {
        double w = 2.0 * M_PI * f / fs;
        double g = std::pow(m_hp[0].h2(w) * m_lp[0].h2(w), m_nbSections);
        den += f * f * g;

        if ((f >= sqlAudioLow) && (f < audioBandwidth)) {
            num += f * f * d1k / (1.0 + (wt * f) * (wt * f));
        }
    }

    m_kAudio = num / den;
    m_blockLen = std::max(1, (int) (sqlBlockS * fs));
    reset();
    return true;
}

void FMSubcarrierSquelch::reset()
{
    for (int i = 0; i < m_nbSections; i++)
    {
        m_hp[i].z1 = m_hp[i].z2 = 0.0;
        m_lp[i].z1 = m_lp[i].z2 = 0.0;
    }

    m_blockCount = 0;
    m_blockSum = m_blockPower = 0.0;
    std::fill(m_win, m_win + m_window, 0.0);
    m_winPos = m_winCount = 0;
    m_aboveS = m_belowS = 0.0;
    m_open = false;
    m_sinadDB = 0.0;
}

void FMSubcarrierSquelch::process(double disc, double power)
{
    if (!m_ok) {
        return;
    }

    double y = disc;

    for (int i = 0; i < m_nbSections; i++) {
        y = m_lp[i].run(m_hp[i].run(y));
    }

    m_blockSum += y * y;
    m_blockPower += power;

    if (++m_blockCount < m_blockLen) {
        return;
    }

    bool noInput = m_blockPower / m_blockLen < sqlNoInput;
    m_win[m_winPos] = m_blockSum / m_blockLen;
    m_winPos = (m_winPos + 1) % m_window;
    m_winCount = std::min(m_winCount + 1, m_window);
    m_blockCount = 0;
    m_blockSum = m_blockPower = 0.0;
    double p = 0.0;

    for (int i = 0; i < m_winCount; i++) {
        p += m_win[i];
    }

    double nAudio = (p / m_winCount) * m_kAudio;
    double sinad = nAudio > 0.0 ? 10.0 * std::log10((m_sRef + nAudio) / nAudio) : 99.0;

    if (noInput || (m_winCount < m_window)) {
        sinad = 0.0;
    }

    m_sinadDB = sinad;
    double dt = (double) m_blockLen / m_fs;

    if (!m_open)
    {
        m_aboveS = sinad >= m_openDB ? m_aboveS + dt : 0.0;

        if (m_aboveS >= sqlAttackS)
        {
            m_open = true;
            m_belowS = 0.0;
        }
    }
    else
    {
        m_belowS = (sinad < m_closeDB) || noInput ? m_belowS + dt : 0.0;

        if ((m_belowS >= sqlCloseS) || noInput)
        {
            m_open = false;
            m_aboveS = 0.0;
        }
    }
}

// ---------------------------------------------------------------- receive

FMSubcarrierRx::FMSubcarrierRx() :
    m_ready(false),
    m_fs(0),
    m_fa(0),
    m_audioPtr(0)
{
}

bool FMSubcarrierRx::init(int fs, int fa, const FMSubcarrierSettings& settings)
{
    m_settings = settings;
    m_ready = false;
    m_fs = fs;
    m_fa = fa;
    double pass = settings.m_deviation + rxPassGuard;
    double stopEdge = settings.m_deviation + (settings.m_frequency > 75000.0f ? rxStopGuardHigh : rxStopGuard);

    if ((fs <= 0) || (fa <= 0) || (settings.m_deviation <= 0.0f) || (settings.m_audioBandwidth <= 0.0f)
        || (fa > fs) || (settings.m_frequency + stopEdge >= fs / 2.0) || (stopEdge >= fa / 2.0)) {
        return false;
    }

    // stage 1: an integer decimation down to about 64 kHz (not below the audio rate: stage 2
    // only decimates), only keeping the channel clear of aliases; stage 2: the channel filter,
    // down to the audio rate
    int d = std::max(1, (int) std::floor(fs / std::max(intermediateRate, (double) fa)));
    double fi = (double) fs / d;

    if (fi - stopEdge <= pass)
    {
        d = 1;
        fi = fs;
    }

    m_stage1.createKaiser(phaseSteps, fs, pass, fi - stopEdge, filterAttenuation);
    m_step1 = (Real) d;
    m_dist1 = m_step1;
    m_stage2.createKaiser(phaseSteps, fi, pass, stopEdge, filterAttenuation);
    m_step2 = (Real) (fi / fa);
    m_dist2 = m_step2;

    m_ncoRe = 1.0;
    m_ncoIm = 0.0;
    m_rotRe = std::cos(2.0 * M_PI * settings.m_frequency / fs);
    m_rotIm = std::sin(2.0 * M_PI * settings.m_frequency / fs);
    m_ncoCount = 0;
    m_last = Complex(1.0f, 0.0f);
    m_k = fa / (2.0 * M_PI * settings.m_deviation);
    m_emph = emphasisInit(fa, settings.m_emphasis, false, m_eb0, m_eb1, m_ea1);
    m_ex1 = m_ey1 = 0.0;
    m_audioTaps = kaiserLowPass(fa, settings.m_audioBandwidth, settings.m_audioBandwidth * audioStop, filterAttenuation);
    m_audioHist.assign(2 * m_audioTaps.size(), 0.0f);
    m_audioPtr = 0;

    if (m_squelch.init(fa, settings.m_audioBandwidth, pass, settings.m_emphasis)) {
        m_squelch.setThresholds(settings.m_squelchOpen, settings.m_squelchClose);
    }

    m_sum = m_sum2 = m_mag = 0.0;
    m_count = -fa / 10; // the first 100 ms (filters filling) not measured
    m_measLen = fa;
    m_offsetHz = m_devRmsHz = m_injection = 0.0;
    m_ready = true;
    return true;
}

Real FMSubcarrierRx::audioFilter(Real x)
{
    return firRun(m_audioTaps, m_audioHist, m_audioPtr, x);
}

bool FMSubcarrierRx::process(Real x, Real *audio)
{
    if (!m_ready) {
        return false;
    }

    // down to 0 Hz: 2 x for the full subcarrier amplitude (one sideband kept)
    Complex z((Real) (2.0 * x * m_ncoRe), (Real) (-2.0 * x * m_ncoIm));
    double a = m_ncoRe * m_rotRe - m_ncoIm * m_rotIm;
    double b = m_ncoRe * m_rotIm + m_ncoIm * m_rotRe;

    if ((++m_ncoCount & 1023) == 0)
    {
        double g = 1.5 - 0.5 * (a * a + b * b);
        a *= g;
        b *= g;
    }

    m_ncoRe = a;
    m_ncoIm = b;
    Complex c1;

    if (!m_stage1.decimate(&m_dist1, z, &c1)) {
        return false;
    }

    m_dist1 += m_step1;
    Complex c2;

    if (!m_stage2.decimate(&m_dist2, c1, &c2)) {
        return false;
    }

    m_dist2 += m_step2;

    // discriminator, in units of the rated deviation
    Complex p = c2 * std::conj(m_last);
    m_last = c2;
    double d = (p.real() == 0.0f && p.imag() == 0.0f) ? 0.0 : std::atan2(p.imag(), p.real()) * m_k;
    double power = std::norm(c2);

    if (m_count >= 0)
    {
        m_sum += d;
        m_sum2 += d * d;
        m_mag += std::sqrt(power);
    }

    if (++m_count >= m_measLen)
    {
        double mean = m_sum / m_count, var = m_sum2 / m_count - mean * mean;
        m_offsetHz = mean * m_settings.m_deviation;
        m_devRmsHz = std::sqrt(std::max(var, 0.0)) * m_settings.m_deviation;
        m_injection = 100.0 * m_mag / m_count;
        m_sum = m_sum2 = m_mag = 0.0;
        m_count = 0;
    }

    if (m_settings.m_squelch) {
        m_squelch.process(d, power);
    }

    double e = d;

    if (m_emph)
    {
        e = m_eb0 * d + m_eb1 * m_ex1 - m_ea1 * m_ey1;
        m_ex1 = d;
        m_ey1 = e;
    }

    Real y = audioFilter((Real) e);
    *audio = squelchOpen() ? (Real) (y * rxLevel) : 0.0f;
    return true;
}

// ---------------------------------------------------------------- transmit

static const double limAheadS = 0.005;
static const double limReleaseS = 1.5;
static const double limTarget = 0.98;

FMSubcarrierTx::FMSubcarrierTx() :
    m_ready(false),
    m_fa(0),
    m_fs(0),
    m_inj(0.0),
    m_audioPtr(0),
    m_peak(0.0)
{
}

bool FMSubcarrierTx::init(int fa, int fs, const FMSubcarrierSettings& settings)
{
    m_settings = settings;
    m_ready = false;
    m_fa = fa;
    m_fs = fs;
    double pass = settings.m_deviation + txPassGuard;
    double stopEdge = settings.m_deviation + txStopGuard;

    if ((fs <= 0) || (fa <= 0) || (settings.m_deviation <= 0.0f) || (settings.m_audioBandwidth <= 0.0f)
        || (fa > fs) || (settings.m_frequency + stopEdge >= fs / 2.0) || (stopEdge >= fa / 2.0)) {
        return false;
    }

    m_inj = settings.m_injection / 100.0;
    m_audioTaps = kaiserLowPass(fa, settings.m_audioBandwidth, settings.m_audioBandwidth * audioStop, filterAttenuation);
    m_audioHist.assign(2 * m_audioTaps.size(), 0.0f);
    m_audioPtr = 0;
    m_emph = emphasisInit(fa, settings.m_emphasis, true, m_eb0, m_eb1, m_ea1);
    m_ex1 = m_ey1 = 0.0;
    int ahead = std::max(1, (int) (limAheadS * fa));
    m_delay.assign(ahead, 0.0f);
    m_peaks.assign(ahead + 1, 0.0f);
    m_delayPtr = 0;
    m_gain = 1.0;
    m_release = 1.0 - std::exp(-1.0 / (limReleaseS * fa));
    m_phi = 0.0;
    m_k = 2.0 * M_PI * settings.m_deviation / fa;
    m_up.createKaiser(phaseSteps, fa, pass, stopEdge, filterAttenuation);
    m_step = (Real) ((double) fa / fs);
    m_dist = 1.0f; // an audio sample first
    m_cur = Complex(1.0f, 0.0f);
    m_ncoRe = 1.0;
    m_ncoIm = 0.0;
    m_rotRe = std::cos(2.0 * M_PI * settings.m_frequency / fs);
    m_rotIm = std::sin(2.0 * M_PI * settings.m_frequency / fs);
    m_ncoCount = 0;
    m_peak = 0.0;
    m_ready = true;
    return true;
}

Real FMSubcarrierTx::audioFilter(Real x)
{
    return firRun(m_audioTaps, m_audioHist, m_audioPtr, x);
}

void FMSubcarrierTx::pushAudio(Real audio)
{
    double x = audio;

    if (m_emph)
    {
        double e = m_eb0 * x + m_eb1 * m_ex1 - m_ea1 * m_ey1;
        m_ex1 = x;
        m_ey1 = e;
        x = e;
    }

    Real y = audioFilter((Real) x);

    // look-ahead scaler: the gain needed by any sample in the delay line, applied to the oldest
    const unsigned int n = m_delay.size();
    Real out = m_delay[m_delayPtr];
    m_delay[m_delayPtr] = y;
    m_peaks[m_delayPtr] = std::fabs(y);
    m_delayPtr = (m_delayPtr + 1) % n;
    Real mx = *std::max_element(m_peaks.begin(), m_peaks.begin() + n);
    double need = mx > limTarget ? limTarget / mx : 1.0;

    if (need < m_gain) {
        m_gain = need;
    } else {
        m_gain += (need - m_gain) * m_release;
    }

    double v = out * m_gain;
    m_peak = std::max(m_peak, std::fabs(v));
    m_phi += m_k * v;

    if (m_phi > M_PI) {
        m_phi -= 2.0 * M_PI;
    } else if (m_phi < -M_PI) {
        m_phi += 2.0 * M_PI;
    }

    m_cur = Complex((Real) std::cos(m_phi), (Real) std::sin(m_phi));
}

Real FMSubcarrierTx::modulate()
{
    Complex z;
    m_up.interpolate(&m_dist, m_cur, &z); // takes m_cur when due: needAudio() asked for it before
    m_dist += m_step;
    Real s = (Real) (m_inj * (z.real() * m_ncoRe - z.imag() * m_ncoIm));
    double a = m_ncoRe * m_rotRe - m_ncoIm * m_rotIm;
    double b = m_ncoRe * m_rotIm + m_ncoIm * m_rotRe;

    if ((++m_ncoCount & 1023) == 0)
    {
        double g = 1.5 - 0.5 * (a * a + b * b);
        a *= g;
        b *= g;
    }

    m_ncoRe = a;
    m_ncoIm = b;
    return s;
}
