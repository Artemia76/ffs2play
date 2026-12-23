/****************************************************************************
**
** Copyright (C) 2017 FSFranceSimulateur team.
** Contact: https://github.com/ffs2/ffs2play
**
** FFS2Play is free software; you can redistribute it and/or modify
** it under the terms of the GNU General Public License as published by
** the Free Software Foundation; either version 3 of the License, or
** (at your option) any later version.
**
** FFS2Play is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
** The license is as published by the Free Software
** Foundation and appearing in the file LICENSE.GPL3
** included in the packaging of this software. Please review the following
** information to ensure the GNU General Public License requirements will
** be met: https://www.gnu.org/licenses/gpl-3.0.html.
****************************************************************************/

/****************************************************************************
** callsignoverlay.cpp is part of FF2Play project
**
** Callsigns of the pilots drawn over MSFS 2024
****************************************************************************/

#include "gui/callsignoverlay.h"

#include <QFontMetrics>
#include <QPainter>

#include <windows.h>

namespace
{
constexpr double FEET = 0.3048;
constexpr double NAUTICAL_MILE = 1852.0;
/// Height of the callsign above the reference point of the aircraft, metres
constexpr double LABEL_HEIGHT = 10.0;
}

///
/// \brief CallSignLabel::CallSignLabel
///
CallSignLabel::CallSignLabel()
    : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowTransparentForInput |
                       Qt::WindowDoesNotAcceptFocus | Qt::NoDropShadowWindowHint)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_QuitOnClose, false);
    QFont Font("Segoe UI", 11);
    Font.setBold(true);
    setFont(Font);
}

///
/// \brief CallSignLabel::setText
/// \param pText
///
void CallSignLabel::setText(const QString& pText)
{
    if (pText == m_text) return;
    m_text = pText;
    resize(QFontMetrics(font()).size(Qt::TextSingleLine, m_text) + QSize(12, 4));
    update();
}

///
/// \brief CallSignLabel::paintEvent
///
void CallSignLabel::paintEvent(QPaintEvent*)
{
    QPainter Painter(this);
    Painter.setRenderHint(QPainter::Antialiasing);
    Painter.setPen(Qt::NoPen);
    Painter.setBrush(QColor(20, 20, 20, 170));
    Painter.drawRoundedRect(rect(), 4, 4);
    Painter.setPen(QColor(255, 224, 0));
    Painter.drawText(rect(), Qt::AlignCenter, m_text);
}

///
/// \brief CallSignOverlay::CallSignOverlay
/// \param parent
///
CallSignOverlay::CallSignOverlay(QObject* parent)
    : QObject(parent)
{
    m_hideTimer.setSingleShot(true);
    m_hideTimer.setInterval(500);
    connect(&m_hideTimer, &QTimer::timeout, this, &CallSignOverlay::hideAll);
    connect(&m_simManager, &simbasemanager::fireSimAICreated, this, &CallSignOverlay::onAICreated);
    connect(&m_simManager, &simbasemanager::fireSimAIUpdated, this, &CallSignOverlay::onAIUpdated);
    connect(&m_simManager, &simbasemanager::fireSimAIRemoved, this, &CallSignOverlay::onAIRemoved);
    connect(&m_simManager, &simbasemanager::closed, this, &CallSignOverlay::onClosed);
    connect(&m_simManager, &simbasemanager::fireSimCamera, this, &CallSignOverlay::onCamera);
    connect(&m_simManager, &simbasemanager::fireCallSignOverlayChanged, this, &CallSignOverlay::onSettings);
    onSettings();
}

///
/// \brief CallSignOverlay::~CallSignOverlay
///
CallSignOverlay::~CallSignOverlay() = default;

///
/// \brief CallSignOverlay::onSettings
///
void CallSignOverlay::onSettings()
{
    m_enabled = m_simManager.getCallSignOverlay();
    m_range = m_simManager.getCallSignOverlayRange() * NAUTICAL_MILE;
    updateTracking();
    if (!m_enabled) hideAll();
}

