///////////////////////////////////////////////////////////////////////////////////
// Copyright (C) 2026 Vasyl Samoilov <vasyl.samoilov@gmail.com>                  //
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

#ifndef MODEMCELLULAR_CARRIERCHIPS_H_
#define MODEMCELLULAR_CARRIERCHIPS_H_

// The carriers of the Cellular Rx and Cellular Tx channels as small status chips (Qt Widgets, header
// only, for those GUIs). A chip: the channel number on the colour of its state (red: transmitted,
// green: a call on it, none: listening, grey: configured and idle) and the type; under it the
// level of the call's speech (live, or the last call dimmed); the receiver's level as a thin bar.
// The rest (network, offset, level, queue, the call's numbers) is in its tooltip; an abnormal
// value marks it with an orange "!". Per network a header, only with more than one.

#include <algorithm>
#include <map>
#include <vector>

#include <QLabel>
#include <QPainter>
#include <QVBoxLayout>
#include <QWidget>

#include "gui/flowlayout.h"

#include "carrierwire.h"
#include "speechpaint.h"

struct CellularChipView
{
    enum class State { Idle, Listening, Transmitted, Call };

    int id = 0;                     // network * 10000 + channel
    QString network;
    QString type;                   // "CC/PC", "VC" ...
    State state = State::Idle;
    QString stateText;              // what the carrier does now, as the network names it ("control", "idle (no call)")
    bool warn = false;              // something abnormal (in the tooltip)
    bool hasLevel = false;          // the receiver's level, dB of full scale
    float levelDb = -100.0f;
    bool hasSpeech = false;
    modemcellular::WireSpeech::Carrier speech;
    QString tooltip;
};

class CellularCarrierChip : public QWidget
{
public:
    static constexpr int kPad = 5;
    static constexpr int kMeterHeight = 12;

    CellularCarrierChip(QWidget *parent, int width, bool level) :
        QWidget(parent),
        m_level(level)
    {
        const QFontMetrics fm = fontMetrics();
        setFixedSize(width, 2 + fm.height() + 2 + kMeterHeight + (level ? 5 : 2) + 2);
    }

    // the width for these carriers: the meter's, or the widest number and the widest type (the
    // mark of an abnormal value goes in the gap between them)
    static int widthFor(const QFont& font, const std::vector<CellularChipView>& views)
    {
        QFont bold = font;
        bold.setBold(true);
        int number = 0, type = 0;
        for (const CellularChipView& v : views)
        {
            number = std::max(number, QFontMetrics(bold).horizontalAdvance(QString::number(v.id % 10000)));
            type = std::max(type, QFontMetrics(font).horizontalAdvance(v.type));
        }
        const int text = number + 6 + 4 + QFontMetrics(font).ascent() + 2 + type;
        return std::max(CellularSpeechPaint::detail::levelWidth(), text) + 2 * kPad;
    }

    void setView(const CellularChipView& view)
    {
        m_view = view;
        setToolTip(view.tooltip);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        using State = CellularChipView::State;
        QPainter p(this);
        const QPalette& pal = palette();
        const QFontMetrics fm = fontMetrics();
        const bool idle = m_view.state == State::Idle;

        p.setPen(pal.color(QPalette::Mid).lighter(130));
        p.drawRect(rect().adjusted(0, 0, -1, -1));

        // the number on the colour of its state (the stock red and green of SDRangel's indicators)
        QFont bold = font();
        bold.setBold(true);
        const QString number = QString::number(m_view.id % 10000);
        const QRect badge(kPad - 3, 2, QFontMetrics(bold).horizontalAdvance(number) + 6, fm.height());
        if (m_view.state == State::Transmitted) {
            p.fillRect(badge, QColor(Qt::red));
        } else if (m_view.state == State::Call) {
            p.fillRect(badge, QColor(Qt::green).darker(160));
        }
        p.setFont(bold);
        p.setPen(idle ? pal.color(QPalette::Disabled, QPalette::WindowText) : pal.color(QPalette::WindowText));
        p.drawText(badge, Qt::AlignCenter, number);
        const QRect rest(badge.right() + 4, 2, width() - badge.right() - 4 - kPad, fm.height());
        if (m_view.warn)
        {
            // an amber warning triangle (the tooltip says what)
            const int h = fm.ascent() - 1;
            const QPointF base(rest.left() + 1, rest.top() + (fm.height() + h) / 2.0);
            QPolygonF triangle;
            triangle << base << QPointF(base.x() + h, base.y()) << QPointF(base.x() + h / 2.0, base.y() - h);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0xf0, 0xa0, 0x20));
            p.drawPolygon(triangle);
            p.setRenderHint(QPainter::Antialiasing, false);
        }
        p.setFont(font());
        p.setPen(idle ? pal.color(QPalette::Disabled, QPalette::WindowText) : pal.color(QPalette::WindowText));
        p.drawText(rest, Qt::AlignRight | Qt::AlignVCenter, m_view.type);

        // the level of the call's speech: the last 2 s during the call, the whole call dimmed after it
        const QRect meter(kPad, 2 + fm.height() + 2, CellularSpeechPaint::detail::levelWidth(), kMeterHeight);
        if (m_view.hasSpeech)
        {
            p.setOpacity(m_view.speech.live ? 1.0 : 0.35);
            CellularSpeechPaint::detail::paintLevel(p, meter, m_view.speech.live ? m_view.speech.recent : m_view.speech.call);
            p.setOpacity(1.0);
        }
        // no call on it: what it does, in the place of the meter (small, cut to the chip)
        if (!(m_view.hasSpeech && m_view.speech.live) && !m_view.stateText.isEmpty())
        {
            QFont small = font();
            small.setPointSizeF(std::max(6.0, small.pointSizeF() - 1.5));
            p.setFont(small);
            p.setPen(idle ? pal.color(QPalette::Disabled, QPalette::WindowText) : pal.color(QPalette::WindowText));
            const QRect line(kPad, meter.top() - 1, width() - 2 * kPad, meter.height() + 2);
            p.drawText(line, Qt::AlignLeft | Qt::AlignVCenter,
                QFontMetrics(small).elidedText(m_view.stateText, Qt::ElideRight, line.width()));
            p.setFont(font());
        }
        // the receiver's level, -100..0 dB of full scale
        if (m_level)
        {
            const QRect bar(kPad, meter.bottom() + 3, meter.width(), 2);
            p.fillRect(bar, QColor(0x3a, 0x40, 0x48));
            if (m_view.hasLevel)
            {
                const double f = std::max(0.0, std::min(1.0, (m_view.levelDb + 100.0) / 100.0));
                p.fillRect(QRect(bar.left(), bar.top(), static_cast<int>(f * bar.width()), bar.height()), QColor(0x6a, 0x8f, 0xb8));
            }
        }
    }

