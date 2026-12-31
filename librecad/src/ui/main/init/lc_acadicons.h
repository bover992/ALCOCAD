/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
** Icone originali di ALCOCAD: tratto chiaro con elementi azzurri, per
** interfaccia scura. Disegnate su una griglia 32x32.
**
****************************************************************************/
#ifndef LC_ACADICONS_H
#define LC_ACADICONS_H

#include <QIcon>
#include <QString>
#include <QStringList>

namespace lc_acad {
/** Icona del comando dato (nome dell'azione); vuota se non ne esiste una. */
QIcon icon(const QString& actionName);
/** Nomi per cui esiste un'icona. */
QStringList iconNames();
}

#endif // LC_ACADICONS_H
