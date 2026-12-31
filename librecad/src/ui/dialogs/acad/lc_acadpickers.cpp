/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#include "lc_acadpickers.h"

#include <functional>

#include <QColorDialog>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

#include "lc_colornumbers.h"
#include "qg_linetypebox.h"

namespace {
QString text(const char* s) { return QCoreApplication::translate("lc_acad", s); }

const char* const COLOR_NAMES[] = {"", "rosso", "giallo", "verde", "ciano", "blu", "magenta", "bianco"};

int indexOf(const RS_Color& color) {
    for (int i = 1; i < 256; ++i) {
        const RS_Color c = LC_ColorNumbers::numberToColor(i);
        if (c.red() == color.red() && c.green() == color.green() && c.blue() == color.blue()) return i;
    }
    return 0;
}

/** Griglia di colori dell'indice; una cella vale il numero dato da numberAt. */
class Palette : public QWidget {
public:
    Palette(int columns, int rows, int cell, std::function<int(int, int)> numberAt, QWidget* parent)
        : QWidget(parent), m_columns(columns), m_rows(rows), m_cell(cell), m_numberAt(std::move(numberAt)) {
        setFixedSize(columns * cell + 1, rows * cell + 1);
        setMouseTracking(true);
    }
    std::function<void(int)> picked;
    std::function<void(int)> hovered;
    int current{0};

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        for (int r = 0; r < m_rows; ++r) {
            for (int c = 0; c < m_columns; ++c) {
                const int n = m_numberAt(c, r);
                const QRect cell(c * m_cell, r * m_cell, m_cell - 1, m_cell - 1);
                p.fillRect(cell, n == 7 ? QColor(Qt::white) : LC_ColorNumbers::numberToColor(n).toQColor());
                if (n == current) {
                    p.setPen(QPen(Qt::white, 2));
                    p.drawRect(cell.adjusted(1, 1, -2, -2));
                    p.setPen(Qt::black);
                    p.drawRect(cell.adjusted(2, 2, -3, -3));
                }
            }
        }
    }
    int at(const QPoint& pos) const {
        const int c = pos.x() / m_cell, r = pos.y() / m_cell;
        return c < 0 || r < 0 || c >= m_columns || r >= m_rows ? 0 : m_numberAt(c, r);
    }
    void mousePressEvent(QMouseEvent* e) override {
        if (const int n = at(e->position().toPoint()); n > 0 && picked) picked(n);
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (const int n = at(e->position().toPoint()); n > 0 && hovered) hovered(n);
    }

private:
    int m_columns, m_rows, m_cell;
    std::function<int(int, int)> m_numberAt;
};
}

QString lc_acad::colorName(const RS_Color& color) {
    if (color.isByLayer()) return text("DaLayer");
    if (color.isByBlock()) return text("DaBlocco");
    const int n = indexOf(color);
    if (n >= 1 && n <= 7) return text(COLOR_NAMES[n]);
    // Il nero di LibreCAD e' il 7 di AutoCAD su fondo chiaro.
    if (n == 0 && color.red() == 0 && color.green() == 0 && color.blue() == 0) return text(COLOR_NAMES[7]);
    if (n > 0) return QString::number(n);
    return QStringLiteral("%1,%2,%3").arg(color.red()).arg(color.green()).arg(color.blue());
}

bool lc_acad::parseColor(const QString& input, RS_Color& color) {
    const QString s = input.trimmed().toLower();
    if (s == "dalayer") { color = RS_Color(RS2::FlagByLayer); return true; }
    if (s == "dablocco") { color = RS_Color(RS2::FlagByBlock); return true; }
    for (int i = 1; i <= 7; ++i) {
        if (s == QLatin1String(COLOR_NAMES[i])) { color = LC_ColorNumbers::numberToColor(i); return true; }
    }
    bool ok = false;
    if (const int n = s.toInt(&ok); ok && n >= 1 && n <= 255) { color = LC_ColorNumbers::numberToColor(n); return true; }
    const QStringList v = s.split(',');
    if (v.size() == 3) {
        int c[3];
        for (int i = 0; i < 3; ++i) {
            c[i] = v[i].trimmed().toInt(&ok);
            if (!ok || c[i] < 0 || c[i] > 255) return false;
        }
        color = RS_Color(c[0], c[1], c[2]);
        return true;
    }
    return false;
}

