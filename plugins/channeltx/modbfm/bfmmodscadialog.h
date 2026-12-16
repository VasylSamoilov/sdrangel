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

#ifndef INCLUDE_BFMMODSCADIALOG_H
#define INCLUDE_BFMMODSCADIALOG_H

#include <QDialog>
#include <QStringList>

#include "bfmmodsettings.h"

class QComboBox;
class QDoubleSpinBox;
class QLabel;

/**
 * One SCA transmitter's options: audio source (device and channel, or a test tone), subcarrier
 * frequency, deviation, injection, audio bandwidth, pre-emphasis. Every change applies at once
 * (settingsChanged); Cancel restores the settings it opened with. Sending is switched with the
 * SCA button.
 */
class BFMModSCADialog : public QDialog
{
    Q_OBJECT
public:
    BFMModSCADialog(BFMModSettings& settings, int index, QWidget *parent = nullptr);
    //! the state now, shown while the dialog is open
    void setStatus(bool transmitting, double peak);
    void reject() override;

signals:
    void settingsChanged(const QStringList& settingsKeys);

private:
    BFMModSettings& m_settings;
    int m_index;
    BFMModSCASettings m_initial;
    QLabel *m_status;
    QLabel *m_warning;
    QComboBox *m_source;
    QComboBox *m_device;
    QComboBox *m_channel;
    QDoubleSpinBox *m_toneFrequency;
    QDoubleSpinBox *m_toneLevel;
    QDoubleSpinBox *m_frequency;
    QDoubleSpinBox *m_deviation;
    QDoubleSpinBox *m_injection;
    QDoubleSpinBox *m_audioBandwidth;
    QDoubleSpinBox *m_emphasis;

    BFMModSCASettings& sca() { return m_settings.m_sca[m_index]; }
    void display();
    void changed();
    void defaults();
    void showWarnings();
};

#endif // INCLUDE_BFMMODSCADIALOG_H
