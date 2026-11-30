///////////////////////////////////////////////////////////////////////////////////
// Copyright (C) 2019-2020, 2022-2023 Edouard Griffiths, F4EXB <f4exb06@gmail.com> //
// Copyright (C) 2022 Jon Beniston, M7RCE <jon@beniston.com>                     //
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

#include <stdio.h>
#include <complex.h>
#include <algorithm>

#include <QTime>
#include <QDebug>

#include "dsp/basebandsamplesink.h"
#include "dsp/datafifo.h"
#include "pipes/datapipes.h"
#include "util/messagequeue.h"
#include "maincore.h"

#include "rdsparser.h"
#include "bfmdemodsink.h"

// Discriminator scaling: (phase step / pi) * channelSampleRate / default_excursion,
// so the full deviation of +/- 75 kHz gives 2 * 75000 / 750000 = 0.2
const int  BFMDemodSink::default_excursion = 750000;
// Audio gain: the full deviation (75 kHz, discriminator 0.2) at the default
// volume 2.0 is -6 dBFS (16384), headroom for over-modulating stations
const Real BFMDemodSink::m_audioGain = 16384.0f / (0.2f * 2.0f);

// The audio band filter of the sum and the difference, as they are decimated to the
// audio rate: linear phase, flat to the AF bandwidth, 80 dB down 3.5 kHz above it
// (15 kHz: from 18.5 kHz, before the 19 kHz pilot) and below half the audio rate.
// Decimating the difference with a weaker filter folded its 38 kHz products into
// the audio (stereo THD+N -41 dB). 128 phases: the interpolator takes the nearest
// phase; with 16 a rate that is no multiple of the audio rate (256 kHz) had THD+N
// -37 dB at 14 kHz, with 128 -53 dB.
static void createAudioFilter(Interpolator& filter, int channelSampleRate, int audioSampleRate, Real afBandwidth)
{
    double stop = std::min(afBandwidth + 3500.0, 0.5 * audioSampleRate);
    double pass = std::min((double) afBandwidth, stop - 1000.0);
    filter.createKaiser(128, channelSampleRate, pass, stop, 80.0);
}

// Stereo blend from the measured CNR (BFMCNR). The weighted hiss (ITU-R 468) of
// full stereo is 19.7 dB over mono at any CNR. Full stereo from 25 dB, mono at
// 15 dB and below, linear in between (the whole difference); high blend: the
// difference above 3 kHz, where most of the stereo hiss is, goes faster (gone at
// 20 dB). Real stations received well read 24-28 dB (B210, good antenna, CNR from
// the RF spectrum 26.2-28.2 dB), which osmoradio's 42 / 35 dB put in mono. The
// timing (first order, attack toward a worse CNR, release toward a better one:
// blend 1 s / 4 s, high blend 0.5 s / 2 s, soft mute 0.12 s / 0.5 s) is the NXP
// TEF668X tuner's default.
const Real BFMDemodSink::m_blendCNRStereo = 25.0f;
const Real BFMDemodSink::m_blendCNRMono = 15.0f;
const Real BFMDemodSink::m_hiBlendCNRMono = 20.0f;

// Soft mute: below CNR 12 dB the audio goes down by as much as the weighted hiss
// rose over its level at 12 dB (so the hiss stays there), at most 20 dB. The tables:
// the rise over CNR 15 dB, measured on this demodulator (white noise at the CNR in
// 200 kHz, mono output, ITU-R 468), RF bandwidth 250 kHz (wide) and 180 kHz
// (narrow). It started at 15 dB: a station received at 16 dB pumped.
static const float softMuteStart = 12.0f;
static const int nbSoftMutePoints = 10;
static const float softMuteWide[nbSoftMutePoints][2] = { // CNR (dB), attenuation (dB)
    { 15.0f, 0.0f }, { 13.0f, 2.1f }, { 12.0f, 3.1f }, { 11.0f, 4.2f }, { 10.0f, 5.6f },
    { 9.0f, 7.7f }, { 8.0f, 11.1f }, { 7.0f, 14.5f }, { 6.0f, 18.8f }, { 5.0f, 22.9f }
};
static const float softMuteNarrow[nbSoftMutePoints][2] = {
    { 15.0f, 0.0f }, { 13.0f, 2.0f }, { 12.0f, 3.0f }, { 11.0f, 4.1f }, { 10.0f, 5.1f },
    { 9.0f, 6.3f }, { 8.0f, 8.2f }, { 7.0f, 10.8f }, { 6.0f, 14.5f }, { 5.0f, 18.9f }
};

