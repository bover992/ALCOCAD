/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#include "lc_acadpropertiespalette.h"

#include <cmath>
#include <map>
#include <memory>

#include <QAction>
#include <QComboBox>
#include <QEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QMap>
#include <QPainter>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "lc_acadhatchtab.h"
#include "lc_acadicons.h"
#include "lc_acadpickers.h"
#include "lc_actiongroupmanager.h"
#include "lc_dimstyle.h"
#include "lc_dimstyleslist.h"
#include "lc_graphicviewport.h"
#include "lc_linetypelist.h"
#include "lc_textstylelist.h"
#include "lc_viewportentity.h"
#include "qc_applicationwindow.h"
#include "qg_linetypebox.h"
#include "qg_pentoolbar.h"
#include "rs_arc.h"
#include "rs_circle.h"
#include "rs_dialogfactory.h"
#include "rs_dialogfactoryinterface.h"
#include "rs_dimension.h"
#include "rs_document.h"
#include "rs_ellipse.h"
#include "rs_graphic.h"
#include "rs_graphicview.h"
#include "rs_hatch.h"
#include "rs_insert.h"
#include "rs_layer.h"
#include "rs_layerlist.h"
#include "rs_line.h"
#include "rs_math.h"
#include "rs_mtext.h"
#include "rs_patternlist.h"
#include "rs_pen.h"
#include "rs_point.h"
#include "rs_polyline.h"
#include "rs_settings.h"
#include "rs_text.h"
#include "rs_units.h"

namespace {
constexpr int PropRole = Qt::UserRole;
const QString VARIOUS = QStringLiteral("*VARIE*");

/** Quattro decimali senza zeri in coda, come AutoCAD con LUPREC 4. */
QString num(const double v) {
    QString s = QString::number(std::abs(v) < 5e-5 ? 0.0 : v, 'f', 4);
    while (s.endsWith('0')) s.chop(1);
    if (s.endsWith('.')) s.chop(1);
    return s;
}
QString deg(const double rad) {
    double d = RS_Math::rad2deg(RS_Math::correctAngle(rad));
    if (d > 360.0 - 5e-5) d = 0.0;
    return num(d);
}
bool parse(const QString& text, double& v) {
    bool ok = false;
    v = text.trimmed().toDouble(&ok);
    if (!ok) v = RS_Math::eval(text.trimmed(), &ok);
    return ok && std::isfinite(v);
}
QString yesNo(const bool on) { return on ? LC_AcadPropertiesPalette::tr("Sì") : LC_AcadPropertiesPalette::tr("No"); }

/** Tipi di linea del disegno: testo mostrato, penna e campione. */
struct LineTypes {
    QStringList names;
    std::map<QString, RS_Pen> pens;
    std::map<QString, QIcon> icons;

    static QString shown(const RS_Pen& pen) {
        if (pen.getLineType() == RS2::LineByLayer) return LC_AcadPropertiesPalette::tr("DaLayer");
        if (pen.getLineType() == RS2::LineByBlock) return LC_AcadPropertiesPalette::tr("DaBlocco");
        return pen.getLineTypeName();
    }
    explicit LineTypes(const LC_LineTypeList* list) {
        QG_LineTypeBox box(true, false);
        box.init(list, true, false);
        const QSignalBlocker quiet(&box);
        for (int i = 0; i < box.count(); ++i) {
            if (box.itemText(i).isEmpty()) continue;
            box.setCurrentIndex(i);
            RS_Pen pen;
            box.blockSignals(false);
            box.setCurrentIndex(i);
            box.applyLineTypeTo(pen);
            const QString name = shown(pen);
            if (name.isEmpty() || names.contains(name)) continue;
            names << name;
            pens[name] = pen;
            icons[name] = box.itemIcon(i);
        }
        QPixmap line(46, 14);
        line.fill(Qt::transparent);
        QPainter painter(&line);
        painter.setPen(QColor(0xec, 0xee, 0xf1));
        painter.drawLine(0, 7, 46, 7);
        painter.end();
        icons["DaLayer"] = icons["DaBlocco"] = QIcon(line);
    }
};

QIcon colorIcon(const QString& name) {
    RS_Color c;
    QPixmap pm(12, 12);
    if (!lc_acad::parseColor(name, c) || c.isByLayer() || c.isByBlock()) {
        pm.fill(QColor(0x8a, 0x92, 0x9e));
    } else {
        pm.fill(name == "bianco" ? QColor(Qt::white) : c.toQColor());
    }
    QPainter p(&pm);
    p.setPen(QColor(0x20, 0x20, 0x20));
    p.drawRect(0, 0, 11, 11);
    return pm;
}
const QString PICK_COLOR = QStringLiteral("Seleziona colore...");
QStringList colorChoices() {
    return {"DaLayer", "DaBlocco", "rosso", "giallo", "verde", "ciano", "blu", "magenta", "bianco", PICK_COLOR};
}
QStringList widthChoices() {
    QStringList l{"DaLayer", "DaBlocco"};
    for (const RS2::LineWidth w : lc_acad::lineWidths()) l << lc_acad::lineWidthName(w);
    return l;
}
bool widthOf(const QString& name, RS2::LineWidth& w) {
    QList<RS2::LineWidth> all{RS2::WidthByLayer, RS2::WidthByBlock};
    all << lc_acad::lineWidths();
    for (const RS2::LineWidth x : all) {
        if (lc_acad::lineWidthName(x) == name) { w = x; return true; }
    }
    return false;
}

const QStringList MTEXT_ALIGN{"Alto sinistra", "Alto centro", "Alto destra", "Medio sinistra", "Medio centro",
                              "Medio destra", "Basso sinistra", "Basso centro", "Basso destra"};
}

