/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
** Menu a tendina dei layer della barra multifunzione, come in AutoCAD:
** mostra il layer corrente e lo cambia con un clic.
**
****************************************************************************/
#ifndef LC_ACADLAYERCOMBO_H
#define LC_ACADLAYERCOMBO_H

#include <QComboBox>

#include "lc_graphicviewaware.h"
#include "rs_layerlistlistener.h"

class RS_LayerList;

class LC_AcadLayerCombo : public QComboBox, public RS_LayerListListener, public LC_GraphicViewAware {
    Q_OBJECT
public:
    explicit LC_AcadLayerCombo(QWidget* parent = nullptr);
    ~LC_AcadLayerCombo() override;

    void setGraphicView(RS_GraphicView* gview) override;

    void layerListModified(bool) override { reload(); }
    void layerListDestroyed() override;

private:
    void reload();
    void onActivated(int index);

    RS_LayerList* m_layers = nullptr;
    RS_GraphicView* m_graphicView = nullptr;
    bool m_reloading = false;
};

#endif