// the hiss rise over CNR 15 dB at cnr, from the table
static float hissRiseDB(float cnr, bool wide)
{
    const float (*t)[2] = wide ? softMuteWide : softMuteNarrow;
    const int last = nbSoftMutePoints - 1;
    float db;

    if (cnr >= t[0][0]) {
        return 0.0f;
    }

    // below the last point: on with its slope
    db = t[last][1] + (t[last][0] - cnr) * (t[last][1] - t[last - 1][1]) / (t[last - 1][0] - t[last][0]);

    for (int k = 1; k < nbSoftMutePoints; k++)
    {
        if (cnr >= t[k][0])
        {
            db = t[k][1] + (cnr - t[k][0]) * (t[k - 1][1] - t[k][1]) / (t[k - 1][0] - t[k][0]);
            break;
        }
    }

    return db;
}

static float softMuteDB(float cnr, bool wide)
{
    if (cnr >= softMuteStart) {
        return 0.0f;
    }

    return std::min(hissRiseDB(cnr, wide) - hissRiseDB(softMuteStart, wide), 20.0f);
}

// An effective CNR following the estimate: toward a worse one with the attack time
// constant, toward a better one with the release's (first order)
static float cnrControl(float c, float cnr, float dt, float attack, float release)
{
    float a = dt / ((cnr < c) ? attack : release);
    return c + std::min(a, 1.0f) * (cnr - c);
}

void BFMDemodSink::updateBlendControls()
{
    const float dt = 0.001f;
    float cnr = m_cnr.valid() ? m_cnr.getCNRdB() : 0.0f;

    if (!m_cnr.enabled())
    {
        // RF bandwidth 140 kHz and less: no noise band inside the RF filter, no CNR;
        // as without the blend: full stereo with the pilot locked, no soft mute
        m_blendLo = m_blendHi = m_pilotPLL.locked() ? 1.0f : 0.0f;
        m_muteTarget = 1.0f;
        return;
    }

    if (m_pilotPLL.locked() && m_cnr.valid())
    {
        m_blendCNR = cnrControl(m_blendCNR, cnr, dt, 1.0f, 4.0f);
        m_hiBlendCNR = cnrControl(m_hiBlendCNR, cnr, dt, 0.5f, 2.0f);
        m_blendLo = std::clamp((m_blendCNR - m_blendCNRMono) / (m_blendCNRStereo - m_blendCNRMono), 0.0f, 1.0f);
        m_blendHi = std::clamp((m_hiBlendCNR - m_hiBlendCNRMono) / (m_blendCNRStereo - m_hiBlendCNRMono), 0.0f, 1.0f);
        // above 3 kHz never more stereo than below; without high blend the same
        m_blendHi = m_settings.m_highBlend ? std::min(m_blendHi, m_blendLo) : m_blendLo;
    }
    else
    {
        m_blendLo = m_blendHi = 0.0f;
        m_blendCNR = m_hiBlendCNR = m_blendCNRMono; // from mono again
    }

    if (m_settings.m_softMute && m_cnr.valid())
    {
        // above the start it does nothing: no need to follow higher
        m_muteCNR = std::min(cnrControl(m_muteCNR, cnr, dt, 0.12f, 0.5f), softMuteStart);
        m_muteTarget = std::pow(10.0f, -softMuteDB(m_muteCNR, m_settings.m_rfBandwidth >= 220000) / 20.0f);
    }
    else
    {
        m_muteTarget = 1.0f;
    }
}

void BFMDemodSink::processBlend(Real& sum, Real& diff)
{
    // the difference through a linear-phase 3 kHz low-pass, crossfaded with the
    // unfiltered difference; sum and difference delayed by the filter's half length
    // so that the matrix stays aligned
    Real low = m_hiBlendFilter.filter(diff);
    Real sumDelayed = m_blendDelaySum[m_blendDelayPtr];
    Real diffDelayed = m_blendDelayDiff[m_blendDelayPtr];
    m_blendDelaySum[m_blendDelayPtr] = sum;
    m_blendDelayDiff[m_blendDelayPtr] = diff;
    m_blendDelayPtr = (m_blendDelayPtr + 1) % m_blendDelaySum.size();
    sum = sumDelayed;
    diff = m_blendLo * low + m_blendHi * (diffDelayed - low);
}