///
/// \brief CallSignOverlay::updateTracking
/// The camera is only read when there is something to show
///
void CallSignOverlay::updateTracking()
{
    m_simManager.setCameraTracking(m_enabled && !m_aircraft.empty());
}

///
/// \brief CallSignOverlay::hideAll
///
void CallSignOverlay::hideAll()
{
    for (auto& Item : m_aircraft)
    {
        if (Item.second.Label) Item.second.Label->hide();
    }
}

///
/// \brief CallSignOverlay::onAICreated
/// Kept even if the display is disabled : it may be enabled later
/// \param pTail callsign of the pilot
/// \param pObjectID
///
void CallSignOverlay::onAICreated(QString pTail, uint pObjectID)
{
    // MSFS 2024 only : no aircraft is kept with the other simulators, nothing else runs
    if (!m_simManager.hasCameraView()) return;
    Aircraft Item;
    Item.CallSign = pTail;
    m_aircraft.insert_or_assign(pObjectID, std::move(Item));
    updateTracking();
}

///
/// \brief CallSignOverlay::onAIUpdated
/// \param pState position read in the simulator
/// \param pObjectID
///
void CallSignOverlay::onAIUpdated(CAircraftState pState, uint pObjectID)
{
    const auto Item = m_aircraft.find(pObjectID);
    if (Item == m_aircraft.end()) return;
    Item->second.Latitude = pState.Latitude;
    Item->second.Longitude = pState.Longitude;
    Item->second.Altitude = pState.Altitude * FEET;
    Item->second.Placed = true;
}

///
/// \brief CallSignOverlay::onAIRemoved
/// \param pObjectID
///
void CallSignOverlay::onAIRemoved(uint pObjectID)
{
    if (m_aircraft.erase(pObjectID) > 0) updateTracking();
}

///
/// \brief CallSignOverlay::onClosed
///
void CallSignOverlay::onClosed()
{
    m_hideTimer.stop();
    m_aircraft.clear();
    updateTracking();
}

///
/// \brief CallSignOverlay::onCamera
/// \param pCamera
///
void CallSignOverlay::onCamera(CameraView pCamera)
{
    if (!m_enabled) return;
    // Nothing over the other programs
    const HWND Game = FindWindowW(L"AceApp", nullptr);
    RECT Client{};
    POINT Corner{0, 0};
    if ((!pCamera.InFlight) || (Game == nullptr) || (GetForegroundWindow() != Game) ||
        (!GetClientRect(Game, &Client)) || (!ClientToScreen(Game, &Corner)))
    {
        hideAll();
        return;
    }
    m_hideTimer.start();
    const QSizeF View(Client.right, Client.bottom);
    for (auto& [ObjectID, Item] : m_aircraft)
    {
        std::optional<CameraSight> Sight;
        if (Item.Placed) Sight = cameraSight(pCamera, Item.Latitude, Item.Longitude, Item.Altitude + LABEL_HEIGHT, View);
        if ((!Sight) || (Sight->Distance > m_range))
        {
            if (Item.Label) Item.Label->hide();
            continue;
        }
        if (!Item.Label) Item.Label = std::make_unique<CallSignLabel>();
        Item.Label->setText(QString("%1  %2 NM").arg(Item.CallSign).arg(Sight->Distance / NAUTICAL_MILE, 0, 'f', 1));
        // Pixels of the screen : Qt coordinates depend on the scale of each screen
        const HWND Window = reinterpret_cast<HWND>(Item.Label->winId());
        RECT Frame{};
        GetWindowRect(Window, &Frame);
        SetWindowPos(Window, nullptr,
                     Corner.x + qRound(Sight->Position.x()) - (Frame.right - Frame.left) / 2,
                     Corner.y + qRound(Sight->Position.y()) - (Frame.bottom - Frame.top),
                     0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        if (!Item.Label->isVisible()) Item.Label->show();
    }
}
