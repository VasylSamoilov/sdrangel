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

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include "audio/audiodeviceinfo.h"
#include "audio/audiodevicemanager.h"

#include "bfmmodscadialog.h"

static QDoubleSpinBox *spin(QWidget *parent, double min, double max, double step, int decimals, const QString& suffix, const QString& toolTip)
{
    QDoubleSpinBox *box = new QDoubleSpinBox(parent);
    box->setRange(min, max);
    box->setSingleStep(step);
    box->setDecimals(decimals);
    box->setSuffix(suffix);
    box->setToolTip(toolTip);
    box->setKeyboardTracking(false);
    return box;
}

BFMModSCADialog::BFMModSCADialog(BFMModSettings& settings, int index, QWidget *parent) :
    QDialog(parent),
    m_settings(settings),
    m_index(index),
    m_initial(settings.m_sca[index])
{
    setWindowTitle(QString("SCA %1").arg(index + 1));
    QVBoxLayout *layout = new QVBoxLayout(this);

    m_status = new QLabel(this);
    layout->addWidget(m_status);

    QGridLayout *grid = new QGridLayout();
    layout->addLayout(grid);
    int row = 0;
    auto add = [&](const QString& label, QWidget *widget) {
        QLabel *name = new QLabel(label, this);
        name->setToolTip(widget->toolTip());
        grid->addWidget(name, row, 0);
        grid->addWidget(widget, row, 1);
        row++;
    };

    m_source = new QComboBox(this);
    m_source->setToolTip("What the subcarrier carries: the audio of an input device, or a test tone");
    m_source->addItems({"Audio device", "Test tone"});
    add("Source", m_source);

    m_device = new QComboBox(this);
    m_device->setToolTip("Audio input device of this subcarrier");
    m_device->addItem(AudioDeviceManager::m_defaultDeviceName);

    for (const AudioDeviceInfo& info : AudioDeviceInfo::availableInputDevices()) {
        m_device->addItem(info.deviceName());
    }

    add("Audio device", m_device);

    m_channel = new QComboBox(this);
    m_channel->setToolTip("The subcarrier is mono: left and right mixed, or the left or right channel only (another SCA can take the other)");
    m_channel->addItems({"Mono (left + right)", "Left", "Right"});
    add("Audio channel", m_channel);

    m_toneFrequency = spin(this, 100.0, 10000.0, 100.0, 0, " Hz", "Test tone frequency");
    add("Tone", m_toneFrequency);
    m_toneLevel = spin(this, -60.0, 0.0, 1.0, 1, " dB", "Test tone level: 0 dB is the rated deviation");
    add("Tone level", m_toneLevel);

    m_frequency = spin(this, 20.0, 99.0, 1.0, 1, " kHz", "Subcarrier frequency: 67 or 92 kHz in practice (47 CFR 73.319: 53 to 99 kHz with stereo)");
    add("Frequency", m_frequency);
    m_deviation = spin(this, 1.0, 15.0, 0.5, 1, " kHz", "Rated deviation of the subcarrier, reached by audio at 0 dBFS. Practice +-6 kHz at 67 kHz (+-4 kHz beside RDS), +-5 kHz at 92 kHz");
    add("Deviation", m_deviation);
    m_injection = spin(this, 0.5, 30.0, 0.5, 1, " %", "Injection: the subcarrier's share of the deviation (10 % in practice), taken from the programme's share");
    add("Injection", m_injection);
    m_audioBandwidth = spin(this, 1.0, 10.0, 0.5, 1, " kHz", "Audio bandwidth: 5 kHz in practice");
    add("Audio bandwidth", m_audioBandwidth);
    m_emphasis = spin(this, 0.0, 300.0, 25.0, 0, " us", "Pre-emphasis time constant, 0 flat: there is no standard (stations from flat to about 150 us)");
    m_emphasis->setSpecialValueText("Flat");
    add("Pre-emphasis", m_emphasis);

    m_warning = new QLabel(this);
    m_warning->setWordWrap(true);
    m_warning->setStyleSheet("QLabel { color : rgb(255,180,0); }");
    layout->addWidget(m_warning);

    QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults, this);
    buttons->button(QDialogButtonBox::RestoreDefaults)->setText("Defaults");
    buttons->button(QDialogButtonBox::RestoreDefaults)->setToolTip("The defaults of this subcarrier (source kept)");
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &BFMModSCADialog::reject);
    connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this, &BFMModSCADialog::defaults);

    for (QComboBox *box : {m_source, m_device, m_channel}) {
        connect(box, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) { changed(); });
    }

    for (QDoubleSpinBox *box : {m_toneFrequency, m_toneLevel, m_frequency, m_deviation, m_injection, m_audioBandwidth, m_emphasis}) {
        connect(box, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double) { changed(); });
    }

    setStatus(false, 0.0);
    display();
}

void BFMModSCADialog::setStatus(bool transmitting, double peak)
{
    if (!sca().m_subcarrier.m_enabled) {
        m_status->setText("Not sent: switch it on with its button");
    } else if (!transmitting) {
        m_status->setText("Not sent: the subcarrier does not fit the channel rate (raise the RF bandwidth)");
    } else {
        m_status->setText(QString("Sent, peak %1 % of the rated deviation").arg(peak * 100.0, 0, 'f', 0));
    }
}