/** Griglia di AutoCAD: fasce di categoria con freccia a destra, righe sottili, editor in cella. */
class LC_AcadPropertyDelegate : public QStyledItemDelegate {
public:
    explicit LC_AcadPropertyDelegate(LC_AcadPropertiesPalette* palette) : QStyledItemDelegate(palette), m_palette(palette) {}

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const override {
        return {60, index.parent().isValid() ? 20 : 21};
    }

    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const QRect r = option.rect;
        const QColor line(0x2b, 0x32, 0x3d);
        p->save();
        if (!index.parent().isValid()) {
            p->fillRect(r, QColor(0x2b, 0x32, 0x3d));
            QFont f = option.font;
            f.setBold(true);
            p->setFont(f);
            p->setPen(QColor(0xf2, 0xf4, 0xf7));
            p->drawText(r.adjusted(8, 0, -20, 0), Qt::AlignVCenter | Qt::AlignLeft, index.data().toString());
            const QPointF c(r.right() - 11, r.center().y() + 0.5);
            p->setRenderHint(QPainter::Antialiasing, true);
            p->setPen(Qt::NoPen);
            p->setBrush(QColor(0xf2, 0xf4, 0xf7));
            const bool open = m_palette->m_tree->isExpanded(index);
            p->drawPolygon(open ? QPolygonF({{c.x() - 4, c.y() - 2}, {c.x() + 4, c.y() - 2}, {c.x(), c.y() + 2.5}})
                                : QPolygonF({{c.x() + 2, c.y() - 4}, {c.x() + 2, c.y() + 4}, {c.x() - 2.5, c.y()}}));
        } else {
            const bool value = index.column() == 1;
            const bool active = (option.state & QStyle::State_Selected) != 0;
            p->fillRect(r, active && !value ? QColor(0x4d, 0x62, 0x7c) : QColor(0x3b, 0x44, 0x53));
            int x = r.left() + (value ? 5 : 20);
            const QIcon icon = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
            if (value && !icon.isNull()) {
                const QSize s = icon.actualSize(QSize(50, 14));
                icon.paint(p, QRect(x, r.center().y() - s.height() / 2, s.width(), s.height()));
                x += s.width() + 5;
            }
            const bool readOnly = value && !(index.flags() & Qt::ItemIsEditable);
            p->setPen(readOnly ? QColor(0x98, 0xa0, 0xac) : QColor(0xec, 0xee, 0xf1));
            const QRect tr(x, r.top(), r.right() - x - 2, r.height());
            p->drawText(tr, Qt::AlignVCenter | Qt::AlignLeft,
                        option.fontMetrics.elidedText(index.data().toString().simplified(), Qt::ElideRight, tr.width()));
            p->setPen(line);
            p->drawLine(r.bottomLeft(), r.bottomRight());
            p->drawLine(r.topRight(), r.bottomRight());
        }
        p->restore();
    }

    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem&, const QModelIndex& index) const override {
        const int n = index.siblingAtColumn(0).data(PropRole).toInt();
        if (index.column() != 1 || n < 0 || n >= m_palette->m_props.size()) return nullptr;
        const LC_AcadPropertiesPalette::Prop& prop = m_palette->m_props[n];
        if (prop.choices) {
            auto* box = new QComboBox(parent);
            box->setIconSize(QSize(50, 14));
            for (const QString& c : prop.choices()) box->addItem(prop.icon ? prop.icon(c) : QIcon(), c);
            auto* self = const_cast<LC_AcadPropertyDelegate*>(this);
            QObject::connect(box, &QComboBox::activated, box, [self, box]() {
                emit self->commitData(box);
                emit self->closeEditor(box);
            });
            QTimer::singleShot(0, box, [box]() { box->showPopup(); });
            return box;
        }
        auto* edit = new QLineEdit(parent);
        edit->setFrame(false);
        return edit;
    }

    void setEditorData(QWidget* editor, const QModelIndex& index) const override {
        const QString text = index.data().toString();
        if (auto* box = qobject_cast<QComboBox*>(editor)) {
            box->setCurrentIndex(box->findText(text));
        } else if (auto* edit = qobject_cast<QLineEdit*>(editor)) {
            edit->setText(text);
            edit->selectAll();
        }
    }

    void setModelData(QWidget* editor, QAbstractItemModel*, const QModelIndex& index) const override {
        const int n = index.siblingAtColumn(0).data(PropRole).toInt();
        QString text;
        if (const auto* box = qobject_cast<QComboBox*>(editor)) {
            if (box->currentIndex() < 0) return;
            text = box->currentText();
        } else if (const auto* edit = qobject_cast<QLineEdit*>(editor)) {
            text = edit->text();
        }
        if (text == index.data().toString()) return;
        // Dopo la chiusura dell'editor: la modifica ricostruisce la griglia.
        LC_AcadPropertiesPalette* palette = m_palette;
        QTimer::singleShot(0, palette, [palette, n, text]() { palette->commit(n, text); });
    }

private:
    LC_AcadPropertiesPalette* m_palette;
};

LC_AcadPropertiesPalette::LC_AcadPropertiesPalette(LC_ActionGroupManager* actions, QWidget* parent) : QWidget(parent) {
    setObjectName("AcadPropertiesPalette");
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(4, 4, 4, 4);
    column->setSpacing(4);
    auto* top = new QHBoxLayout();
    top->setSpacing(2);
    m_types = new QComboBox(this);
    m_types->setMinimumWidth(80);
    top->addWidget(m_types, 1);
    const auto add = [&](const char* name, const char* icon, const QString& tip) {
        QAction* a = actions->getActionByName(QString::fromLatin1(name));
        if (a == nullptr) return;
        auto* b = new QToolButton(this);
        b->setIcon(lc_acad::icon(QString::fromLatin1(icon)));
        b->setIconSize(QSize(18, 18));
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setToolTip(tip);
        connect(b, &QToolButton::clicked, a, &QAction::trigger);
        top->addWidget(b);
    };
    add("SelectionModeToggle", "PickAdd", tr("Attiva/disattiva il valore della variabile PICKADD"));
    add("SelectionGeneric", "SelectAll", tr("Seleziona oggetti"));
    add("SelectQuick", "SelectQuick", tr("Selezione rapida"));
    column->addLayout(top);

    m_tree = new QTreeWidget(this);
    m_tree->setObjectName("AcadPropertiesTree");
    m_tree->setColumnCount(2);
    m_tree->header()->hide();
    m_tree->setRootIsDecorated(false);
    m_tree->setIndentation(0);
    m_tree->setItemDelegate(new LC_AcadPropertyDelegate(this));
    m_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_tree->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_tree->header()->setStretchLastSection(true);
    m_tree->header()->setMinimumSectionSize(60);
    m_tree->viewport()->installEventFilter(this);
    setMinimumWidth(270);
    m_tree->setStyleSheet(QStringLiteral("QTreeWidget { background-color: #3b4453; border: 1px solid #2b323d; }"));
    column->addWidget(m_tree, 1);
    const QStringList collapsed = LC_GET_ONE_STR("AcadProperties", "Collapsed", "").split('|', Qt::SkipEmptyParts);
    m_collapsed = QSet<QString>(collapsed.cbegin(), collapsed.cend());

    connect(m_types, &QComboBox::activated, this, [this]() { fillTree(selected()); });
    connect(m_tree, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item, const int col) {
        if (item->parent() == nullptr) {
            item->setExpanded(!item->isExpanded());
            if (item->isExpanded()) m_collapsed.remove(item->text(0));
            else m_collapsed.insert(item->text(0));
            LC_SET_ONE("AcadProperties", "Collapsed", QStringList(m_collapsed.cbegin(), m_collapsed.cend()).join('|'));
            return;
        }
        Q_UNUSED(col)
        if (item->flags() & Qt::ItemIsEditable) m_tree->editItem(item, 1);
    });
}

