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

#ifndef INCLUDE_BFMDEMODSCADIALOG_H
#define INCLUDE_BFMDEMODSCADIALOG_H

#include <QDialog>
#include <QStringList>

#include "bfmdemodsettings.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;

/**
 * One SCA receiver's options: audio device and channel, subcarrier frequency, deviation,
 * audio bandwidth, de-emphasis, squelch. Every change applies at once (settingsChanged);
 * Cancel restores the settings it opened with. Decoding is switched with the SCA button.
 */
class BFMDemodSCADialog : public QDialog
{
    Q_OBJECT
public:
    BFMDemodSCADialog(BFMDemodSettings& settings, int index, QWidget *parent = nullptr);
    //! the measured state, shown while the dialog is open
    void setStatus(bool running, bool decoding, bool open, double sinadDB, double injection, double offsetHz, double deviationRmsHz);
    void reject() override;

signals:
    void settingsChanged(const QStringList& settingsKeys);

private:
    BFMDemodSettings& m_settings;
    int m_index;
    BFMDemodSCASettings m_initial;
    QLabel *m_status;
    QComboBox *m_device;
    QComboBox *m_channel;
    QDoubleSpinBox *m_frequency;
    QDoubleSpinBox *m_deviation;
    QDoubleSpinBox *m_audioBandwidth;
    QDoubleSpinBox *m_emphasis;
    QCheckBox *m_squelch;
    QDoubleSpinBox *m_squelchOpen;
    QDoubleSpinBox *m_squelchClose;

    BFMDemodSCASettings& sca() { return m_settings.m_sca[m_index]; }
    void display();
    void changed();
    void defaults();
};

#endif // INCLUDE_BFMDEMODSCADIALOG_H
