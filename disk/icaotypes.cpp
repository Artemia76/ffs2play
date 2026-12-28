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
** icaotypes.cpp is part of FF2Play project
**
** Category and engines of an ICAO aircraft type (list Doc 8643)
****************************************************************************/

#include "icaotypes.h"

#include <QFile>
#include <QHash>
#include <QTextStream>

///
/// \brief parseIcaoClass
/// \param pIcao type, for the few ones without any class
/// \param pClass class of the type : aircraft, number of engines (C : two engines on one propeller), engine. Ex : L2J, H1T
/// \return
///
IcaoType parseIcaoClass(const QString& pIcao, const QString& pClass)
{
    IcaoType Type;
    if (pIcao == "GLID")
    {
        Type.Category = "glider";
        Type.EngineType = 2;
        return Type;
    }
    if (pClass.length() != 3) return Type;
    switch (pClass.at(0).toLatin1())
    {
        case 'L': Type.Category = "airplane"; break;
        case 'A':                                       // amphibian
        case 'S': Type.Category = "seaplane"; break;
        case 'H':
        case 'G': Type.Category = "helicopter"; break;  // gyrocopter
        case 'T': Type.Category = "vtol"; break;        // tiltrotor
        default: break;
    }
    Type.NbEngine = (pClass.at(1) == 'C') ? 2 : pClass.at(1).digitValue();
    if (Type.NbEngine < 0) Type.NbEngine = 0;
    switch (pClass.at(2).toLatin1())
    {
        case 'P': Type.EngineType = 0; break;
        case 'J': Type.EngineType = 1; break;
        case 'T': Type.EngineType = (Type.Category == "helicopter") ? 3 : 5; break;
        case 'E': Type.EngineType = 6; break;
        default: break;
    }
    return Type;
}

///
/// \brief findIcaoType
/// \param pIcao ICAO type of an aircraft (ex : AS50)
/// \return its values, from the list delivered with XPMP2 : manufacturer, model, type, class, wake
///
IcaoType findIcaoType(const QString& pIcao)
{
    static const QHash<QString, IcaoType> Types = []()
    {
        QHash<QString, IcaoType> List;
        QFile File(":/data/Doc8643.txt");
        if (!File.open(QIODevice::ReadOnly)) return List;
        QTextStream Stream(&File);
        while (!Stream.atEnd())
        {
            const QStringList Fields = Stream.readLine().split('\t');
            if ((Fields.size() < 4) || List.contains(Fields[2])) continue;
            List.insert(Fields[2], parseIcaoClass(Fields[2], Fields[3].trimmed()));
        }
        return List;
    }();
    return Types.value(pIcao.trimmed().toUpper());
}