void LC_AcadPropertiesPalette::setGraphicView(RS_GraphicView* view, RS_Document* document) {
    m_view = view;
    m_document = document;
    m_vertex = 0;
    refresh();
}

bool LC_AcadPropertiesPalette::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::Resize && watched == m_tree->viewport()) {
        m_tree->setColumnWidth(0, m_tree->viewport()->width() * 48 / 100);
    }
    return QWidget::eventFilter(watched, event);
}

void LC_AcadPropertiesPalette::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    refresh();
}

void LC_AcadPropertiesPalette::forgetDocument() {
    m_document = nullptr;
    m_view = nullptr;
    m_props.clear();
    m_tree->clear();
    m_types->clear();
}

void LC_AcadPropertiesPalette::refresh() {
    if (m_pending) return;
    m_pending = true;
    QTimer::singleShot(0, this, [this]() {
        m_pending = false;
        rebuild();
    });
}

QString LC_AcadPropertiesPalette::typeName(const RS2::EntityType type) {
    static const QMap<int, QString> names{
        {RS2::EntityLine, tr("Linea")}, {RS2::EntityCircle, tr("Cerchio")}, {RS2::EntityArc, tr("Arco")},
        {RS2::EntityPolyline, tr("Polilinea")}, {RS2::EntityEllipse, tr("Ellisse")}, {RS2::EntityPoint, tr("Punto")},
        {RS2::EntitySpline, tr("Spline")}, {RS2::EntitySplinePoints, tr("Spline")}, {RS2::EntityText, tr("Testo")},
        {RS2::EntityMText, tr("Testom")}, {RS2::EntityInsert, tr("Riferimento di blocco")}, {RS2::EntityHatch, tr("Tratteggio")},
        {RS2::EntityImage, tr("Immagine raster")}, {RS2::EntitySolid, tr("Solido")}, {RS2::EntityDimLinear, tr("Quota ruotata")},
        {RS2::EntityDimAligned, tr("Quota allineata")}, {RS2::EntityDimAngular, tr("Quota angolare")},
        {RS2::EntityDimRadial, tr("Quota radiale")}, {RS2::EntityDimDiametric, tr("Quota diametrica")},
        {RS2::EntityDimOrdinate, tr("Quota coordinata")}, {RS2::EntityDimArc, tr("Quota lunghezza arco")},
        {RS2::EntityDimLeader, tr("Direttrice")}, {lc_acad::EntityPaperViewport, tr("Finestra")}};
    return names.value(type, tr("Oggetto"));
}

QList<RS_Entity*> LC_AcadPropertiesPalette::selected() const {
    QList<RS_Entity*> all;
    if (m_document == nullptr) return all;
    m_document->collectSelected(all);
    const int type = m_types->currentData().toInt();
    if (type <= 0) return all;
    QList<RS_Entity*> some;
    for (RS_Entity* e : all) if (e->rtti() == type) some << e;
    return some;
}

void LC_AcadPropertiesPalette::fillTypes(const QList<RS_Entity*>& all) {
    const int wanted = m_types->currentData().toInt();
    const QSignalBlocker quiet(m_types);
    m_types->clear();
    if (all.isEmpty()) {
        m_types->addItem(tr("Nessuna selezione"), 0);
        return;
    }
    QMap<int, int> counts;
    for (const RS_Entity* e : all) ++counts[e->rtti()];
    if (counts.size() > 1) m_types->addItem(tr("Tutto (%1)").arg(all.size()), 0);
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
        const QString name = typeName(RS2::EntityType(it.key()));
        m_types->addItem(it.value() > 1 ? QStringLiteral("%1 (%2)").arg(name).arg(it.value()) : name, it.key());
    }
    m_types->setCurrentIndex(qMax(0, m_types->findData(wanted)));
}

void LC_AcadPropertiesPalette::rebuild() {
    if (m_document == nullptr || !isVisible()) return;
    QList<RS_Entity*> all;
    m_document->collectSelected(all);
    fillTypes(all);
    fillTree(selected());
}

QStringList LC_AcadPropertiesPalette::layerNames() const {
    QStringList names;
    if (m_document != nullptr && m_document->getLayerList() != nullptr) {
        for (const RS_Layer* l : *m_document->getLayerList()) {
            if (l != nullptr && l->getName() != "ByBlock") names << l->getName();
        }
    }
    names.sort(Qt::CaseInsensitive);
    return names;
}

void LC_AcadPropertiesPalette::fillTree(const QList<RS_Entity*>& entities) {
    m_props.clear();
    if (entities.isEmpty()) {
        addNoSelection();
    } else {
        addGeneral();
        const RS2::EntityType type = entities.first()->rtti();
        bool same = true;
        for (const RS_Entity* e : entities) same = same && e->rtti() == type;
        if (same) addFor(type);
    }
    const int scroll = m_tree->verticalScrollBar()->value();
    m_tree->setUpdatesEnabled(false);
    m_tree->clear();
    QMap<QString, QTreeWidgetItem*> groups;
    for (int i = 0; i < m_props.size(); ++i) {
        const Prop& p = m_props[i];
        QTreeWidgetItem*& group = groups[p.category];
        if (group == nullptr) {
            group = new QTreeWidgetItem(m_tree, {p.category});
            group->setFirstColumnSpanned(true);
            group->setFlags(Qt::ItemIsEnabled);
            group->setData(0, PropRole, -1);
        }
        QString value;
        if (entities.isEmpty()) {
            value = p.get(nullptr);
        } else {
            value = p.get(entities.first());
            for (const RS_Entity* e : entities) {
                if (p.get(e) != value) { value = VARIOUS; break; }
            }
        }
        auto* item = new QTreeWidgetItem(group, {p.label, value});
        item->setData(0, PropRole, i);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | (p.set ? Qt::ItemIsEditable : Qt::NoItemFlags));
        item->setToolTip(0, p.label);
        item->setToolTip(1, value.left(400));
        if (p.icon && value != VARIOUS) item->setIcon(1, p.icon(value));
    }
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem* g = m_tree->topLevelItem(i);
        g->setExpanded(!m_collapsed.contains(g->text(0)));
    }
    m_tree->setUpdatesEnabled(true);
    m_tree->verticalScrollBar()->setValue(scroll);
}

