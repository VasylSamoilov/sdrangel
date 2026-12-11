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

#include <QHBoxLayout>
#include <QLabel>
#include <QToolButton>
#include <QVBoxLayout>

#include "device/deviceuiset.h"
#include "gui/basicchannelsettingsdialog.h"
#include "gui/dialogpositioner.h"
#include "gui/rollupcontents.h"
#include "maincore.h"
#include "plugin/pluginapi.h"

#include "carrierchips.h"
#include "carrierradio.h"
#include "cellularopen.h"
#include "cellularrx.h"
#include "cellularrxgui.h"

namespace
{

// carrier ids are network * 10000 + channel number
const int kIdStride = 10000;

} // namespace

CellularRxGUI* CellularRxGUI::create(PluginAPI* pluginAPI, DeviceUISet *deviceUISet, BasebandSampleSink *rxChannel)
{
    return new CellularRxGUI(pluginAPI, deviceUISet, rxChannel);
}

void CellularRxGUI::destroy()
{
    delete this;
}

CellularRxGUI::CellularRxGUI(PluginAPI* pluginAPI, DeviceUISet *deviceUISet, BasebandSampleSink *rxChannel, QWidget* parent) :
    ChannelGUI(parent),
    m_pluginAPI(pluginAPI),
    m_deviceUISet(deviceUISet),
    m_channelMarker(this),
    m_tickCount(0)
{
    setAttribute(Qt::WA_DeleteOnClose, true);
    m_helpURL = "plugins/channelrx/cellularrx/readme.md";
    m_cellularRx = reinterpret_cast<CellularRx*>(rxChannel);
    m_cellularRx->setMessageQueueToGUI(getInputMessageQueue());

    RollupContents *rollupContents = getRollupContents();
    QWidget *carriers = new QWidget(rollupContents);
    carriers->setObjectName("carriers");
    carriers->setWindowTitle("Carriers");
    QVBoxLayout *layout = new QVBoxLayout(carriers);
    layout->setContentsMargins(3, 3, 3, 3);
    // the button that opens the Cellular feature (as the paging channels open the Message Center), then the span
    QHBoxLayout *top = new QHBoxLayout();
    QToolButton *openCellular = new QToolButton(carriers);
    CellularOpen::setupButton(openCellular);
    top->addWidget(openCellular, 0, Qt::AlignTop);
    m_span = new QLabel(carriers);
    m_span->setWordWrap(true);
    top->addWidget(m_span, 1);
    layout->addLayout(top);
    // the chips flow into as many rows as the width of the window needs
    m_chips = new CellularCarrierChips(carriers, true);
    layout->addWidget(m_chips);
    carriers->setMinimumHeight(60);

    setSizePolicy(rollupContents->sizePolicy());
    rollupContents->arrangeRollups();
    connect(rollupContents, SIGNAL(widgetRolled(QWidget*,bool)), this, SLOT(onWidgetRolled(QWidget*,bool)));
    connect(this, SIGNAL(customContextMenuRequested(const QPoint &)), this, SLOT(onMenuDialogCalled(const QPoint &)));
    connect(getInputMessageQueue(), SIGNAL(messageEnqueued()), this, SLOT(handleInputMessages()));
    connect(&MainCore::instance()->getMasterTimer(), SIGNAL(timeout()), this, SLOT(tick())); // 50 ms

    m_channelMarker.blockSignals(true);
    m_channelMarker.setColor(QColor::fromRgb(m_settings.m_rgbColor));
    m_channelMarker.setBandwidth(0);
    m_channelMarker.setCenterFrequency(0);
    m_channelMarker.setTitle(m_settings.m_title);
    m_channelMarker.blockSignals(false);
    m_channelMarker.setVisible(false);
    m_settings.setRollupState(&m_rollupState);

    displaySettings();
    sizeToContents();
    m_resizer.enableChildMouseTracking();
}

CellularRxGUI::~CellularRxGUI()
{
    disconnect(&MainCore::instance()->getMasterTimer(), SIGNAL(timeout()), this, SLOT(tick()));
}

void CellularRxGUI::resetToDefaults()
{
    m_settings.resetToDefaults();
    displaySettings();
}

QByteArray CellularRxGUI::serialize() const
{
    return m_settings.serialize();
}

bool CellularRxGUI::deserialize(const QByteArray& data)
{
    const bool ok = m_settings.deserialize(data);

    displaySettings();
    return ok;
}

void CellularRxGUI::displaySettings()
{
    m_channelMarker.blockSignals(true);
    m_channelMarker.setTitle(m_settings.m_title);
    m_channelMarker.blockSignals(false);
    m_channelMarker.setColor(QColor::fromRgb(m_settings.m_rgbColor));
    setTitleColor(QColor::fromRgb(m_settings.m_rgbColor));
    setWindowTitle(m_settings.m_title);
    setTitle(m_settings.m_title);
    getRollupContents()->restoreState(m_rollupState);
}

