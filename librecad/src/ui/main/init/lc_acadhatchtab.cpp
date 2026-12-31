/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#include "lc_acadhatchtab.h"

#include <cmath>
#include <memory>

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHash>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>

#include "lc_acadicons.h"
#include "lc_acadpickers.h"
#include "lc_acadribbon.h"
#include "rs_hatch.h"
#include "rs_line.h"
#include "rs_pattern.h"
#include "rs_patternlist.h"
#include "rs_settings.h"

namespace {
constexpr int SWATCH = 32;

/** Campione con il nome sotto, come nella galleria di AutoCAD. */
class SwatchDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return {66, 54}; }
    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const QRect r = option.rect.adjusted(1, 0, -1, 0);
        p->save();
        if (option.state & QStyle::State_Selected) p->fillRect(r, QColor(0x47, 0x66, 0x84));
        else if (option.state & QStyle::State_MouseOver) p->fillRect(r, QColor(0x4d, 0x58, 0x69));
        qvariant_cast<QIcon>(index.data(Qt::DecorationRole)).paint(p, QRect(r.center().x() - SWATCH / 2, r.top() + 3, SWATCH, SWATCH));
        QFont f = option.font;
        f.setPixelSize(10);
        p->setFont(f);
        p->setPen(QColor(0xe8, 0xea, 0xee));
        p->drawText(QRect(r.left(), r.top() + SWATCH + 4, r.width(), 15), Qt::AlignCenter,
                    QFontMetrics(f).elidedText(index.data().toString(), Qt::ElideRight, r.width() - 2));
        p->restore();
    }
};

const QString GROUP = QStringLiteral("AcadHatch");

QToolButton* small(QWidget* parent, const QString& icon, const QString& text) {
    auto* b = new QToolButton(parent);
    b->setObjectName("AcadRibbonSmall");
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    b->setIcon(lc_acad::icon(icon));
    b->setIconSize(QSize(18, 18));
    b->setText(text);
    b->setToolTip(text);
    b->setAutoRaise(true);
    b->setFocusPolicy(Qt::NoFocus);
    b->setFixedHeight(24);
    return b;
}
}

QStringList LC_AcadHatchTab::patternNames() {
    QStringList names = LC_PatLibrary::instance().names();
    for (const auto& [name, pattern] : *RS_PATTERNLIST) {
        if (!names.contains(name.toUpper())) names << name.toUpper();
    }
    names.removeAll("SOLID");
    names.sort();
    names.prepend("SOLID");
    return names;
}

QIcon LC_AcadHatchTab::patternIcon(const QString& name) {
    static QHash<QString, QIcon> cache;
    if (const auto it = cache.constFind(name); it != cache.cend()) return *it;
    const qreal ratio = 2.0;
    QPixmap pm(int(SWATCH * ratio), int(SWATCH * ratio));
    pm.setDevicePixelRatio(ratio);
    const QColor ink(0xe6, 0xe9, 0xee);
    pm.fill(name == "SOLID" ? ink : QColor(0x22, 0x29, 0x33));
    if (name != "SOLID") {
        // Lato del campione: qualche ripetizione del motivo.
        double side = 0.0;
        for (const LC_HatchFamily& f : LC_PatLibrary::instance().families(name)) {
            const RS_Vector n{-std::sin(f.angle), std::cos(f.angle)};
            side = std::max(side, std::min(4.0 * std::abs(f.offset.dotP(n)), 400.0));
            double period = 0.0;
            for (const double d : f.dashes) period += std::abs(d);
            side = std::max(side, std::min(1.5 * period, 60.0));
        }
        if (side <= 0.0) {
            if (const auto pattern = RS_PATTERNLIST->requestPattern(name)) {
                pattern->calculateBorders();
                const RS_Vector size = pattern->getSize();
                side = std::max(size.x, size.y) * (pattern->count() > 20 ? 0.35 : 1.5);
            }
        }
        if (side > 1.0e-6) {
            RS_Hatch hatch(nullptr, RS_HatchData(false, 1.0, 0.0, name));
            auto* loop = new RS_EntityContainer(&hatch);
            const RS_Vector c[4]{{0, 0}, {side, 0}, {side, side}, {0, side}};
            for (int i = 0; i < 4; ++i) loop->addEntity(new RS_Line(loop, c[i], c[(i + 1) % 4]));
            hatch.addEntity(loop);
            if (hatch.validate()) {
                hatch.update();
                QPainter p(&pm);
                p.setRenderHint(QPainter::Antialiasing, true);
                p.setPen(QPen(ink, 1.0));
                const double k = SWATCH / side;
                for (const RS_Entity* e : hatch) {
                    if (!e->getFlag(RS2::FlagHatchChild) || e->isContainer()) continue;
                    const RS_Vector a = e->getStartpoint(), b = e->getEndpoint();
                    if (!a.valid || !b.valid) continue;
                    if (a.distanceTo(b) * k < 0.6) p.drawPoint(QPointF(a.x * k, SWATCH - a.y * k));
                    else p.drawLine(QPointF(a.x * k, SWATCH - a.y * k), QPointF(b.x * k, SWATCH - b.y * k));
                }
            }
        }
    }
    {
        QPainter p(&pm);
        p.setPen(QColor(0x6a, 0x74, 0x84));
        p.drawRect(0, 0, SWATCH - 1, SWATCH - 1);
    }
    const QIcon icon(pm);
    cache.insert(name, icon);
    return icon;
}