void LC_AcadPropertiesPalette::commit(const int index, const QString& input) {
    if (m_document == nullptr || m_view == nullptr || index < 0 || index >= m_props.size()) return;
    const Prop prop = m_props[index];
    if (!prop.set) return;
    QString text = input;
    if (text == PICK_COLOR) {
        const QList<RS_Entity*> now = selected();
        RS_Color c(RS2::FlagByLayer);
        lc_acad::parseColor(prop.get(now.isEmpty() ? nullptr : now.first()), c);
        if (!lc_acad::pickColor(this, c, true)) return;
        text = lc_acad::colorName(c);
    }
    if (prop.label == tr("Vertice corrente")) {
        // Cambia solo il vertice mostrato: il disegno non si tocca.
        m_vertex = text.toInt() - 1;
        refresh();
        return;
    }
    const QList<RS_Entity*> entities = selected();
    if (entities.isEmpty()) {
        // Nessuna selezione: proprieta' correnti del disegno.
        prop.set(nullptr, text);
        refresh();
        return;
    }
    bool valid = true;
    m_document->undoableModify(m_view->getViewPort(), [&](LC_DocumentModificationBatch& ctx) -> bool {
        for (RS_Entity* e : entities) {
            RS_Entity* copy = e->clone();
            if (!prop.set(copy, text)) {
                delete copy;
                valid = false;
                continue;
            }
            copy->setSelectionFlag(false);
            copy->update();
            copy->calculateBorders();
            ctx.replace(e, copy);
        }
        ctx.dontSetActiveLayerAndPen();
        return !ctx.entitiesToAdd.isEmpty();
    }, [](const LC_DocumentModificationBatch& ctx, RS_Document* doc) {
        QList<RS_Entity*> visible;
        for (RS_Entity* e : ctx.entitiesToAdd) if (e->isVisible()) visible << e;
        doc->select(visible);
    });
    if (!valid && RS_DIALOGFACTORY != nullptr) {
        RS_DIALOGFACTORY->commandMessage(tr("Valore non valido per la proprieta' \"%1\".").arg(prop.label));
    }
    m_view->redraw();
    refresh();
}

void LC_AcadPropertiesPalette::addGeneral() {
    const QString g = tr("Generale");
    m_props << Prop{g, tr("Colore"), [](const RS_Entity* e) { return lc_acad::colorName(e->getPen(false).getColor()); },
                    [](RS_Entity* e, const QString& t) {
                        RS_Color c;
                        if (!lc_acad::parseColor(t, c)) return false;
                        RS_Pen pen = e->getPen(false);
                        pen.setColor(c);
                        e->setPen(pen);
                        return true;
                    }, colorChoices, colorIcon};
    m_props << Prop{g, tr("Layer"), [](const RS_Entity* e) {
                        const RS_Layer* l = e->getLayer(false);
                        return l != nullptr ? l->getName() : QStringLiteral("0");
                    }, [this](RS_Entity* e, const QString& t) {
                        RS_Layer* l = m_document->getLayerList()->find(t);
                        if (l == nullptr) return false;
                        e->setLayer(l);
                        return true;
                    }, [this]() { return layerNames(); }, {}};
    const RS_Graphic* graphic = m_document->getGraphic();
    const auto types = std::make_shared<LineTypes>(graphic != nullptr ? &graphic->getLineTypeList() : nullptr);
    m_props << Prop{g, tr("Tipo di linea"), [](const RS_Entity* e) { return LineTypes::shown(e->getPen(false)); },
                    [types](RS_Entity* e, const QString& t) {
                        const auto it = types->pens.find(t);
                        if (it == types->pens.end()) return false;
                        RS_Pen pen = e->getPen(false);
                        pen.setLineTypeFromPen(it->second);
                        e->setPen(pen);
                        return true;
                    }, [types]() { return types->names; },
                    [types](const QString& n) { const auto it = types->icons.find(n); return it != types->icons.end() ? it->second : QIcon(); }};
    m_props << Prop{g, tr("Spessore di linea"), [](const RS_Entity* e) { return lc_acad::lineWidthName(e->getPen(false).getWidth()); },
                    [](RS_Entity* e, const QString& t) {
                        RS2::LineWidth w;
                        if (!widthOf(t, w)) return false;
                        RS_Pen pen = e->getPen(false);
                        pen.setWidth(w);
                        e->setPen(pen);
                        return true;
                    }, widthChoices, {}};
}

