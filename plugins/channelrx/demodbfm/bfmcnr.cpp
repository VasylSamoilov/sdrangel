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

#include <cmath>

#include "bfmcnr.h"

// Calibrated on IQ with white noise at a known CNR in 200 kHz (an ideal BS.450
// stereo signal, 50 kHz deviation): CNR 10 to 60 dB within +-0.4 dB at channel
// rates 300 and 600 kHz, RF bandwidth 180 and 250 kHz. At 256 kHz with 250 kHz
// (the rate as wide as the signal) it reads up to 1.6 dB low.
const double BFMCNR::m_k = -155.25;

BFMCNR::BFMCNR() :
    m_bands(),
    m_nbBands(0),
    m_powA(0.0),
    m_count(0),
    m_updatePeriod(1),
    m_valid(false),
    m_cnrdB(0.0)
{
}

void BFMCNR::configure(double fs, double flat)
{
    static const double fc[m_maxBands] = { 63500.0, 100000.0 };
    static const double bw[m_maxBands] = { 800.0, 2000.0 };

    m_nbBands = 0;

    for (int b = 0; b < m_maxBands; b++)
    {
        if ((fc[b] + 2.0 * bw[b] > 0.5 * fs) || (fc[b] + 2.0 * bw[b] > flat)) {
            continue; // the rate or the RF filter does not reach it
        }

        Band& band = m_bands[m_nbBands++];
        band.rotRe = std::cos(2.0 * M_PI * fc[b] / fs);
        band.rotIm = std::sin(2.0 * M_PI * fc[b] / fs);
        band.phRe = 1.0;
        band.phIm = 0.0;

        for (int k = 0; k < m_nbPoles; k++) {
            band.lpRe[k] = band.lpIm[k] = 0.0;
        }

        band.lpA = 1.0 - std::exp(-2.0 * M_PI * bw[b] / fs);
        band.pow = 0.0;
        // the discriminator (phase step over one sample) passes the noise at fc with sinc(fc / fs)
        double x = M_PI * fc[b] / fs;
        double sinc = std::sin(x) / x;
        band.norm = 1.0 / (0.98 * bw[b] * fc[b] * fc[b] * sinc * sinc);
    }

    m_powA = 1.0 - std::exp(-1.0 / (0.2 * fs));
    m_count = 0;
    m_updatePeriod = (int) (fs / 1000.0); // 1 ms
    m_valid = false;
}

void BFMCNR::update()
{
    double dmin = 0.0;

    for (int b = 0; b < m_nbBands; b++)
    {
        Band& band = m_bands[b];
        // the phasor back to unit length
        double m = std::sqrt(band.phRe * band.phRe + band.phIm * band.phIm);
        band.phRe /= m;
        band.phIm /= m;
        double d = band.pow * band.norm;

        if ((d > 0.0) && ((dmin == 0.0) || (d < dmin))) {
            dmin = d;
        }
    }

    if (dmin > 0.0)
    {
        m_cnrdB = m_k - 10.0 * std::log10(dmin);
        m_valid = true;
    }

    m_count = 0;
}