Real BFMDemodSink::softMuteGain()
{
    if (!m_settings.m_stereoBlend || !m_settings.m_softMute) {
        return 1.0f;
    }

    m_muteGain += 0.02f * (m_muteTarget - m_muteGain); // ~1 ms at 48 kHz: no step
    return m_muteGain;
}

void BFMDemodSink::processRDS(const Complex& sample)
{
    bool bit;

    if (m_rdsDemod.process(sample, bit))
    {
        if (m_rdsDecoder.frameSync(bit)) {
            m_rdsParser.parseGroup(m_rdsDecoder.getGroup());
        }
    }
}

void BFMDemodSink::initBlend()
{
    m_hiBlendFilter.create(m_hiBlendTaps, m_audioSampleRate, 3000.0);
    m_blendDelaySum.assign(m_hiBlendTaps / 2, 0.0f);
    m_blendDelayDiff.assign(m_hiBlendTaps / 2, 0.0f);
    m_blendDelayPtr = 0;
    m_controlPeriod = std::max(1, m_audioSampleRate / 1000);
    m_controlCount = 0;
}

BFMDemodSink::BFMDemodSink() :
    m_channel(nullptr),
    m_channelSampleRate(48000),
    m_inputSampleRate(48000),
    m_channelFrequencyOffset(0),
    m_audioSampleRate(48000),
    m_audioBufferFill(0),
    m_audioFifo(48000),
    m_pilotPLL(19000/384000, 50/384000, 0.01),
    m_deemphasisFilterX(m_settings.getDeEmphasisTimeConstant() * 48000),
    m_deemphasisFilterY(m_settings.getDeEmphasisTimeConstant() * 48000),
	m_fmExcursion(default_excursion),
	m_diffGain(2.0),
	m_stereoMix(0.0),
	m_blendCNR(m_blendCNRMono),
	m_hiBlendCNR(m_blendCNRMono),
	m_blendLo(0.0),
	m_blendHi(0.0),
	m_muteCNR(softMuteStart),
	m_muteTarget(1.0),
	m_muteGain(1.0),
	m_blendDelayPtr(0),
	m_controlPeriod(48),
	m_controlCount(0),
	m_rds57Phase(0.0),
	m_rds57Step(2.0 * M_PI * 57000.0 / 48000.0)
{
    m_magsq = 0.0f;
    m_magsqSum = 0.0f;
    m_magsqPeak = 0.0f;
    m_magsqCount = 0;

    m_squelchLevel = 0;
    m_squelchState = 0;

    m_interpolatorDistance = 0.0f;
    m_interpolatorDistanceRemain = 0.0f;

    m_interpolatorRDSDistance = 0.0f;
    m_interpolatorRDSDistanceRemain = 0.0f;


    m_spectrumSink = nullptr;
    m_m1Arg = 0;

    m_rfFilter = new fftfilt(-50000.0 / 384000.0, 50000.0 / 384000.0, filtFftLen);

	m_deemphasisFilterX.configure(m_settings.getDeEmphasisTimeConstant() * m_channelSampleRate);
	m_deemphasisFilterY.configure(m_settings.getDeEmphasisTimeConstant() * m_channelSampleRate);
 	m_phaseDiscri.setFMScaling(384000/m_fmExcursion);

	m_audioBuffer.resize(1<<14);
	m_audioBufferFill = 0;

    m_demodBuffer.resize(1<<13);
    m_demodBufferFill = 0;

	initBlend();
	applySettings(QStringList(), m_settings, true);
    applyChannelSettings(m_channelSampleRate, m_channelFrequencyOffset, true);
}

BFMDemodSink::~BFMDemodSink()
{
    delete m_rfFilter;
}