void LC_AcadPropertiesPalette::addNoSelection() {
    const QString g = tr("Generale");
    const auto toolbar = []() { return QC_ApplicationWindow::getAppWindow()->getPenToolBar(); };
    m_props << Prop{g, tr("Colore"), [this](const RS_Entity*) { return lc_acad::colorName(m_document->getActivePen().getColor()); },
                    [toolbar](RS_Entity*, const QString& t) {
                        RS_Color c;
                        if (!lc_acad::parseColor(t, c) || toolbar() == nullptr) return false;
                        toolbar()->setColor(c);
                        return true;
                    }, colorChoices, colorIcon};
    m_props << Prop{g, tr("Layer"), [this](const RS_Entity*) {
                        const RS_LayerList* layers = m_document->getLayerList();
                        return layers != nullptr && layers->getActive() != nullptr ? layers->getActive()->getName() : QString();
                    }, [this](RS_Entity*, const QString& t) {
                        RS_Graphic* graphic = m_document->getGraphic();
                        return graphic != nullptr && graphic->activateChosenLayer(t);
                    }, [this]() { return layerNames(); }, {}};
    const RS_Graphic* graphic = m_document->getGraphic();
    const auto types = std::make_shared<LineTypes>(graphic != nullptr ? &graphic->getLineTypeList() : nullptr);
    m_props << Prop{g, tr("Tipo di linea"), [this](const RS_Entity*) { return LineTypes::shown(m_document->getActivePen()); },
                    [types, toolbar](RS_Entity*, const QString& t) {
                        const auto it = types->pens.find(t);
                        if (it == types->pens.end() || toolbar() == nullptr) return false;
                        toolbar()->setLineType(it->second);
                        return true;
                    }, [types]() { return types->names; },
                    [types](const QString& n) { const auto it = types->icons.find(n); return it != types->icons.end() ? it->second : QIcon(); }};
    m_props << Prop{g, tr("Spessore di linea"), [this](const RS_Entity*) { return lc_acad::lineWidthName(m_document->getActivePen().getWidth()); },
                    [toolbar](RS_Entity*, const QString& t) {
                        RS2::LineWidth w;
                        if (!widthOf(t, w) || toolbar() == nullptr) return false;
                        toolbar()->setWidth(w);
                        return true;
                    }, widthChoices, {}};
    const QString v = tr("Vista");
    const auto port = [this]() { return m_view != nullptr ? m_view->getViewPort() : nullptr; };
    const auto point = [port](const double fx, const double fy) {
        const LC_GraphicViewport* p = port();
        return p != nullptr ? p->toWorldFromUi(p->getWidth() * fx, p->getHeight() * fy) : RS_Vector(0.0, 0.0);
    };
    m_props << Prop{v, tr("X centro"), [point](const RS_Entity*) { return num(point(0.5, 0.5).x); }};
    m_props << Prop{v, tr("Y centro"), [point](const RS_Entity*) { return num(point(0.5, 0.5).y); }};
    m_props << Prop{v, tr("Altezza"), [point](const RS_Entity*) { return num(point(0, 0).distanceTo(point(0, 1))); }};
    m_props << Prop{v, tr("Larghezza"), [point](const RS_Entity*) { return num(point(0, 0).distanceTo(point(1, 0))); }};
}