private:
    bool m_level;
    CellularChipView m_view;
};

class CellularCarrierChips : public QWidget
{
public:
    // level: the chips show the receiver's level
    CellularCarrierChips(QWidget *parent, bool level) :
        QWidget(parent),
        m_level(level)
    {
        m_layout = new QVBoxLayout(this);
        m_layout->setContentsMargins(0, 0, 0, 0);
        m_layout->setSpacing(3);
    }

    // the chips of these carriers, in the order of their ids (by network, then channel: they do not
    // move as carriers are keyed); true when they were laid out anew (another set of carriers or
    // networks): the window fits its height then
    bool setViews(std::vector<CellularChipView> views)
    {
        std::sort(views.begin(), views.end(), [](const CellularChipView& a, const CellularChipView& b) { return a.id < b.id; });
        std::vector<int> ids;
        std::vector<QString> types;
        for (const CellularChipView& v : views)
        {
            ids.push_back(v.id);
            types.push_back(v.network + "\n" + v.type);
        }
        const bool rebuild = ids != m_ids || types != m_types;
        if (rebuild) {
            build(views);
        }
        for (size_t i = 0; i < m_chips.size() && i < views.size(); i++) {
            m_chips[i]->setView(views[i]);
        }
        m_ids = ids;
        m_types = types;
        return rebuild;
    }

    // after a change of width: the rows of the chips need their height again
    void invalidateHeights()
    {
        for (QWidget *w : m_flows) {
            w->updateGeometry();
        }
        updateGeometry();
    }

private:
    void build(const std::vector<CellularChipView>& views)
    {
        for (QWidget *w : m_parts) {
            delete w;
        }
        m_parts.clear();
        m_flows.clear();
        m_chips.clear();

        std::vector<int> networks;          // in the order they come
        for (const CellularChipView& v : views)
        {
            if (std::find(networks.begin(), networks.end(), v.id / 10000) == networks.end()) {
                networks.push_back(v.id / 10000);
            }
        }
        const int width = CellularCarrierChip::widthFor(font(), views);
        for (int network : networks)
        {
            if (networks.size() > 1)
            {
                QString name;
                for (const CellularChipView& v : views)
                {
                    if (v.id / 10000 == network) {
                        name = v.network;
                    }
                }
                // grey as an inactive label; the window may be narrower than the name
                QLabel *header = new QLabel(name, this);
                header->setEnabled(false);
                header->setToolTip(name);
                header->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
                m_layout->addWidget(header);
                m_parts.push_back(header);
            }
            QWidget *flow = new QWidget(this);
            FlowLayout *flowLayout = new FlowLayout(flow, 0, 3, 3);
            for (const CellularChipView& v : views)
            {
                if (v.id / 10000 != network) {
                    continue;
                }
                CellularCarrierChip *chip = new CellularCarrierChip(flow, width, m_level);
                flowLayout->addWidget(chip);
                m_chips.push_back(chip);
            }
            m_layout->addWidget(flow);
            m_parts.push_back(flow);
            m_flows.push_back(flow);
        }
        // the views are by id, so by network: the chips are in their order
        for (QWidget *w : m_parts) {
            w->show();
        }
    }

    bool m_level;
    QVBoxLayout *m_layout;
    std::vector<QWidget*> m_parts;
    std::vector<QWidget*> m_flows;
    std::vector<CellularCarrierChip*> m_chips;  // by the index of the views
    std::vector<int> m_ids;
    std::vector<QString> m_types;
};

// the numbers of a call's speech in one direction, for a tooltip
inline QString cellularSpeechText(const modemcellular::WireSpeech::Carrier& speech, const QString& direction)
{
    const modemcellular::SpeechStats& s = speech.live ? speech.recent : speech.call;

    if (s.empty()) {
        return QString("%1: no signal%2").arg(direction).arg(speech.live ? "" : " (the last call)");
    }
    return QString("%1%2: %3 dB rms, 99 % below %4 dB, %5 at the limit")
        .arg(direction)
        .arg(speech.live ? " (2 s)" : " (the last call)")
        .arg(s.levelDb(), 0, 'f', 1)
        .arg(s.p99Db(), 0, 'f', 1)
        .arg(CellularSpeechPaint::detail::limitText(s));
}

#endif // MODEMCELLULAR_CARRIERCHIPS_H_