LC_AcadHatchTab::LC_AcadHatchTab(LC_AcadRibbon* ribbon) : QObject(ribbon), m_ribbon(ribbon) {
    // Come HPNAME, HPANG e HPSCALE: gli ultimi valori usati.
    m_settings.pattern = LC_GET_ONE_STR(GROUP, "Pattern", "ANSI31");
    m_settings.angle = LC_GET_ONE_STR(GROUP, "Angle", "0").toDouble();
    m_settings.scale = LC_GET_ONE_STR(GROUP, "Scale", "1").toDouble();
    if (!(m_settings.scale > 0.0)) m_settings.scale = 1.0;
    const QString color = LC_GET_ONE_STR(GROUP, "Color", "");
    m_settings.ownColor = !color.isEmpty() && lc_acad::parseColor(color, m_settings.color);

    m_page = ribbon->openContextPage(tr("Creazione tratteggio"));

    auto* borders = new QWidget();
    auto* grid = new QGridLayout(borders);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(1);
    QToolButton* pick = LC_AcadRibbon::plainBigButton(borders, "HatchPick", tr("Seleziona\npunti"));
    pick->setCheckable(true);
    grid->addWidget(pick, 0, 0, 3, 1);
    QToolButton* select = small(borders, "HatchSelect", tr("Seleziona"));
    select->setCheckable(true);
    grid->addWidget(select, 0, 1, Qt::AlignLeft);
    QToolButton* undo = small(borders, "HatchUndo", tr("Annulla ultimo"));
    grid->addWidget(undo, 1, 1, Qt::AlignLeft);
    ribbon->addWidgetPanel(m_page, tr("Contorni"), borders);
    connect(pick, &QToolButton::clicked, this, &LC_AcadHatchTab::pickPoint);
    connect(select, &QToolButton::clicked, this, &LC_AcadHatchTab::selectObjects);
    connect(undo, &QToolButton::clicked, this, &LC_AcadHatchTab::undoRequested);

    m_patterns = new QListWidget();
    m_patterns->setObjectName("AcadHatchPatterns");
    m_patterns->setViewMode(QListView::IconMode);
    m_patterns->setMovement(QListView::Static);
    m_patterns->setResizeMode(QListView::Adjust);
    m_patterns->setIconSize(QSize(SWATCH, SWATCH));
    m_patterns->setGridSize(QSize(68, 57));
    m_patterns->setUniformItemSizes(true);
    m_patterns->setItemDelegate(new SwatchDelegate(m_patterns));
    m_patterns->setWordWrap(false);
    m_patterns->setTextElideMode(Qt::ElideRight);
    m_patterns->setFocusPolicy(Qt::NoFocus);
    m_patterns->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_patterns->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    m_patterns->setStyleSheet("QListWidget { background-color: #3b4453; border: 1px solid #4b5462; font-size: 9px; }"
                              "QListWidget::item { color: #e8eaee; }"
                              "QListWidget::item:selected { background-color: #476684; color: #ffffff; }"
                              "QListWidget::item:hover { background-color: #4d5869; }");
    for (const QString& name : patternNames()) {
        auto* item = new QListWidgetItem(name, m_patterns);
        item->setToolTip(name);
        item->setTextAlignment(Qt::AlignHCenter | Qt::AlignBottom);
    }
    ribbon->addWidgetPanel(m_page, tr("Modello"), m_patterns);
    m_patterns->setFixedSize(68 * 6 + 18, 59);
    m_patterns->verticalScrollBar()->setSingleStep(57);
    connect(m_patterns, &QListWidget::itemClicked, this, [this](const QListWidgetItem* item) {
        m_settings.pattern = item->text();
        m_settings.families.clear();
        show();
        save();
        emit settingsChanged();
    });

    auto* values = new QWidget();
    auto* form = new QGridLayout(values);
    form->setContentsMargins(2, 0, 2, 0);
    form->setHorizontalSpacing(6);
    form->setVerticalSpacing(2);
    m_type = new QComboBox(values);
    m_type->addItems({tr("Solido"), tr("Modello")});
    m_color = new QComboBox(values);
    const auto spin = [values](const double lo, const double hi, const int decimals) {
        auto* s = new QDoubleSpinBox(values);
        s->setRange(lo, hi);
        s->setDecimals(decimals);
        s->setKeyboardTracking(false);
        s->setLocale(QLocale::c());
        s->setMinimumWidth(86);
        return s;
    };
    m_angle = spin(0.0, 360.0, 2);
    m_angle->setWrapping(true);
    m_scale = spin(1.0e-4, 1.0e6, 4);
    m_scale->setStepType(QAbstractSpinBox::AdaptiveDecimalStepType);
    for (QWidget* w : std::initializer_list<QWidget*>{m_type, m_color, m_angle, m_scale}) w->setFixedHeight(21);
    m_type->setMinimumWidth(100);
    m_color->setMinimumWidth(100);
    form->addWidget(new QLabel(tr("Tipo"), values), 0, 0);
    form->addWidget(m_type, 0, 1);
    form->addWidget(new QLabel(tr("Colore"), values), 1, 0);
    form->addWidget(m_color, 1, 1);
    form->addWidget(new QLabel(tr("Angolo"), values), 0, 2);
    form->addWidget(m_angle, 0, 3);
    form->addWidget(new QLabel(tr("Scala"), values), 1, 2);
    form->addWidget(m_scale, 1, 3);
    ribbon->addWidgetPanel(m_page, tr("Proprietà"), values);
    values->setMinimumWidth(values->sizeHint().width());
    connect(m_type, &QComboBox::activated, this, [this](const int index) {
        if (index == 0) m_settings.pattern = "SOLID";
        else if (m_settings.pattern == "SOLID") m_settings.pattern = "ANSI31";
        m_settings.families.clear();
        show();
        save();
        emit settingsChanged();
    });
    connect(m_color, &QComboBox::activated, this, [this](const int index) {
        if (index == 0) {
            m_settings.ownColor = false;
        } else {
            RS_Color c = m_settings.ownColor ? m_settings.color : RS_Color(RS2::FlagByLayer);
            if (index == m_color->count() - 1) {
                if (!lc_acad::pickColor(m_ribbon, c, true)) {
                    show();
                    return;
                }
            } else if (!lc_acad::parseColor(m_color->itemText(index), c)) {
                return;
            }
            m_settings.color = c;
            m_settings.ownColor = true;
        }
        show();
        save();
        emit settingsChanged();
    });
    connect(m_angle, &QDoubleSpinBox::valueChanged, this, [this](const double v) {
        m_settings.angle = v;
        save();
        emit settingsChanged();
    });
    connect(m_scale, &QDoubleSpinBox::valueChanged, this, [this](const double v) {
        m_settings.scale = v;
        save();
        emit settingsChanged();
    });

    auto* options = new QWidget();
    auto* row = new QGridLayout(options);
    row->setContentsMargins(0, 0, 0, 0);
    QToolButton* match = LC_AcadRibbon::plainBigButton(options, "PenApply", tr("Corrispondenza\nproprietà"));
    match->setCheckable(true);
    row->addWidget(match, 0, 0);
    ribbon->addWidgetPanel(m_page, tr("Opzioni"), options);
    connect(match, &QToolButton::clicked, this, &LC_AcadHatchTab::matchHatch);

    auto* closing = new QWidget();
    auto* last = new QGridLayout(closing);
    last->setContentsMargins(0, 0, 0, 0);
    QToolButton* done = LC_AcadRibbon::plainBigButton(closing, "HatchClose", tr("Chiudi creazione\ntratteggio"));
    last->addWidget(done, 0, 0);
    ribbon->addWidgetPanel(m_page, tr("Chiudi"), closing);
    connect(done, &QToolButton::clicked, this, &LC_AcadHatchTab::closeRequested);

    m_modes[0] = pick;
    m_modes[1] = select;
    m_modes[2] = match;
    setMode(0);
    show();
    loadIcons(0);
}