bool lc_acad::pickColor(QWidget* parent, RS_Color& color, const bool allowByLayer) {
    QDialog dlg(parent);
    dlg.setWindowTitle(text("Seleziona colore"));
    auto* column = new QVBoxLayout(&dlg);
    auto* tabs = new QTabWidget(&dlg);
    column->addWidget(tabs);

    RS_Color chosen = color;
    auto* page = new QWidget(tabs);
    auto* pageLayout = new QVBoxLayout(page);
    pageLayout->addWidget(new QLabel(text("Indice colori di AutoCAD (ACI):"), page));
    // Come nella finestra di AutoCAD: colonne da 10 a 240, toni chiari sopra e sotto.
    auto* main = new Palette(24, 10, 17, [](int c, int r) {
        static const int digit[10] = {8, 6, 4, 2, 0, 1, 3, 5, 7, 9};
        return 10 + c * 10 + digit[r];
    }, page);
    auto* standard = new Palette(9, 1, 22, [](int c, int) { return c + 1; }, page);
    auto* grays = new Palette(6, 1, 22, [](int c, int) { return 250 + c; }, page);
    pageLayout->addWidget(main);
    auto* info = new QLabel(QStringLiteral(" "), page);
    pageLayout->addWidget(info);
    auto* row = new QHBoxLayout();
    row->addWidget(standard);
    row->addStretch(1);
    pageLayout->addLayout(row);
    auto* row2 = new QHBoxLayout();
    row2->addWidget(grays);
    row2->addStretch(1);
    QPushButton* byLayer = nullptr;
    QPushButton* byBlock = nullptr;
    if (allowByLayer) {
        byLayer = new QPushButton(text("DaLayer"), page);
        byBlock = new QPushButton(text("DaBlocco"), page);
        row2->addWidget(byLayer);
        row2->addWidget(byBlock);
    }
    pageLayout->addLayout(row2);
    auto* row3 = new QHBoxLayout();
    row3->addWidget(new QLabel(text("Colore:"), page));
    auto* edit = new QLineEdit(colorName(chosen), page);
    row3->addWidget(edit, 1);
    auto* sample = new QLabel(page);
    sample->setFixedSize(64, 32);
    row3->addWidget(sample);
    pageLayout->addLayout(row3);
    tabs->addTab(page, text("Indice"));

    auto* trueColor = new QColorDialog(chosen.isByLayer() || chosen.isByBlock() ? QColor(Qt::white) : chosen.toQColor(), tabs);
    trueColor->setOptions(QColorDialog::DontUseNativeDialog | QColorDialog::NoButtons);
    trueColor->setWindowFlags(Qt::Widget);
    tabs->addTab(trueColor, text("True Color"));

    bool updating = false;
    const auto show = [&](const RS_Color& c, const bool writeText) {
        chosen = c;
        updating = true;
        const bool plain = !c.isByLayer() && !c.isByBlock();
        const int n = plain ? indexOf(c) : 0;
        for (Palette* p : {main, standard, grays}) {
            p->current = n;
            p->update();
        }
        QPixmap pm(sample->size());
        pm.fill(plain ? (c.toQColor() == QColor(Qt::black) ? QColor(Qt::white) : c.toQColor()) : QColor(0x55, 0x5d, 0x6b));
        sample->setPixmap(pm);
        if (writeText) edit->setText(colorName(c));
        updating = false;
    };
    show(chosen, true);
    for (Palette* p : {main, standard, grays}) {
        p->picked = [&show](const int n) { show(LC_ColorNumbers::numberToColor(n), true); };
        p->hovered = [info](const int n) {
            const RS_Color c = LC_ColorNumbers::numberToColor(n);
            info->setText(text("Indice colori: %1      Rosso, Verde, Blu: %2,%3,%4")
                              .arg(n).arg(c.red()).arg(c.green()).arg(c.blue()));
        };
    }
    if (byLayer != nullptr) {
        QObject::connect(byLayer, &QPushButton::clicked, &dlg, [&show]() { show(RS_Color(RS2::FlagByLayer), true); });
        QObject::connect(byBlock, &QPushButton::clicked, &dlg, [&show]() { show(RS_Color(RS2::FlagByBlock), true); });
    }
    QObject::connect(edit, &QLineEdit::textEdited, &dlg, [&show](const QString& t) {
        RS_Color c;
        if (parseColor(t, c)) show(c, false);
    });
    QObject::connect(trueColor, &QColorDialog::currentColorChanged, &dlg, [&show, tabs](const QColor& c) {
        if (tabs->currentIndex() == 1) show(RS_Color(c), true);
    });
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Cancel)->setText(text("Annulla"));
    column->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return false;
    color = chosen;
    return true;
}