void CellularRxGUI::handleInputMessages()
{
    Message* message;

    while ((message = getInputMessageQueue()->pop())) {
        delete message;
    }
}

void CellularRxGUI::onWidgetRolled(QWidget* widget, bool rollDown)
{
    (void) widget;
    (void) rollDown;
    getRollupContents()->saveState(m_rollupState);
}

void CellularRxGUI::onMenuDialogCalled(const QPoint& p)
{
    if (m_contextMenuType == ContextMenuType::ContextMenuChannelSettings)
    {
        BasicChannelSettingsDialog dialog(&m_channelMarker, this);
        dialog.setDefaultTitle(m_displayedName);
        dialog.move(p);
        new DialogPositioner(&dialog, true);
        dialog.exec();

        m_settings.m_rgbColor = m_channelMarker.getColor().rgb();
        m_settings.m_title = m_channelMarker.getTitle();
        setWindowTitle(m_settings.m_title);
        setTitle(m_settings.m_title);
        setTitleColor(m_settings.m_rgbColor);
    }

    resetContextMenuType();
}

// the chips flow into as many rows as the width needs: the window takes the height of the rows
// (SDRangel fits a channel window to its contents only when a section rolls up or down)
void CellularRxGUI::fitHeight()
{
    m_chips->invalidateHeights();       // their height for the width is cached
    getRollupContents()->arrangeRollups();
    sizeToContents();
    if (isMaximized()) {
        return;
    }
    const int h = std::max(minimumHeight(), std::min(height(), maximumHeight()));
    if (h != height()) {
        resize(width(), h);
    }
}

void CellularRxGUI::resizeEvent(QResizeEvent *event)
{
    ChannelGUI::resizeEvent(event);
    fitHeight();
}

void CellularRxGUI::tick()
{
    if (++m_tickCount % 10 != 0) {          // twice a second
        return;
    }

    const CellularRxBaseband::Status status = m_cellularRx->status();
    const double centre = static_cast<double>(m_cellularRx->getDeviceCenterFrequency());
    QString span = QString("%1 MHz, %2 kS/s").arg(centre / 1e6, 0, 'f', 4).arg(status.sampleRate / 1e3, 0, 'f', 1);

    if (status.sampleRate <= 0.0) {
        span = "The device is not running";
    } else if (!status.supported) {
        span += QString(" - not usable: the rate has to be at least %1 kS/s").arg(modemcellular::CarrierRadio::kMinRate / 1e3, 0, 'f', 0);
    } else if (status.carriers.empty()) {
        span += " - no carriers: start a network in the Cellular feature";
    }
    m_span->setText(span);
    m_span->setToolTip(QString("%1 blocks received").arg(status.batches));

    const std::map<int, QString> names = m_cellularRx->networkNames();
    const std::map<int, QString> types = m_cellularRx->carrierTypes();
    const std::map<int, modemcellular::WireSpeech::Carrier> speech = m_cellularRx->speech();
    std::vector<CellularChipView> views;
    for (size_t i = 0; i < status.carriers.size(); i++)
    {
        const modemcellular::CarrierTuning& t = status.carriers[i];
        CellularChipView v;
        const int network = t.id / kIdStride;
        const auto name = names.find(network);
        const auto type = types.find(t.id);
        v.id = t.id;
        v.network = name != names.end() && !name->second.isEmpty() ? name->second : QString("Network %1").arg(network);
        v.type = type != types.end() ? type->second : QString();
        v.hasLevel = i < status.levels.size();
        v.levelDb = v.hasLevel ? status.levels[i] : -100.0f;
        const auto s = speech.find(t.id);
        v.hasSpeech = s != speech.end();
        if (v.hasSpeech) {
            v.speech = s->second;
        }
        // a call on it: green; else it listens
        v.state = v.hasSpeech && v.speech.live ? CellularChipView::State::Call : CellularChipView::State::Listening;
        QStringList tip;
        tip << QString("%1, channel %2 %3").arg(v.network).arg(t.id % kIdStride).arg(v.type).trimmed();
        tip << QString("%1 kHz from the centre").arg(t.offset / 1e3, 0, 'f', 1);
        tip << QString("Received: %1 dB").arg(v.levelDb, 0, 'f', 1);
        if (v.hasSpeech) {
            tip << cellularSpeechText(v.speech, "From the phone");
        }
        v.tooltip = tip.join("\n");
        views.push_back(v);
    }
    if (m_chips->setViews(views)) {
        fitHeight();        // the chips are laid out anew: their rows' height
    }
}
