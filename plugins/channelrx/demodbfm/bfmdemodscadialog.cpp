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

#include <QCheckBox>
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

#include "bfmdemodscadialog.h"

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

BFMDemodSCADialog::BFMDemodSCADialog(BFMDemodSettings& settings, int index, QWidget *parent) :
    QDialog(parent),
    m_settings(settings),
    m_index(index),
    m_initial(settings.m_sca[index])
{
    setWindowTitle(QString("SCA %1").arg(index + 1));
    QVBoxLayout *layout = new QVBoxLayout(this);

    m_status = new QLabel(this);
    m_status->setToolTip("The subcarrier measured now (over the last second)");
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

    m_device = new QComboBox(this);
    m_device->setToolTip("Audio output device of this subcarrier");
    m_device->addItem(AudioDeviceManager::m_defaultDeviceName);

    for (const AudioDeviceInfo& info : AudioDeviceInfo::availableOutputDevices()) {
        m_device->addItem(info.deviceName());
    }

    add("Audio device", m_device);

    m_channel = new QComboBox(this);
    m_channel->setToolTip("The subcarrier is mono: to both channels, or to the left or right one only (another SCA can use the other)");
    m_channel->addItems({"Both", "Left", "Right"});
    add("Audio channel", m_channel);

    m_frequency = spin(this, 20.0, 99.0, 1.0, 1, " kHz", "Subcarrier frequency: 67 or 92 kHz in practice");
    add("Frequency", m_frequency);
    m_deviation = spin(this, 1.0, 15.0, 0.5, 1, " kHz", "Rated deviation of the subcarrier: comes out at -6 dBFS. Practice +-6 kHz at 67 kHz (+-4 kHz beside RDS), +-5 kHz at 92 kHz");
    add("Deviation", m_deviation);
    m_audioBandwidth = spin(this, 1.0, 10.0, 0.5, 1, " kHz", "Audio bandwidth: 5 kHz in practice");
    add("Audio bandwidth", m_audioBandwidth);
    m_emphasis = spin(this, 0.0, 300.0, 25.0, 0, " us", "De-emphasis time constant, 0 flat: there is no standard (stations from flat to about 150 us)");
    m_emphasis->setSpecialValueText("Flat");
    add("De-emphasis", m_emphasis);

    m_squelch = new QCheckBox("Squelch: mute while the subcarrier is missing or weak", this);
    m_squelch->setToolTip("Noise squelch on the subcarrier's SINAD");
    grid->addWidget(m_squelch, row++, 0, 1, 2);
    m_squelchOpen = spin(this, 0.0, 40.0, 1.0, 0, " dB", "The squelch opens at this SINAD");
    add("Opens at", m_squelchOpen);
    m_squelchClose = spin(this, 0.0, 40.0, 1.0, 0, " dB", "The squelch closes below this SINAD (at most where it opens)");
    add("Closes below", m_squelchClose);

    QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults, this);
    buttons->button(QDialogButtonBox::RestoreDefaults)->setText("Defaults");
    buttons->button(QDialogButtonBox::RestoreDefaults)->setToolTip("The defaults of this subcarrier (audio device and channel kept)");
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &BFMDemodSCADialog::reject);
    connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this, &BFMDemodSCADialog::defaults);
    connect(m_device, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) { changed(); });
    connect(m_channel, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) { changed(); });

    for (QDoubleSpinBox *box : {m_frequency, m_deviation, m_audioBandwidth, m_emphasis, m_squelchOpen, m_squelchClose}) {
        connect(box, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double) { changed(); });
    }

    connect(m_squelch, &QCheckBox::toggled, this, [this](bool) { changed(); });

    setStatus(false, false, false, 0.0, 0.0, 0.0, 0.0);
    display();
}