void BFMDemodSink::feed(const SampleVector::const_iterator& begin, const SampleVector::const_iterator& end)
{
	Complex ci, cr;
	fftfilt::cmplx *rf;
	int rf_out;
	double msq;
	Real demod;

	m_sampleBuffer.clear();

	for (SampleVector::const_iterator it = begin; it != end; ++it)
	{
		Complex c(it->real() / SDR_RX_SCALEF, it->imag() / SDR_RX_SCALEF);
		c *= m_nco.nextIQ();

		if ((m_decimator.getDecim() > 1) && !m_decimator.decimate(c, c)) {
			continue; // half-band decimation to the demodulator's rate
		}

		rf_out = m_rfFilter->runFilt(c, &rf); // filter RF before demod

		for (int i =0 ; i  <rf_out; i++)
		{
			msq = rf[i].real()*rf[i].real() + rf[i].imag()*rf[i].imag();
            m_magsqSum += msq;

            if (msq > m_magsqPeak) {
                m_magsqPeak = msq;
            }

            m_magsqCount++;

			if (msq >= m_squelchLevel)
			{
			    if (m_squelchState < m_settings.m_rfBandwidth / 10) { // twice attack and decay rate
			        m_squelchState++;
			    }
			}
			else
			{
			    if (m_squelchState > 0) {
			        m_squelchState--;
			    }
			}

			if (m_squelchState > m_settings.m_rfBandwidth / 20) { // squelch open
				demod = m_phaseDiscri.phaseDiscriminator(rf[i]);
			} else {
				demod = 0;
			}

			if (m_settings.m_stereoBlend) {
				m_cnr.process(demod * 5.0f); // 1.0 = 75 kHz
			}

			if (!m_settings.m_showPilot) {
				m_sampleBuffer.push_back(Sample(demod * SDR_RX_SCALEF, 0.0));
			}

			// RDS also uses the pilot PLL's third harmonic. Keep the reference
			// running when mono audio is selected so RDS is independent of the
			// audio output mode and can free-run for mono+RDS transmissions.
			if (m_settings.m_audioStereo || m_settings.m_rdsActive) {
				m_pilotPLL.process(demod, m_pilotPLLSamples);
			}

			if (m_settings.m_rdsActive)
			{
				// The 57 kHz subcarrier is locked to the pilot's third harmonic in phase or in
				// quadrature (EN 50067 1.2): mixed down to I and Q, RDSDemod recovers its phase.
				// (Only the cosine product before: an in-phase subcarrier gave nothing.)
				// Without pilot lock (a mono station with RDS) the PLL runs to the edge of its
				// range (+-50 Hz: +-150 Hz at 57 kHz); a fixed 57 kHz is then within the
				// receiver's clock error of the subcarrier, which the phase recovery follows.
				m_rds57Phase += m_rds57Step;

				if (m_rds57Phase > 2.0 * M_PI) {
					m_rds57Phase -= 2.0 * M_PI;
				}

				Real phi3 = m_pilotPLL.locked() ? 3.0 * m_pilotPLLSamples[3] : m_rds57Phase;
				Complex r(demod * 2.0 * std::cos(phi3), demod * 2.0 * std::sin(phi3));

				if (m_interpolatorRDSDistance < 1.0f) // channel rate below 250 kHz: interpolate
				{
					while (!m_interpolatorRDS.interpolate(&m_interpolatorRDSDistanceRemain, r, &cr))
					{
						processRDS(cr);
						m_interpolatorRDSDistanceRemain += m_interpolatorRDSDistance;
					}
				}
				else if (m_interpolatorRDS.decimate(&m_interpolatorRDSDistanceRemain, r, &cr))
				{
					processRDS(cr);
					m_interpolatorRDSDistanceRemain += m_interpolatorRDSDistance;
				}
			}

			Real sampleStereo = 0.0f;
			Real diffDeemph = 0.0f;

			// Process stereo if stereo mode is selected

			if (m_settings.m_audioStereo)
			{
				if (m_settings.m_showPilot) {
					m_sampleBuffer.push_back(Sample(m_pilotPLLSamples[1] * SDR_RX_SCALEF, 0.0)); // debug 38 kHz pilot
				}

				// The multiplex carries M = (L+R)/2 and S = (L-R)/2 on the 38 kHz subcarrier
				// (ITU-R BS.450). The product with the unit 38 kHz reference gives S/2, so the
				// matrix L = M + S, R = M - S needs it times 2. LSB: the sum of the in-phase
				// and quadrature products (as their sum after decimation before).
				// m_diffGain also undoes the discriminator's response at 38 kHz.
				Real diff = m_settings.m_lsbStereo ?
					demod * m_diffGain * (m_pilotPLLSamples[1] + m_pilotPLLSamples[2]) :
					demod * m_diffGain * m_pilotPLLSamples[1];
				// De-emphasis on the difference at the channel rate (as on the sum)
				m_deemphasisFilterY.process(diff, diffDeemph);
			}

			// De-emphasis on the sum at the channel rate, before the audio filter: the RC
			// filter at 48 kHz was 1.4 dB too high at 15 kHz, at the channel rate < 0.05 dB.
			// Pre-emphasis is applied on L and R before multiplexing; being linear, it is
			// the same on the sum and the difference.
			// The sum (real part) and the difference (imaginary part) through one audio
			// filter: its taps are real, so the two do not mix (two filters before, each
			// with half of its work on a zero imaginary part)
			Real demodDeemph;
			m_deemphasisFilterX.process(demod, demodDeemph);
			Complex e(demodDeemph, diffDeemph);

			if (m_interpolator.decimate(&m_interpolatorDistanceRemain, e, &ci))
			{
				sampleStereo = ci.imag();
                qint16 sample_l;
                qint16 sample_r;

                Real sampleSum = ci.real();

                if (m_settings.m_stereoBlend && (++m_controlCount >= m_controlPeriod))
                {
                    updateBlendControls();
                    m_controlCount = 0;
                }

				if (m_settings.m_audioStereo)
				{
                    // The difference only with the pilot locked: without a pilot the free
                    // running reference demodulated noise into the audio (a mono station at
                    // CNR 35 dB: THD+N -50 dB instead of -70 dB). Faded in and out over
                    // 100 ms so that a change of lock does not click.
                    Real target = m_pilotPLL.locked() ? 1.0f : 0.0f;
                    Real step = 1.0f / (0.1f * m_audioSampleRate);
                    m_stereoMix += std::clamp(target - m_stereoMix, -step, step);

                    if (m_settings.m_stereoBlend) {
                        processBlend(sampleSum, sampleStereo);
                    }

                    sampleStereo *= m_stereoMix;
                    Real gain = softMuteGain();
                    sample_l = audioSample((sampleSum + sampleStereo) * gain);
                    sample_r = audioSample((sampleSum - sampleStereo) * gain);
				}
				else
				{
					qint16 sample = audioSample(sampleSum * softMuteGain());
                    sample_l = sample;
                    sample_r = sample;
				}

                m_audioBuffer[m_audioBufferFill].l = m_settings.m_audioMute ? 0 : sample_l;
                m_audioBuffer[m_audioBufferFill].r = m_settings.m_audioMute ? 0 : sample_r;
                m_demodBuffer[m_demodBufferFill++] = sample_l;
                m_demodBuffer[m_demodBufferFill++] = sample_r;

				++m_audioBufferFill;

				if (m_audioBufferFill >= m_audioBuffer.size())
				{
					std::size_t res = m_audioFifo.write((const quint8*)&m_audioBuffer[0], std::min(m_audioBufferFill, m_audioBuffer.size()));

					if (res != m_audioBufferFill)
                    {
						qDebug("BFMDemodSink::feed: %lu/%lu audio samples written", res, m_audioBufferFill);
                        m_audioFifo.clear();
					}

					m_audioBufferFill = 0;
				}

                if (m_demodBufferFill >= m_demodBuffer.size())
                {
                    QList<ObjectPipe*> dataPipes;
                    MainCore::instance()->getDataPipes().getDataPipes(m_channel, "demod", dataPipes);

                    if (dataPipes.size() > 0)
                    {
                        QList<ObjectPipe*>::iterator it = dataPipes.begin();

                        for (; it != dataPipes.end(); ++it)
                        {
                            DataFifo *fifo = qobject_cast<DataFifo*>((*it)->m_element);

                            if (fifo) {
                                fifo->write((quint8*) &m_demodBuffer[0], m_demodBuffer.size() * sizeof(qint16), DataFifo::DataTypeCI16);
                            }
                        }
                    }

                    m_demodBufferFill = 0;
                }

				m_interpolatorDistanceRemain += m_interpolatorDistance;
			}
		}
	}

	if (m_spectrumSink && (m_sampleBuffer.size() != 0))
	{
		m_spectrumSink->feed(m_sampleBuffer.begin(), m_sampleBuffer.end(), true);
		m_sampleBuffer.clear();
	}
}

