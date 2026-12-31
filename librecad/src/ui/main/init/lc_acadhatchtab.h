/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
** Scheda contestuale "Creazione tratteggio" della barra multifunzione.
**
****************************************************************************/
#ifndef LC_ACADHATCHTAB_H
#define LC_ACADHATCHTAB_H

#include <QObject>

#include "lc_patlibrary.h"
#include "rs_color.h"

class LC_AcadRibbon;
class QAbstractButton;
class QComboBox;
class QDoubleSpinBox;
class QListWidget;

class LC_AcadHatchTab : public QObject {
    Q_OBJECT
public:
    struct Settings {
        QString pattern{QStringLiteral("ANSI31")};
        double angle = 0.0;  // gradi
        double scale = 1.0;
        bool ownColor = false;
        RS_Color color;
        LC_HatchFamilies families;  // da "Corrispondenza proprieta'"
    };
    explicit LC_AcadHatchTab(LC_AcadRibbon* ribbon);
    ~LC_AcadHatchTab() override;
    Settings settings() const { return m_settings; }
    void setSettings(const Settings& settings);
    /** 0 punto interno, 1 selezione oggetti, 2 corrispondenza proprieta'. */
    void setMode(int mode);
    void close();

    static QIcon patternIcon(const QString& name);
    static QStringList patternNames();

signals:
    void settingsChanged();
    void pickPoint();
    void selectObjects();
    void matchHatch();
    void undoRequested();
    void closeRequested();

private:
    LC_AcadRibbon* m_ribbon;
    int m_page = -1;
    Settings m_settings;
    QAbstractButton* m_modes[3]{};
    QListWidget* m_patterns = nullptr;
    QComboBox* m_type = nullptr;
    QComboBox* m_color = nullptr;
    QDoubleSpinBox* m_angle = nullptr;
    QDoubleSpinBox* m_scale = nullptr;
    void show();
    void save() const;
    void loadIcons(int from);
};

#endif // LC_ACADHATCHTAB_H
