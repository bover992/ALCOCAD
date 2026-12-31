/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
** Tavolozza Proprieta' con le categorie e le voci di AutoCAD.
**
****************************************************************************/
#ifndef LC_ACADPROPERTIESPALETTE_H
#define LC_ACADPROPERTIESPALETTE_H

#include <functional>

#include <QIcon>
#include <QPointer>
#include <QSet>
#include <QWidget>

#include "rs.h"

class LC_ActionGroupManager;
class LC_GraphicViewport;
class QComboBox;
class QTreeWidget;
class QTreeWidgetItem;
class RS_Document;
class RS_Entity;
class RS_GraphicView;
class RS_Pen;

class LC_AcadPropertiesPalette : public QWidget {
    Q_OBJECT
public:
    struct Prop {
        QString category;
        QString label;
        std::function<QString(const RS_Entity*)> get;
        /** Applica il testo alla copia dell'oggetto; falso se il valore non va bene. Vuota = sola lettura. */
        std::function<bool(RS_Entity*, const QString&)> set{};
        /** Valori possibili: la cella diventa un menu a tendina. */
        std::function<QStringList()> choices{};
        std::function<QIcon(const QString&)> icon{};
    };

    LC_AcadPropertiesPalette(LC_ActionGroupManager* actions, QWidget* parent);
    void setGraphicView(RS_GraphicView* view, RS_Document* document);
    /** Il disegno e' cambiato o la selezione e' un'altra. */
    void refresh();
    void forgetDocument();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    friend class LC_AcadPropertyDelegate;
    QPointer<RS_GraphicView> m_view;
    RS_Document* m_document{nullptr};
    QComboBox* m_types{nullptr};
    QTreeWidget* m_tree{nullptr};
    QList<Prop> m_props;
    QSet<QString> m_collapsed;
    int m_vertex{0};
    bool m_pending{false};
    bool m_filling{false};

    void rebuild();
    void fillTypes(const QList<RS_Entity*>& all);
    void fillTree(const QList<RS_Entity*>& entities);
    QList<RS_Entity*> selected() const;
    void commit(int prop, const QString& text);
    void addGeneral();
    void addFor(RS2::EntityType type);
    void addNoSelection();
    QStringList layerNames() const;
    static QString typeName(RS2::EntityType type);
};

#endif // LC_ACADPROPERTIESPALETTE_H
