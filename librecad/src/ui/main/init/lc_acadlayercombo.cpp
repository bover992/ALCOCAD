/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#include "lc_acadlayercombo.h"

#include <QPainter>
#include <QPixmap>

#include "rs_document.h"
#include "rs_graphic.h"
#include "rs_graphicview.h"
#include "rs_layer.h"
#include "rs_layerlist.h"

namespace {
QIcon layerIcon(const RS_Layer* layer) {
    QPixmap pix(14, 14);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setPen(QColor(0x20, 0x20, 0x20));
    const QColor c = layer->getPen().getColor().toQColor();
    p.setBrush(c == QColor(Qt::black) ? QColor(Qt::white) : c);  // il colore 7
    p.drawRect(1, 1, 11, 11);
    return QIcon(pix);
}
}

LC_AcadLayerCombo::LC_AcadLayerCombo(QWidget* parent)
    : QComboBox(parent) {
    setObjectName("AcadLayerCombo");
    setMinimumWidth(190);
    setMaxVisibleItems(25);
    setToolTip(tr("Layer corrente"));
    connect(this, QOverload<int>::of(&QComboBox::activated), this, &LC_AcadLayerCombo::onActivated);
}

LC_AcadLayerCombo::~LC_AcadLayerCombo() {
    if (m_layers != nullptr) {
        m_layers->removeListener(this);
    }
}

void LC_AcadLayerCombo::setGraphicView(RS_GraphicView* gview) {
    m_graphicView = gview;
    RS_LayerList* layers = nullptr;
    if (gview != nullptr && gview->getDocument() != nullptr) {
        layers = gview->getDocument()->getLayerList();
    }
    if (layers == m_layers) {
        reload();
        return;
    }
    if (m_layers != nullptr) {
        m_layers->removeListener(this);
    }
    m_layers = layers;
    if (m_layers != nullptr) {
        m_layers->addListener(this);
    }
    reload();
}

void LC_AcadLayerCombo::layerListDestroyed() {
    m_layers = nullptr;
    reload();
}

void LC_AcadLayerCombo::reload() {
    m_reloading = true;
    clear();
    setEnabled(m_layers != nullptr);
    if (m_layers != nullptr) {
        const RS_Layer* active = m_layers->getActive();
        int activeIndex = -1;
        for (unsigned i = 0; i < m_layers->count(); ++i) {
            RS_Layer* layer = m_layers->at(i);
            if (layer == nullptr || layer->getName() == QLatin1String("ByBlock")) {
                continue;
            }
            addItem(layerIcon(layer), layer->getName());
            if (layer == active) {
                activeIndex = count() - 1;
            }
        }
        setCurrentIndex(activeIndex);
    }
    m_reloading = false;
}

void LC_AcadLayerCombo::onActivated(const int index) {
    if (m_reloading || m_layers == nullptr || index < 0) {
        return;
    }
    if (m_graphicView != nullptr && m_graphicView->getGraphic() != nullptr) {
        if (RS_Layer* layer = m_layers->find(itemText(index)); layer != nullptr) {
            m_graphicView->getGraphic()->activateLayer(layer, true);
        }
    }
}