void BFMDemodSCADialog::setStatus(bool running, bool decoding, bool open, double sinadDB, double injection, double offsetHz, double deviationRmsHz)
{
    if (!sca().m_subcarrier.m_enabled) {
        m_status->setText("Not decoding: switch it on with its button");
    } else if (!running) {
        m_status->setText("Not decoding: the channel is stopped");
    } else if (!decoding) {
        m_status->setText("Not decoding: the subcarrier does not fit the channel rate (device sample rate too low)");
    } else {
        m_status->setText(QString("%1, SINAD %2 dB, injection %3 %, offset %4 Hz, deviation %5 kHz rms")
            .arg(open ? "Open" : "Squelched")
            .arg(sinadDB, 0, 'f', 1)
            .arg(injection, 0, 'f', 1)
            .arg(offsetHz, 0, 'f', 0)
            .arg(deviationRmsHz / 1000.0, 0, 'f', 1));
    }
}

// the settings to the widgets
void BFMDemodSCADialog::display()
{
    const BFMDemodSCASettings& s = sca();
    QSignalBlocker b1(m_device), b2(m_channel), b3(m_frequency), b4(m_deviation), b5(m_audioBandwidth);
    QSignalBlocker b6(m_emphasis), b7(m_squelch), b8(m_squelchOpen), b9(m_squelchClose);
    int device = m_device->findText(s.m_audioDeviceName);

    if (device < 0)
    {
        m_device->addItem(s.m_audioDeviceName); // not present now: kept
        device = m_device->count() - 1;
    }

    m_device->setCurrentIndex(device);
    m_channel->setCurrentIndex((int) s.m_audioChannel);
    m_frequency->setValue(s.m_subcarrier.m_frequency / 1000.0);
    m_deviation->setValue(s.m_subcarrier.m_deviation / 1000.0);
    m_audioBandwidth->setValue(s.m_subcarrier.m_audioBandwidth / 1000.0);
    m_emphasis->setValue(s.m_subcarrier.m_emphasis);
    m_squelch->setChecked(s.m_subcarrier.m_squelch);
    m_squelchOpen->setValue(s.m_subcarrier.m_squelchOpen);
    m_squelchClose->setValue(s.m_subcarrier.m_squelchClose);
    m_squelchOpen->setEnabled(s.m_subcarrier.m_squelch);
    m_squelchClose->setEnabled(s.m_subcarrier.m_squelch);
}

// the widgets to the settings, applied at once
void BFMDemodSCADialog::changed()
{
    BFMDemodSCASettings& s = sca();
    s.m_audioDeviceName = m_device->currentText();
    s.m_audioChannel = (BFMDemodSCASettings::AudioChannel) m_channel->currentIndex();
    s.m_subcarrier.m_frequency = m_frequency->value() * 1000.0;
    s.m_subcarrier.m_deviation = m_deviation->value() * 1000.0;
    s.m_subcarrier.m_audioBandwidth = m_audioBandwidth->value() * 1000.0;
    s.m_subcarrier.m_emphasis = m_emphasis->value();
    s.m_subcarrier.m_squelch = m_squelch->isChecked();
    s.m_subcarrier.m_squelchOpen = m_squelchOpen->value();
    s.m_subcarrier.m_squelchClose = std::min(m_squelchClose->value(), m_squelchOpen->value());
    display();
    emit settingsChanged(QStringList({BFMDemodSettings::scaKey(m_index)}));
}

void BFMDemodSCADialog::defaults()
{
    BFMDemodSCASettings& s = sca();
    bool enabled = s.m_subcarrier.m_enabled;
    s.m_subcarrier.resetToDefaults(m_index == 0 ? 67000.0f : 92000.0f);
    s.m_subcarrier.m_enabled = enabled;
    display();
    emit settingsChanged(QStringList({BFMDemodSettings::scaKey(m_index)}));
}

void BFMDemodSCADialog::reject()
{
    BFMDemodSCASettings restored = m_initial;
    restored.m_subcarrier.m_enabled = sca().m_subcarrier.m_enabled; // switched with the button, not here

    if (restored.serialize() != sca().serialize()) // nothing to restore: no restart
    {
        sca() = restored;
        emit settingsChanged(QStringList({BFMDemodSettings::scaKey(m_index)}));
    }

    QDialog::reject();
}
