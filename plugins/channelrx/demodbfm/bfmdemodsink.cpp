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

BFMDemodSink::BFMDemodSink() :
    m_channel(nullptr),
    m_channelSampleRate(48000),
    m_channelFrequencyOffset(0),
    m_audioSampleRate(48000),
    m_audioBufferFill(0),
    m_audioFifo(48000),
    m_pilotPLL(19000/384000, 50/384000, 0.01),
    m_deemphasisFilterX(m_settings.getDeEmphasisTimeConstant() * 48000),
    m_deemphasisFilterY(m_settings.getDeEmphasisTimeConstant() * 48000),
	m_fmExcursion(default_excursion),
	m_diffGain(2.0),
	m_stereoMix(0.0)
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

    m_interpolatorStereoDistance = 0.0f;
    m_interpolatorStereoDistanceRemain = 0.0f;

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

	applySettings(QStringList(), m_settings, true);
    applyChannelSettings(m_channelSampleRate, m_channelFrequencyOffset, true);
}

BFMDemodSink::~BFMDemodSink()
{
    delete m_rfFilter;
}

void BFMDemodSink::feed(const SampleVector::const_iterator& begin, const SampleVector::const_iterator& end)
{
	Complex ci, cs, cr;
	fftfilt::cmplx *rf;
	int rf_out;
	double msq;
	Real demod;

	m_sampleBuffer.clear();

	for (SampleVector::const_iterator it = begin; it != end; ++it)
	{
		Complex c(it->real() / SDR_RX_SCALEF, it->imag() / SDR_RX_SCALEF);
		c *= m_nco.nextIQ();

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
				//Complex r(demod * 2.0 * std::cos(3.0 * m_pilotPLLSamples[3]), 0.0);
				Complex r(demod * 2.0 * std::cos(3.0 * m_pilotPLLSamples[3]), 0.0);

				if (m_interpolatorRDS.decimate(&m_interpolatorRDSDistanceRemain, r, &cr))
				{
					bool bit;

					if (m_rdsDemod.process(cr.real(), bit))
					{
						if (m_rdsDecoder.frameSync(bit)) {
						    m_rdsParser.parseGroup(m_rdsDecoder.getGroup());
						}
					}

					m_interpolatorRDSDistanceRemain += m_interpolatorRDSDistance;
				}
			}

			Real sampleStereo = 0.0f;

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
				Real diffDeemph;
				m_deemphasisFilterY.process(diff, diffDeemph);
				Complex s(diffDeemph, 0);

				if (m_interpolatorStereo.decimate(&m_interpolatorStereoDistanceRemain, s, &cs))
				{
					sampleStereo = cs.real();
					m_interpolatorStereoDistanceRemain += m_interpolatorStereoDistance;
				}
			}

			// De-emphasis on the sum at the channel rate, before the audio filter: the RC
			// filter at 48 kHz was 1.4 dB too high at 15 kHz, at the channel rate < 0.05 dB.
			// Pre-emphasis is applied on L and R before multiplexing; being linear, it is
			// the same on the sum and the difference.
			Real demodDeemph;
			m_deemphasisFilterX.process(demod, demodDeemph);
			Complex e(demodDeemph, 0);

			if (m_interpolator.decimate(&m_interpolatorDistanceRemain, e, &ci))
			{
                qint16 sample_l;
                qint16 sample_r;

				if (m_settings.m_audioStereo)
				{
                    // The difference only with the pilot locked: without a pilot the free
                    // running reference demodulated noise into the audio (a mono station at
                    // CNR 35 dB: THD+N -50 dB instead of -70 dB). Faded in and out over
                    // 100 ms so that a change of lock does not click.
                    Real target = m_pilotPLL.locked() ? 1.0f : 0.0f;
                    Real step = 1.0f / (0.1f * m_audioSampleRate);
                    m_stereoMix += std::clamp(target - m_stereoMix, -step, step);
                    sampleStereo *= m_stereoMix;
                    sample_l = audioSample(ci.real() + sampleStereo);
                    sample_r = audioSample(ci.real() - sampleStereo);
				}
				else
				{
					qint16 sample = audioSample(ci.real());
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

    createAudioFilter(m_interpolatorStereo, m_channelSampleRate, sampleRate, m_settings.m_afBandwidth);
    m_interpolatorStereoDistanceRemain = (Real) m_channelSampleRate / sampleRate;
    m_interpolatorStereoDistance =  (Real) m_channelSampleRate / (Real) sampleRate;


    m_audioSampleRate = sampleRate;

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
        (channelSampleRate != m_channelSampleRate) || force)
    {
        m_nco.setFreq(-channelFrequencyOffset, channelSampleRate);
    }

    if ((channelSampleRate != m_channelSampleRate) || force)
    {
        m_pilotPLL.configure(19000.0/channelSampleRate, 50.0/channelSampleRate, 0.01);

        m_deemphasisFilterX.configure(m_settings.getDeEmphasisTimeConstant() * channelSampleRate);
        m_deemphasisFilterY.configure(m_settings.getDeEmphasisTimeConstant() * channelSampleRate);

        createAudioFilter(m_interpolator, channelSampleRate, m_audioSampleRate, m_settings.m_afBandwidth);
        m_interpolatorDistanceRemain = (Real) channelSampleRate / m_audioSampleRate;
        m_interpolatorDistance =  (Real) channelSampleRate / (Real) m_audioSampleRate;

        createAudioFilter(m_interpolatorStereo, channelSampleRate, m_audioSampleRate, m_settings.m_afBandwidth);
        m_interpolatorStereoDistanceRemain = (Real) channelSampleRate / m_audioSampleRate;
        m_interpolatorStereoDistance =  (Real) channelSampleRate / (Real) m_audioSampleRate;

        m_interpolatorRDS.create(4, channelSampleRate, 600.0);
        m_interpolatorRDSDistanceRemain = (Real) channelSampleRate / 250000.0;
        m_interpolatorRDSDistance =  (Real) channelSampleRate / 250000.0;

        Real lowCut = -(m_settings.m_rfBandwidth / 2.0) / channelSampleRate;
        Real hiCut  = (m_settings.m_rfBandwidth / 2.0) / channelSampleRate;
        m_rfFilter->create_filter(lowCut, hiCut);
        m_phaseDiscri.setFMScaling(channelSampleRate / m_fmExcursion);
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

        createAudioFilter(m_interpolatorStereo, m_channelSampleRate, m_audioSampleRate, settings.m_afBandwidth);
        m_interpolatorStereoDistanceRemain = (Real) m_channelSampleRate / m_audioSampleRate;
        m_interpolatorStereoDistance =  (Real) m_channelSampleRate / (Real) m_audioSampleRate;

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
    }

    if ((settingsKeys.contains("squelch") && (settings.m_squelch != m_settings.m_squelch)) || force) {
        m_squelchLevel = std::pow(10.0, settings.m_squelch / 10.0);
    }

    if (force) {
        m_settings = settings;
    } else {
        m_settings.applySettings(settingsKeys, settings);
    }
}