namespace {
/** Finestra con un elenco: la scelta e' la riga corrente. */
int pickFromList(QWidget* parent, const QString& title, const QString& caption,
                 const QList<QPair<QIcon, QString>>& rows, const int current, const QSize& iconSize) {
    QDialog dlg(parent);
    dlg.setWindowTitle(title);
    dlg.resize(380, 360);
    auto* column = new QVBoxLayout(&dlg);
    column->addWidget(new QLabel(caption, &dlg));
    auto* list = new QListWidget(&dlg);
    list->setIconSize(iconSize);
    for (const auto& r : rows) new QListWidgetItem(r.first, r.second, list);
    list->setCurrentRow(current);
    column->addWidget(list, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Cancel)->setText(text("Annulla"));
    column->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(list, &QListWidget::itemDoubleClicked, &dlg, &QDialog::accept);
    return dlg.exec() == QDialog::Accepted ? list->currentRow() : -1;
}
}

bool lc_acad::pickLineType(QWidget* parent, const LC_LineTypeList* list, RS_Pen& pen) {
    // La casella dei tipi di linea conosce gia' quelli del disegno e il loro aspetto.
    QG_LineTypeBox box(false, false);
    box.init(list, false, false);
    box.setLineTypeOf(pen);
    QList<QPair<QIcon, QString>> rows;
    QList<int> index;
    int current = 0;
    for (int i = 0; i < box.count(); ++i) {
        if (box.itemText(i).isEmpty()) continue;
        if (i == box.currentIndex()) current = rows.size();
        rows.append({box.itemIcon(i), box.itemText(i)});
        index << i;
    }
    const int chosen = pickFromList(parent, text("Seleziona tipo di linea"), text("Tipi di linea caricati"), rows,
                                    current, box.iconSize());
    if (chosen < 0) return false;
    box.setCurrentIndex(index[chosen]);
    box.applyLineTypeTo(pen);
    return true;
}

QList<RS2::LineWidth> lc_acad::lineWidths() {
    return {RS2::WidthDefault, RS2::Width00, RS2::Width01, RS2::Width02, RS2::Width03, RS2::Width04, RS2::Width05,
            RS2::Width06, RS2::Width07, RS2::Width08, RS2::Width09, RS2::Width10, RS2::Width11, RS2::Width12,
            RS2::Width13, RS2::Width14, RS2::Width15, RS2::Width16, RS2::Width17, RS2::Width18, RS2::Width19,
            RS2::Width20, RS2::Width21, RS2::Width22, RS2::Width23};
}

QString lc_acad::lineWidthName(const RS2::LineWidth width) {
    switch (width) {
        case RS2::WidthByLayer: return text("DaLayer");
        case RS2::WidthByBlock: return text("DaBlocco");
        case RS2::WidthDefault: return text("Default");
        default: return QString::number(static_cast<int>(width) / 100.0, 'f', 2) + QStringLiteral(" mm");
    }
}

bool lc_acad::pickLineWidth(QWidget* parent, RS2::LineWidth& width) {
    const QList<RS2::LineWidth> widths = lineWidths();
    QList<QPair<QIcon, QString>> rows;
    for (const RS2::LineWidth w : widths) {
        QPixmap pm(80, 16);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.fillRect(QRectF(0, 8 - qMax(1.0, static_cast<int>(w) * 0.035) / 2, 80, qMax(1.0, static_cast<int>(w) * 0.035)),
                   QColor(0xe6, 0xe8, 0xec));
        p.end();
        rows.append({QIcon(pm), lineWidthName(w)});
    }
    const int chosen = pickFromList(parent, text("Spessore di linea"), text("Spessori di linea:"), rows,
                                    qMax(0, int(widths.indexOf(width))), QSize(80, 16));
    if (chosen < 0) return false;
    width = widths[chosen];
    return true;
}