LC_AcadHatchTab::~LC_AcadHatchTab() = default;

void LC_AcadHatchTab::loadIcons(const int from) {
    // Pochi campioni per volta: i motivi sono decine e il comando deve partire subito.
    QTimer::singleShot(0, m_patterns, [this, from]() {
        const int to = qMin(from + 3, m_patterns->count());
        for (int i = from; i < to; ++i) m_patterns->item(i)->setIcon(patternIcon(m_patterns->item(i)->text()));
        if (to < m_patterns->count()) loadIcons(to);
    });
}

void LC_AcadHatchTab::setSettings(const Settings& settings) {
    m_settings = settings;
    show();
    save();
    emit settingsChanged();
}

void LC_AcadHatchTab::show() {
    const bool solid = m_settings.pattern == "SOLID";
    const QSignalBlocker b1(m_type), b2(m_color), b3(m_angle), b4(m_scale), b5(m_patterns);
    m_type->setCurrentIndex(solid ? 0 : 1);
    m_color->clear();
    m_color->addItems({tr("Usa corrente"), "DaLayer", "DaBlocco", "rosso", "giallo", "verde", "ciano", "blu", "magenta", "bianco"});
    if (m_settings.ownColor) {
        const QString name = lc_acad::colorName(m_settings.color);
        if (m_color->findText(name) < 0) m_color->addItem(name);
        m_color->setCurrentIndex(m_color->findText(name));
    }
    m_color->addItem(tr("Altri colori..."));
    m_angle->setValue(m_settings.angle);
    m_scale->setValue(m_settings.scale);
    m_angle->setEnabled(!solid);
    m_scale->setEnabled(!solid);
    const auto found = m_patterns->findItems(m_settings.pattern, Qt::MatchFixedString);
    m_patterns->setCurrentItem(found.isEmpty() ? nullptr : found.first());
    if (!found.isEmpty()) {
        QTimer::singleShot(0, m_patterns, [this]() {
            if (m_patterns->currentItem() != nullptr) m_patterns->scrollToItem(m_patterns->currentItem(), QAbstractItemView::PositionAtTop);
        });
    }
}

void LC_AcadHatchTab::save() const {
    LC_SET_ONE(GROUP, "Pattern", m_settings.pattern);
    LC_SET_ONE(GROUP, "Angle", QString::number(m_settings.angle, 'g', 12));
    LC_SET_ONE(GROUP, "Scale", QString::number(m_settings.scale, 'g', 12));
    LC_SET_ONE(GROUP, "Color", m_settings.ownColor ? lc_acad::colorName(m_settings.color) : QString());
}

void LC_AcadHatchTab::setMode(const int mode) {
    for (int i = 0; i < 3; ++i) m_modes[i]->setChecked(i == mode);
}

void LC_AcadHatchTab::close() {
    if (m_page < 0) return;
    m_ribbon->closeContextPage(m_page);
    m_page = -1;
    deleteLater();
}