// the settings to the widgets
void BFMModSCADialog::display()
{
    const BFMModSCASettings& s = sca();
    QSignalBlocker b1(m_source), b2(m_device), b3(m_channel), b4(m_toneFrequency), b5(m_toneLevel);
    QSignalBlocker b6(m_frequency), b7(m_deviation), b8(m_injection), b9(m_audioBandwidth), b10(m_emphasis);
    bool tone = s.m_toneFrequency > 0.0f;
    int device = m_device->findText(s.m_audioDeviceName);

    if (device < 0)
    {
        m_device->addItem(s.m_audioDeviceName); // not present now: kept
        device = m_device->count() - 1;
    }

    m_source->setCurrentIndex(tone ? 1 : 0);
    m_device->setCurrentIndex(device);
    m_channel->setCurrentIndex((int) s.m_audioChannel);
    m_toneFrequency->setValue(tone ? s.m_toneFrequency : 1000.0);
    m_toneLevel->setValue(s.m_toneLevel);
    m_device->setEnabled(!tone);
    m_channel->setEnabled(!tone);
    m_toneFrequency->setEnabled(tone);
    m_toneLevel->setEnabled(tone);
    m_frequency->setValue(s.m_subcarrier.m_frequency / 1000.0);
    m_deviation->setValue(s.m_subcarrier.m_deviation / 1000.0);
    m_injection->setValue(s.m_subcarrier.m_injection);
    m_audioBandwidth->setValue(s.m_subcarrier.m_audioBandwidth / 1000.0);
    m_emphasis->setValue(s.m_subcarrier.m_emphasis);
    showWarnings();
}

// what the settings risk, in words
void BFMModSCADialog::showWarnings()
{
    QStringList warnings;
    const FMSubcarrierSettings& s = sca().m_subcarrier;

    if (m_settings.m_rfBandwidth < 300000.0f) {
        warnings.append(QString("RF bandwidth %1 kHz cuts the subcarriers: 300 kHz recommended").arg(m_settings.m_rfBandwidth / 1000.0, 0, 'f', 0));
    }

    if (m_settings.m_rdsActive && s.rdsTooClose()) {
        warnings.append(QString("+-%1 kHz at %2 kHz puts RDS into its channel: +-4 kHz recommended beside RDS")
            .arg(s.m_deviation / 1000.0, 0, 'f', 1).arg(s.m_frequency / 1000.0, 0, 'f', 0));
    }

    float total = 0.0f, above75 = 0.0f;

    for (int i = 0; i < BFMModSettings::m_nbSCA; i++)
    {
        const FMSubcarrierSettings& o = (i == m_index) ? s : m_settings.m_sca[i].m_subcarrier;

        if (o.m_enabled || (i == m_index))
        {
            total += o.m_injection;
            above75 += o.m_frequency > 75000.0f ? o.m_injection : 0.0f;
        }
    }

    float max = m_settings.m_audioStereo ? 20.0f : 30.0f;

    if (total > max + 1e-3f) {
        warnings.append(QString("Subcarriers together %1 %: 47 CFR 73.319 allows %2 % %3").arg(total, 0, 'f', 1).arg(max, 0, 'f', 0).arg(m_settings.m_audioStereo ? "with stereo" : "in mono"));
    }
    if (above75 > 10.0f + 1e-3f) {
        warnings.append(QString("Subcarriers above 75 kHz together %1 %: 47 CFR 73.319 allows 10 %").arg(above75, 0, 'f', 1));
    }

    m_warning->setText(warnings.join("\n"));
    m_warning->setVisible(!warnings.isEmpty());
}

// the widgets to the settings, applied at once
void BFMModSCADialog::changed()
{
    BFMModSCASettings& s = sca();
    s.m_toneFrequency = m_source->currentIndex() == 1 ? m_toneFrequency->value() : 0.0f;
    s.m_toneLevel = m_toneLevel->value();
    s.m_audioDeviceName = m_device->currentText();
    s.m_audioChannel = (BFMModSCASettings::AudioChannel) m_channel->currentIndex();
    s.m_subcarrier.m_frequency = m_frequency->value() * 1000.0;
    s.m_subcarrier.m_deviation = m_deviation->value() * 1000.0;
    s.m_subcarrier.m_injection = m_injection->value();
    s.m_subcarrier.m_audioBandwidth = m_audioBandwidth->value() * 1000.0;
    s.m_subcarrier.m_emphasis = m_emphasis->value();
    display();
    emit settingsChanged(QStringList({BFMModSettings::scaKey(m_index)}));
}

void BFMModSCADialog::defaults()
{
    BFMModSCASettings& s = sca();
    bool enabled = s.m_subcarrier.m_enabled;
    s.m_subcarrier.resetToDefaults(m_index == 0 ? 67000.0f : 92000.0f);
    s.m_subcarrier.m_enabled = enabled;
    display();
    emit settingsChanged(QStringList({BFMModSettings::scaKey(m_index)}));
}

void BFMModSCADialog::reject()
{
    BFMModSCASettings restored = m_initial;
    restored.m_subcarrier.m_enabled = sca().m_subcarrier.m_enabled; // switched with the button, not here

    if (restored.serialize() != sca().serialize()) // nothing to restore: no restart on air
    {
        sca() = restored;
        emit settingsChanged(QStringList({BFMModSettings::scaKey(m_index)}));
    }

    QDialog::reject();
}
