/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
** Tabelle stili di stampa dipendenti dal colore (.ctb).
**
****************************************************************************/
#ifndef LC_PLOTSTYLE_H
#define LC_PLOTSTYLE_H

#include <array>
#include <memory>

#include <QByteArray>
#include <QColor>
#include <QStringList>

class LC_PlotStyle {
public:
    struct Pen {
        bool ownColor = false;   ///< falso = colore dell'oggetto
        QColor color;
        bool gray = false;
        int screen = 100;        ///< retinatura, percento
        double width = 0.0;      ///< millimetri, 0 = spessore dell'oggetto
    };
    /** colore ACI 1..255 */
    const Pen& pen(int aci) const { return m_pens[aci >= 1 && aci <= 255 ? aci : 7]; }
    /** Colore finale sulla carta. */
    static QColor plotted(const Pen& pen, const QColor& object);

    /** Nomi disponibili: monochrome, grayscale e i .ctb trovati nelle cartelle di AutoCAD. */
    /** Cerca altre tabelle in @p folder (es. la cartella PlotCfgs di un eTransmit). */
    static void addFolder(const QString& folder);
    static QStringList names();
    static std::shared_ptr<const LC_PlotStyle> load(const QString& name);
    static std::shared_ptr<const LC_PlotStyle> parse(const QByteArray& file);

private:
    std::array<Pen, 256> m_pens{};
};

#endif // LC_PLOTSTYLE_H