void BFMDemodSink::applyAudioSampleRate(int sampleRate)
{
    if (sampleRate < 0)
    {
        qWarning("BFMDemodSink::applyAudioSampleRate: invalid sample rate: %d", sampleRate);
        return;
    }

    qDebug("BFMDemodSink::applyAudioSampleRate: %u", sampleRate);

    createAudioFilter(m_interpolator, m_channelSampleRate, sampleRate, m_settings.m_afBandwidth);
    m_interpolatorDistanceRemain = (Real) m_channelSampleRate / sampleRate;
    m_interpolatorDistance =  (Real) m_channelSampleRate / (Real) sampleRate;


    m_audioSampleRate = sampleRate;
    initBlend();

    if (m_channel)
    {
        QList<ObjectPipe*> pipes;
        MainCore::instance()->getMessagePipes().getMessagePipes(m_channel, "reportdemod", pipes);

        for (const auto& pipe : pipes)
        {
            MessageQueue *messageQueue = qobject_cast<MessageQueue*>(pipe->m_element);
            if (messageQueue) {
                messageQueue->push(MainCore::MsgChannelDemodReport::create(m_channel, sampleRate));
            }
        }
    }
}

void BFMDemodSink::applyChannelSettings(int channelSampleRate, int channelFrequencyOffset, bool force)
{
    qDebug() << "BFMDemodSink::applyChannelSettings:"
            << " channelSampleRate: " << channelSampleRate
            << " channelFrequencyOffset: " << channelFrequencyOffset;

    if((channelFrequencyOffset != m_channelFrequencyOffset) ||
        (channelSampleRate != m_inputSampleRate) || force)
    {
        m_nco.setFreq(-channelFrequencyOffset, channelSampleRate);
    }

    // The channelizer gives 2 to 4 times the rate the RF bandwidth needs (2.4 MS/s:
    // 600 kHz or 1.2 MHz for 250 kHz). Half-band decimation down to the lowest rate
    // that still holds 1.2 x the RF bandwidth: everything after it runs there
    // (600 kHz -> 300 kHz: CPU 7.3 -> ~4 % of a core).
    unsigned int log2Decim = 0;

    while ((log2Decim < 3) && ((channelSampleRate >> (log2Decim + 1)) >= 1.2 * m_settings.m_rfBandwidth)) {
        log2Decim++;
    }

    int demodSampleRate = channelSampleRate >> log2Decim;
    m_inputSampleRate = channelSampleRate;

    if ((1u << log2Decim) != m_decimator.getDecim()) {
        m_decimator.setLog2Decim(log2Decim);
    }

    channelSampleRate = demodSampleRate; // below: the demodulator's rate

    if ((channelSampleRate != m_channelSampleRate) || force)
    {
        m_pilotPLL.configure(19000.0/channelSampleRate, 50.0/channelSampleRate, 0.01);

        m_deemphasisFilterX.configure(m_settings.getDeEmphasisTimeConstant() * channelSampleRate);
        m_deemphasisFilterY.configure(m_settings.getDeEmphasisTimeConstant() * channelSampleRate);
        m_rds57Step = 2.0 * M_PI * 57000.0 / channelSampleRate;

        createAudioFilter(m_interpolator, channelSampleRate, m_audioSampleRate, m_settings.m_afBandwidth);
        m_interpolatorDistanceRemain = (Real) channelSampleRate / m_audioSampleRate;
        m_interpolatorDistance =  (Real) channelSampleRate / (Real) m_audioSampleRate;

        m_interpolatorRDS.create(4, channelSampleRate, 600.0);
        m_interpolatorRDSDistanceRemain = (Real) channelSampleRate / 250000.0;
        m_interpolatorRDSDistance =  (Real) channelSampleRate / 250000.0;

        Real lowCut = -(m_settings.m_rfBandwidth / 2.0) / channelSampleRate;
        Real hiCut  = (m_settings.m_rfBandwidth / 2.0) / channelSampleRate;
        m_rfFilter->create_filter(lowCut, hiCut);
        m_phaseDiscri.setFMScaling(channelSampleRate / m_fmExcursion);
        m_cnr.configure(channelSampleRate, 0.45 * m_settings.m_rfBandwidth);
        // The discriminator measures the phase step over one sample: a one-sample
        // average of the frequency, response sinc(f / rate). The difference rides on
        // 38 kHz (300 kHz: 0.974), the sum near 0 Hz (1.0); not compensated it limited
        // the separation to 37.6 dB.
        double x = M_PI * 38000.0 / channelSampleRate;
        m_diffGain = 2.0 * x / std::sin(x);
    }

    m_channelSampleRate = channelSampleRate;
    m_channelFrequencyOffset = channelFrequencyOffset;
}

