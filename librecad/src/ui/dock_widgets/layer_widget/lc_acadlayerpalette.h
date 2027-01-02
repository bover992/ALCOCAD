/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
** Gestore proprieta' layer come in AutoCAD: filtri a sinistra, tabella a
** destra, comandi in alto, conteggio in basso.
**
****************************************************************************/
#ifndef LC_ACADLAYERPALETTE_H
#define LC_ACADLAYERPALETTE_H

#include <functional>

#include <QStringList>
#include <QWidget>

#include "rs_layerlistlistener.h"

class QCheckBox;
class QLabel;
class QLineEdit;
class QModelIndex;
class QSplitter;
class QTableView;
class QTreeWidget;
class RS_Graphic;
class RS_GraphicView;
class RS_Layer;
class RS_LayerList;
class LC_AcadLayerModel;
class LC_AcadLayerFilter;

class LC_AcadLayerPalette : public QWidget, public RS_LayerListListener {
    Q_OBJECT
public:
    explicit LC_AcadLayerPalette(QWidget* parent);
    ~LC_AcadLayerPalette() override;
    void setGraphicView(RS_GraphicView* view);

    void layerActivated(RS_Layer*) override { scheduleReload(); }
    void activeLayerReplaced(RS_Layer*) override { scheduleReload(); }
    void layerAdded(RS_Layer*) override { scheduleReload(); }
    void layerRemoved(RS_Layer*) override { reload(); }
    void layerEdited(RS_Layer*) override { scheduleReload(); }
    void layerToggled(RS_Layer*) override { scheduleReload(); }
    void layerToggledLock(RS_Layer*) override { scheduleReload(); }
    void layerToggledPrint(RS_Layer*) override { scheduleReload(); }
    void layerToggledConstruction(RS_Layer*) override {}
    void layerListCleared() override { clearModel(); }
    void layerListDestroyed() override;

signals:
    void editFinished();

private:
    RS_GraphicView* m_view{nullptr};
    RS_Graphic* m_graphic{nullptr};
    RS_LayerList* m_layers{nullptr};
    LC_AcadLayerModel* m_model{nullptr};
    LC_AcadLayerFilter* m_filter{nullptr};
    QTableView* m_table{nullptr};
    QTreeWidget* m_tree{nullptr};
    QSplitter* m_splitter{nullptr};
    QWidget* m_side{nullptr};
    QLabel* m_current{nullptr};
    QLabel* m_count{nullptr};
    QLineEdit* m_search{nullptr};
    QCheckBox* m_invert{nullptr};
    bool m_pending{false};

    class QTreeWidgetItem* m_xrefFilters{nullptr};
    QStringList m_xrefs;
    QString m_viewportState;
    const class LC_ViewportEntity* viewport() const;  ///< finestra di layout attiva o selezionata
    void changeViewport(const std::function<void(class LC_ViewportEntity*)>& change);
    void watchViewport();
    void updateXrefFilters();
    void showFilterMenu(const QPoint& pos);
    void scheduleReload();
    void reload();
    void clearModel();
    void updateCount();
    void updateUsed();
    void onClicked(const QModelIndex& index);
    void onDoubleClicked(const QModelIndex& index);
    void showMenu(const QPoint& pos);
    void showSide(bool on);
    void newLayer();
    void removeLayers();
    void makeCurrent(RS_Layer* layer);
    void rename(RS_Layer* layer, const QString& name);
    QList<RS_Layer*> targets(RS_Layer* clicked) const;
    void changed();
    void message(const QString& text) const;
    friend class LC_AcadLayerModel;
};

#endif // LC_ACADLAYERPALETTE_H