void LC_AcadPropertiesPalette::addFor(const RS2::EntityType type) {
    const QString geo = tr("Geometria"), txt = tr("Testo"), misc = tr("Varie");
    // Coordinata modificabile: legge un punto, lo cambia in X o Y e lo riscrive.
    const auto xy = [this](const QString& cat, const QString& lx, const QString& ly,
                           const std::function<RS_Vector(const RS_Entity*)>& get,
                           const std::function<void(RS_Entity*, const RS_Vector&)>& set) {
        for (const bool isX : {true, false}) {
            Prop p{cat, isX ? lx : ly, [get, isX](const RS_Entity* e) { return num(isX ? get(e).x : get(e).y); }};
            if (set) {
                p.set = [get, set, isX](RS_Entity* e, const QString& t) {
                    double v = 0.0;
                    if (!parse(t, v)) return false;
                    RS_Vector pt = get(e);
                    (isX ? pt.x : pt.y) = v;
                    set(e, pt);
                    return true;
                };
            }
            m_props << p;
        }
    };
    const auto number = [this](const QString& cat, const QString& label, const std::function<double(const RS_Entity*)>& get,
                               const std::function<bool(RS_Entity*, double)>& set = {}) {
        Prop p{cat, label, [get](const RS_Entity* e) { return num(get(e)); }};
        if (set) p.set = [set](RS_Entity* e, const QString& t) { double v = 0.0; return parse(t, v) && set(e, v); };
        m_props << p;
    };
    const auto angle = [this](const QString& cat, const QString& label, const std::function<double(const RS_Entity*)>& get,
                              const std::function<void(RS_Entity*, double)>& set = {}) {
        Prop p{cat, label, [get](const RS_Entity* e) { return deg(get(e)); }};
        if (set) {
            p.set = [set](RS_Entity* e, const QString& t) {
                double v = 0.0;
                if (!parse(t, v)) return false;
                set(e, RS_Math::correctAngle(RS_Math::deg2rad(v)));
                return true;
            };
        }
        m_props << p;
    };
    const auto textStyles = [this]() {
        QStringList names;
        if (RS_Graphic* g = m_document->getGraphic()) {
            for (const LC_TextStyle* s : *g->getTextStyleList()->getStyles()) if (s != nullptr) names << s->getName();
        }
        return names;
    };

    switch (type) {
        case RS2::EntityLine: {
            using E = RS_Line;
            xy(geo, tr("X iniziale"), tr("Y iniziale"), [](const RS_Entity* e) { return e->getStartpoint(); },
               [](RS_Entity* e, const RS_Vector& v) { static_cast<E*>(e)->setStartpoint(v); });
            xy(geo, tr("X finale"), tr("Y finale"), [](const RS_Entity* e) { return e->getEndpoint(); },
               [](RS_Entity* e, const RS_Vector& v) { static_cast<E*>(e)->setEndpoint(v); });
            xy(geo, tr("Delta X"), tr("Delta Y"), [](const RS_Entity* e) { return e->getEndpoint() - e->getStartpoint(); }, {});
            number(geo, tr("Lunghezza"), [](const RS_Entity* e) { return e->getLength(); });
            angle(geo, tr("Angolo"), [](const RS_Entity* e) { return e->getStartpoint().angleTo(e->getEndpoint()); });
            break;
        }
        case RS2::EntityCircle: {
            const auto r = [](const RS_Entity* e) { return e->getRadius(); };
            const auto setR = [](RS_Entity* e, const double v) {
                if (!(v > 0.0)) return false;
                static_cast<RS_Circle*>(e)->setRadius(v);
                return true;
            };
            xy(geo, tr("X centro"), tr("Y centro"), [](const RS_Entity* e) { return e->getCenter(); },
               [](RS_Entity* e, const RS_Vector& v) { static_cast<RS_Circle*>(e)->setCenter(v); });
            number(geo, tr("Raggio"), r, setR);
            number(geo, tr("Diametro"), [r](const RS_Entity* e) { return 2.0 * r(e); },
                   [setR](RS_Entity* e, const double v) { return setR(e, v / 2.0); });
            number(geo, tr("Circonferenza"), [r](const RS_Entity* e) { return 2.0 * M_PI * r(e); },
                   [setR](RS_Entity* e, const double v) { return setR(e, v / (2.0 * M_PI)); });
            number(geo, tr("Area"), [r](const RS_Entity* e) { return M_PI * r(e) * r(e); },
                   [setR](RS_Entity* e, const double v) { return v > 0.0 && setR(e, std::sqrt(v / M_PI)); });
            break;
        }
        case RS2::EntityArc: {
            using E = RS_Arc;
            const auto start = [](const RS_Entity* e) { const auto* a = static_cast<const E*>(e); return a->isReversed() ? a->getAngle2() : a->getAngle1(); };
            const auto end = [](const RS_Entity* e) { const auto* a = static_cast<const E*>(e); return a->isReversed() ? a->getAngle1() : a->getAngle2(); };
            xy(geo, tr("X iniziale"), tr("Y iniziale"), [](const RS_Entity* e) {
                const auto* a = static_cast<const E*>(e); return a->isReversed() ? a->getEndpoint() : a->getStartpoint(); }, {});
            xy(geo, tr("X centro"), tr("Y centro"), [](const RS_Entity* e) { return e->getCenter(); },
               [](RS_Entity* e, const RS_Vector& v) { static_cast<E*>(e)->setCenter(v); });
            xy(geo, tr("X finale"), tr("Y finale"), [](const RS_Entity* e) {
                const auto* a = static_cast<const E*>(e); return a->isReversed() ? a->getStartpoint() : a->getEndpoint(); }, {});
            number(geo, tr("Raggio"), [](const RS_Entity* e) { return e->getRadius(); }, [](RS_Entity* e, const double v) {
                if (!(v > 0.0)) return false;
                static_cast<E*>(e)->setRadius(v);
                return true;
            });
            angle(geo, tr("Angolo iniziale"), start, [](RS_Entity* e, const double v) {
                auto* a = static_cast<E*>(e); if (a->isReversed()) a->setAngle2(v); else a->setAngle1(v); });
            angle(geo, tr("Angolo finale"), end, [](RS_Entity* e, const double v) {
                auto* a = static_cast<E*>(e); if (a->isReversed()) a->setAngle1(v); else a->setAngle2(v); });
            angle(geo, tr("Angolo totale"), [](const RS_Entity* e) { return static_cast<const E*>(e)->getAngleLength(); });
            number(geo, tr("Lunghezza arco"), [](const RS_Entity* e) { return e->getLength(); });
            number(geo, tr("Area"), [](const RS_Entity* e) {
                const double a = static_cast<const E*>(e)->getAngleLength(), r = e->getRadius();
                return r * r * (a - std::sin(a)) / 2.0; });
            break;
        }
        case RS2::EntityEllipse: {
            using E = RS_Ellipse;
            const auto el = [](const RS_Entity* e) { return static_cast<const E*>(e); };
            xy(geo, tr("X centro"), tr("Y centro"), [](const RS_Entity* e) { return e->getCenter(); },
               [](RS_Entity* e, const RS_Vector& v) { static_cast<E*>(e)->setCenter(v); });
            number(geo, tr("Raggio maggiore"), [el](const RS_Entity* e) { return el(e)->getMajorRadius(); }, [](RS_Entity* e, const double v) {
                auto* x = static_cast<E*>(e);
                const double minor = x->getMinorRadius();
                if (!(v > 0.0) || minor > v) return false;
                x->setMajorP(x->getMajorP() * (v / x->getMajorRadius()));
                x->setRatio(minor / v);
                return true;
            });
            number(geo, tr("Raggio minore"), [el](const RS_Entity* e) { return el(e)->getMinorRadius(); }, [](RS_Entity* e, const double v) {
                auto* x = static_cast<E*>(e);
                if (!(v > 0.0) || v > x->getMajorRadius()) return false;
                x->setRatio(v / x->getMajorRadius());
                return true;
            });
            number(geo, tr("Rapporto raggio"), [el](const RS_Entity* e) { return el(e)->getRatio(); }, [](RS_Entity* e, const double v) {
                if (!(v > 0.0) || v > 1.0) return false;
                static_cast<E*>(e)->setRatio(v);
                return true;
            });
            xy(geo, tr("X vettore asse maggiore"), tr("Y vettore asse maggiore"), [el](const RS_Entity* e) { return el(e)->getMajorP(); }, {});
            number(geo, tr("Lunghezza"), [](const RS_Entity* e) { return e->getLength(); });
            break;
        }
        case RS2::EntityPolyline: {
            const auto pl = [](const RS_Entity* e) { return static_cast<const RS_Polyline*>(e); };
            Prop current{geo, tr("Vertice corrente"), [this](const RS_Entity*) { return QString::number(m_vertex + 1); }};
            const QList<RS_Entity*> now = selected();
            const int count = now.size() == 1 ? int(pl(now.first())->getVertexes().size()) : 0;
            m_vertex = qBound(0, m_vertex, qMax(0, count - 1));
            if (count > 0) {
                current.choices = [count]() {
                    QStringList l;
                    for (int i = 1; i <= count; ++i) l << QString::number(i);
                    return l;
                };
                current.set = [](RS_Entity*, const QString&) { return false; }; // vedi commit()
                m_props << current;
                const auto vertex = [this, pl](const RS_Entity* e) {
                    const QList<RS_Vector> v = pl(e)->getVertexes();
                    return v.value(qBound(0, m_vertex, int(v.size()) - 1), RS_Vector(0.0, 0.0));
                };
                xy(geo, tr("X vertice"), tr("Y vertice"), vertex, [vertex](RS_Entity* e, const RS_Vector& v) {
                    const RS_Vector from = vertex(e);
                    e->moveRef(from, v - from);
                });
            }
            number(geo, tr("Area"), [pl](const RS_Entity* e) {
                // Come AutoCAD, l'area di una polilinea aperta e' quella chiusa da una linea retta.
                double area = pl(e)->areaLineIntegral();
                const RS_Vector a = e->getEndpoint(), b = e->getStartpoint();
                if (!pl(e)->isClosed()) area += (a.x + b.x) / 2.0 * (b.y - a.y);
                return std::abs(area);
            });
            number(geo, tr("Lunghezza"), [](const RS_Entity* e) { return e->getLength(); });
            m_props << Prop{misc, tr("Chiuso"), [pl](const RS_Entity* e) { return yesNo(pl(e)->isClosed()); },
                            [](RS_Entity* e, const QString& t) { static_cast<RS_Polyline*>(e)->setClosed(t != "No"); return true; },
                            []() { return QStringList{yesNo(true), yesNo(false)}; }, {}};
            break;
        }
        case RS2::EntityPoint:
            xy(geo, tr("X posizione"), tr("Y posizione"), [](const RS_Entity* e) { return e->getCenter(); },
               [](RS_Entity* e, const RS_Vector& v) { static_cast<RS_Point*>(e)->setPos(v); });
            break;
        case RS2::EntityMText: {
            using E = RS_MText;
            const auto t = [](const RS_Entity* e) { return static_cast<const E*>(e); };
            m_props << Prop{txt, tr("Contenuto"), [t](const RS_Entity* e) { return t(e)->getText(); },
                            [](RS_Entity* e, const QString& s) { static_cast<E*>(e)->setText(s); return true; }};
            m_props << Prop{txt, tr("Stile"), [t](const RS_Entity* e) { return t(e)->getStyle(); },
                            [](RS_Entity* e, const QString& s) { static_cast<E*>(e)->setStyle(s); return true; }, textStyles, {}};
            m_props << Prop{txt, tr("Giustificato"), [t](const RS_Entity* e) { return MTEXT_ALIGN.value(int(t(e)->getVAlign()) * 3 + int(t(e)->getHAlign())); },
                            [](RS_Entity* e, const QString& s) {
                                const int n = int(MTEXT_ALIGN.indexOf(s));
                                if (n < 0) return false;
                                static_cast<E*>(e)->setVAlign(RS_MTextData::VAlign(n / 3));
                                static_cast<E*>(e)->setHAlign(RS_MTextData::HAlign(n % 3));
                                return true;
                            }, []() { return MTEXT_ALIGN; }, {}};
            number(txt, tr("Altezza testo"), [t](const RS_Entity* e) { return t(e)->getHeight(); }, [](RS_Entity* e, const double v) {
                if (!(v > 0.0)) return false;
                static_cast<E*>(e)->setHeight(v);
                return true;
            });
            angle(txt, tr("Rotazione"), [t](const RS_Entity* e) { return t(e)->getAngle(); }, [](RS_Entity* e, const double v) { static_cast<E*>(e)->setAngle(v); });
            number(txt, tr("Fattore spazio linea"), [t](const RS_Entity* e) { return t(e)->getLineSpacingFactor(); }, [](RS_Entity* e, const double v) {
                if (v < 0.25 || v > 4.0) return false;
                static_cast<E*>(e)->setLineSpacingFactor(v);
                return true;
            });
            number(txt, tr("Larghezza definita"), [t](const RS_Entity* e) { return t(e)->getWidth(); }, [](RS_Entity* e, const double v) {
                if (v < 0.0) return false;
                static_cast<E*>(e)->setWidth(v);
                return true;
            });
            xy(geo, tr("X posizione"), tr("Y posizione"), [t](const RS_Entity* e) { return t(e)->getInsertionPoint(); },
               [](RS_Entity* e, const RS_Vector& v) { e->move(v - static_cast<E*>(e)->getInsertionPoint()); });
            break;
        }
        case RS2::EntityText: {
            using E = RS_Text;
            const auto t = [](const RS_Entity* e) { return static_cast<const E*>(e); };
            m_props << Prop{txt, tr("Contenuto"), [t](const RS_Entity* e) { return t(e)->getText(); },
                            [](RS_Entity* e, const QString& s) { static_cast<E*>(e)->setText(s); return true; }};
            m_props << Prop{txt, tr("Stile"), [t](const RS_Entity* e) { return t(e)->getStyle(); },
                            [](RS_Entity* e, const QString& s) { static_cast<E*>(e)->setStyle(s); return true; }, textStyles, {}};
            number(txt, tr("Altezza"), [t](const RS_Entity* e) { return t(e)->getHeight(); }, [](RS_Entity* e, const double v) {
                if (!(v > 0.0)) return false;
                static_cast<E*>(e)->setHeight(v);
                return true;
            });
            angle(txt, tr("Rotazione"), [t](const RS_Entity* e) { return t(e)->getAngle(); }, [](RS_Entity* e, const double v) { static_cast<E*>(e)->setAngle(v); });
            number(txt, tr("Fattore larghezza"), [t](const RS_Entity* e) { return t(e)->getWidthRel(); }, [](RS_Entity* e, const double v) {
                if (!(v > 0.0)) return false;
                static_cast<E*>(e)->setWidthRel(v);
                return true;
            });
            xy(geo, tr("X posizione"), tr("Y posizione"), [t](const RS_Entity* e) { return t(e)->getInsertionPoint(); },
               [](RS_Entity* e, const RS_Vector& v) { e->move(v - static_cast<E*>(e)->getInsertionPoint()); });
            break;
        }
        case RS2::EntityInsert: {
            using E = RS_Insert;
            const auto b = [](const RS_Entity* e) { return static_cast<const E*>(e); };
            xy(geo, tr("X posizione"), tr("Y posizione"), [b](const RS_Entity* e) { return b(e)->getInsertionPoint(); },
               [](RS_Entity* e, const RS_Vector& v) { static_cast<E*>(e)->setInsertionPoint(v); });
            for (const bool isX : {true, false}) {
                number(geo, isX ? tr("Scala X") : tr("Scala Y"), [b, isX](const RS_Entity* e) { return isX ? b(e)->getScale().x : b(e)->getScale().y; },
                       [isX](RS_Entity* e, const double v) {
                           if (v == 0.0) return false;
                           RS_Vector s = static_cast<E*>(e)->getScale();
                           (isX ? s.x : s.y) = v;
                           static_cast<E*>(e)->setScale(s);
                           return true;
                       });
            }
            m_props << Prop{misc, tr("Nome"), [b](const RS_Entity* e) { return b(e)->getName(); }};
            angle(misc, tr("Rotazione"), [b](const RS_Entity* e) { return b(e)->getAngle(); }, [](RS_Entity* e, const double v) { static_cast<E*>(e)->setAngle(v); });
            break;
        }
        case RS2::EntityHatch: {
            using E = RS_Hatch;
            const QString pat = tr("Modello");
            const auto h = [](const RS_Entity* e) { return static_cast<const E*>(e); };
            m_props << Prop{pat, tr("Nome modello"), [h](const RS_Entity* e) { return h(e)->isSolid() ? QStringLiteral("SOLID") : h(e)->getPattern().toUpper(); },
                            [](RS_Entity* e, const QString& s) {
                                auto* x = static_cast<E*>(e);
                                x->setSolid(s == "SOLID");
                                x->setPattern(s);
                                return true;
                            }, []() {
                                return LC_AcadHatchTab::patternNames();
                            }, {}};
            angle(pat, tr("Angolo"), [h](const RS_Entity* e) { return h(e)->getAngle(); }, [](RS_Entity* e, const double v) { static_cast<E*>(e)->setAngle(v); });
            number(pat, tr("Scala"), [h](const RS_Entity* e) { return h(e)->getScale(); }, [](RS_Entity* e, const double v) {
                if (!(v > 0.0)) return false;
                static_cast<E*>(e)->setScale(v);
                return true;
            });
            number(geo, tr("Area"), [h](const RS_Entity* e) { return h(e)->getTotalArea(); });
            break;
        }
        case lc_acad::EntityPaperViewport: {
            using E = LC_ViewportEntity;
            const auto w = [](const RS_Entity* e) { return static_cast<const E*>(e); };
            // Cambia un campo dei dati della finestra.
            const auto edit = [](RS_Entity* e, const auto& change) {
                LC_PaperViewport data = static_cast<E*>(e)->data();
                change(data);
                static_cast<E*>(e)->setData(data);
            };
            xy(geo, tr("X centro"), tr("Y centro"), [w](const RS_Entity* e) { return w(e)->data().center; },
               [edit](RS_Entity* e, const RS_Vector& v) { edit(e, [&](LC_PaperViewport& d) { d.center = v; }); });
            for (const bool isWidth : {false, true}) {
                number(geo, isWidth ? tr("Larghezza") : tr("Altezza"), [w, isWidth](const RS_Entity* e) { return isWidth ? w(e)->data().width : w(e)->data().height; },
                       [edit, isWidth](RS_Entity* e, const double v) {
                           if (!(v > 0.0)) return false;
                           edit(e, [&](LC_PaperViewport& d) {
                               const double s = d.scale();
                               (isWidth ? d.width : d.height) = v;
                               if (s > 0.0) d.viewHeight = d.height / s;
                           });
                           return true;
                       });
            }
            m_props << Prop{misc, tr("Attiva"), [w](const RS_Entity* e) { return yesNo(w(e)->data().isOn()); },
                            [edit](RS_Entity* e, const QString& s) { edit(e, [&](LC_PaperViewport& d) { d.status = s == "No" ? 0 : 2; if (d.id == 0) d.id = 2; }); return true; },
                            []() { return QStringList{yesNo(true), yesNo(false)}; }, {}};
            m_props << Prop{misc, tr("Visualizzazione bloccata"), [w](const RS_Entity* e) { return yesNo(w(e)->isLocked()); },
                            [](RS_Entity* e, const QString& s) { static_cast<E*>(e)->setLocked(s != "No"); return true; },
                            []() { return QStringList{yesNo(true), yesNo(false)}; }, {}};
            // Nei disegni in metri o centimetri 1:100 vale 10 o 0.1 mm per unita'.
            const RS2::Unit unit = m_document->getGraphic() != nullptr ? m_document->getGraphic()->getUnit() : RS2::None;
            const double toMm = unit == RS2::Meter || unit == RS2::Centimeter ? RS_Units::getFactorToMM(unit) : 1.0;
            const auto scales = [toMm]() {
                QStringList l;
                for (const int n : {1, 2, 5, 10, 20, 25, 50, 75, 100, 200, 250, 500, 1000, 2000, 5000, 10000}) l << QStringLiteral("1:%1").arg(n);
                return l;
            };
            m_props << Prop{misc, toMm == 1.0 ? tr("Scala standard") : unit == RS2::Meter ? tr("Scala standard (metri)") : tr("Scala standard (cm)"),
                            [w, toMm, scales](const RS_Entity* e) {
                                const double n = toMm / w(e)->data().scale();
                                const QString text = QStringLiteral("1:%1").arg(std::round(n));
                                return std::abs(n - std::round(n)) < 1.0e-4 * n && scales().contains(text) ? text : tr("Personalizzata");
                            },
                            [toMm](RS_Entity* e, const QString& s) {
                                const double n = s.section(':', 1).toDouble();
                                if (!(n > 0.0)) return false;
                                static_cast<E*>(e)->setScale(toMm / n);
                                return true;
                            }, scales, {}};
            m_props << Prop{misc, tr("Scala personalizzata"), [w](const RS_Entity* e) { return QString::number(w(e)->data().scale(), 'g', 8); },
                            [](RS_Entity* e, const QString& s) {
                                double v = 0.0;
                                if (!parse(s, v) || !(v > 0.0)) return false;
                                static_cast<E*>(e)->setScale(v);
                                return true;
                            }};
            break;
        }
        case RS2::EntitySpline:
        case RS2::EntitySplinePoints:
            number(geo, tr("Lunghezza"), [](const RS_Entity* e) { return e->getLength(); });
            break;
        default:
            if (RS2::isDimensionalEntity(type)) {
                using E = RS_Dimension;
                const auto d = [](const RS_Entity* e) { return const_cast<E*>(static_cast<const E*>(e)); };
                m_props << Prop{misc, tr("Stile di quota"), [d](const RS_Entity* e) { return d(e)->getStyle().section('$', 0, 0); },
                                [](RS_Entity* e, const QString& s) { static_cast<E*>(e)->setStyle(s); return true; },
                                [this]() {
                                    QStringList names;
                                    if (RS_Graphic* g = m_document->getGraphic()) {
                                        for (const LC_DimStyle* s : *g->getDimStyleList()->getStylesList()) {
                                            if (s != nullptr && !s->getName().contains('$')) names << s->getName();
                                        }
                                    }
                                    names.sort(Qt::CaseInsensitive);
                                    return names;
                                }, {}};
                m_props << Prop{txt, tr("Misurazione"), [d](const RS_Entity* e) { return d(e)->getMeasuredValueText(); }};
                m_props << Prop{txt, tr("Testo sostituito"), [d](const RS_Entity* e) { return d(e)->getLabel(false); },
                                [](RS_Entity* e, const QString& s) { static_cast<E*>(e)->setLabel(s); return true; }};
            }
            break;
    }
}