void BFMDemodSink::applySettings(const QStringList& settingsKeys, const BFMDemodSettings& settings, bool force)
{
    qDebug() << "BFMDemodSink::applySettings: MsgConfigureBFMDemod:" << settings.getDebugString(settingsKeys, force);

    if ((settingsKeys.contains("audioStereo") && (settings.m_audioStereo != m_settings.m_audioStereo)) || force)
    {
        m_pilotPLL.configure(19000.0/m_channelSampleRate, 50.0/m_channelSampleRate, 0.01);
        applyAudioSampleRate(m_audioSampleRate); // re-apply audio sample rate to reconfigure interpolators
    }

    if ((settingsKeys.contains("deEmphasis") && (settings.getDeEmphasisTimeConstant() != m_settings.getDeEmphasisTimeConstant())) || force)
    {
        m_deemphasisFilterX.configure(settings.getDeEmphasisTimeConstant() * m_channelSampleRate);
        m_deemphasisFilterY.configure(settings.getDeEmphasisTimeConstant() * m_channelSampleRate);
    }

    if ((settingsKeys.contains("afBandwidth") && (settings.m_afBandwidth != m_settings.m_afBandwidth)) || force)
    {
        createAudioFilter(m_interpolator, m_channelSampleRate, m_audioSampleRate, settings.m_afBandwidth);
        m_interpolatorDistanceRemain = (Real) m_channelSampleRate / m_audioSampleRate;
        m_interpolatorDistance =  (Real) m_channelSampleRate / (Real) m_audioSampleRate;

        m_interpolatorRDS.create(4, m_channelSampleRate, 600.0);
        m_interpolatorRDSDistanceRemain = (Real) m_channelSampleRate / 250000.0;
        m_interpolatorRDSDistance =  (Real) m_channelSampleRate / 250000.0;

        m_lowpass.create(21, m_audioSampleRate, settings.m_afBandwidth);
    }

    if ((settingsKeys.contains("rfBandwidth") && (settings.m_rfBandwidth != m_settings.m_rfBandwidth)) || force)
    {
        Real lowCut = -(settings.m_rfBandwidth / 2.0) / m_channelSampleRate;
        Real hiCut  = (settings.m_rfBandwidth / 2.0) / m_channelSampleRate;
        m_rfFilter->create_filter(lowCut, hiCut);
        m_phaseDiscri.setFMScaling(m_channelSampleRate / m_fmExcursion);
        // the CNR bands only where the RF filter is flat (to 90 % of its half width)
        m_cnr.configure(m_channelSampleRate, 0.45 * settings.m_rfBandwidth);
    }

    if ((settingsKeys.contains("squelch") && (settings.m_squelch != m_settings.m_squelch)) || force) {
        m_squelchLevel = std::pow(10.0, settings.m_squelch / 10.0);
    }

    bool rfBandwidthChanged = settingsKeys.contains("rfBandwidth") && (settings.m_rfBandwidth != m_settings.m_rfBandwidth);

    if (force) {
        m_settings = settings;
    } else {
        m_settings.applySettings(settingsKeys, settings);
    }

    if (rfBandwidthChanged || force) { // the decimation follows the RF bandwidth
        applyChannelSettings(m_inputSampleRate, m_channelFrequencyOffset, true);
    }
}
