/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#include "lc_acadplotdialog.h"

#include <algorithm>
#include <cmath>
#include <functional>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QGroupBox>
#include <QInputDialog>
#include <QRegularExpression>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPrinter>
#include <QPrinterInfo>
#include <QPushButton>
#include <QRadioButton>
#include <QRubberBand>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSpinBox>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>

#include "lc_graphicviewport.h"
#include "lc_plotstyle.h"
#include "lc_plotters.h"
#include "lc_printviewportrenderer.h"
#include "rs_dialogfactory.h"
#include "rs_dialogfactoryinterface.h"
#include "rs_graphic.h"
#include "rs_graphicview.h"
#include "rs_painter.h"
#include "rs_settings.h"
#include "rs_units.h"

namespace {
const QString GROUP = QStringLiteral("AcadPlot");
const QString PDF_NAME = QStringLiteral("DWG To PDF");

struct Paper {
    const char* name;
    double w, h;
};
constexpr Paper ISO[] = {{"ISO A4", 210, 297}, {"ISO A3", 297, 420}, {"ISO A2", 420, 594}, {"ISO A1", 594, 841}, {"ISO A0", 841, 1189}};

/** Attende un clic (o Esc) sulla vista; restituisce il punto in pixel. */
class ClickCatcher : public QObject {
public:
    explicit ClickCatcher(QWidget* target) : m_target(target) {
        // Il disegno puo' stare in un widget figlio: si ascolta tutta l'applicazione.
        qApp->installEventFilter(this);
    }
    ~ClickCatcher() override { qApp->removeEventFilter(this); }
    bool wait(QPoint& point) {
        m_ok = false;
        m_loop.exec();
        point = m_point;
        return m_ok;
    }
    std::function<void(QPoint)> moved;

protected:
    bool eventFilter(QObject* object, QEvent* event) override {
        auto* w = qobject_cast<QWidget*>(object);
        const bool ours = w != nullptr && (w == m_target || m_target->isAncestorOf(w));
        switch (event->type()) {
            case QEvent::MouseButtonPress:
                if (!ours) return w != nullptr && w->window() == m_target->window();
                if (static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
                    m_point = w->mapTo(m_target, static_cast<QMouseEvent*>(event)->position().toPoint());
                    m_ok = true;
                    m_loop.quit();
                }
                return true;
            case QEvent::MouseButtonRelease:
            case QEvent::MouseButtonDblClick:
                return w != nullptr && w->window() == m_target->window();
            case QEvent::MouseMove:
                if (ours && moved) moved(w->mapTo(m_target, static_cast<QMouseEvent*>(event)->position().toPoint()));
                return false;
            case QEvent::ShortcutOverride:
            case QEvent::KeyPress:
                if (static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
                    if (event->type() == QEvent::KeyPress) m_loop.quit();
                    event->accept();
                    return true;
                }
                return false;
            case QEvent::Close:
                if (w == m_target->window()) m_loop.quit();
                return false;
            default:
                return false;
        }
    }

private:
    QWidget* m_target;
    QEventLoop m_loop;
    QPoint m_point;
    bool m_ok = false;
};

/** Anteprima: il foglio come uscira', con zoom della rotella e trascinamento. */
class PreviewDialog : public QDialog {
public:
    PreviewDialog(RS_Graphic& graphic, const LC_PlotSetup& setup, QWidget* parent) : QDialog(parent), m_graphic(graphic), m_setup(setup) {
        setWindowTitle(LC_AcadPlotDialog::tr("Anteprima di stampa"));
        setWindowFlag(Qt::WindowMaximizeButtonHint, true);
        auto* column = new QVBoxLayout(this);
        column->setContentsMargins(0, 0, 0, 0);
        m_area = new QScrollArea(this);
        m_area->setAlignment(Qt::AlignCenter);
        m_area->setStyleSheet("QScrollArea { background-color: #808080; }");
        m_page = new QLabel(m_area);
        m_area->setWidget(m_page);
        m_area->viewport()->installEventFilter(this);
        m_page->installEventFilter(this);
        column->addWidget(m_area, 1);
        auto* buttons = new QDialogButtonBox(this);
        buttons->setContentsMargins(8, 4, 8, 8);
        QPushButton* print = buttons->addButton(LC_AcadPlotDialog::tr("Stampa"), QDialogButtonBox::AcceptRole);
        buttons->addButton(LC_AcadPlotDialog::tr("Chiudi anteprima"), QDialogButtonBox::RejectRole);
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        print->setDefault(true);
        column->addWidget(buttons);
        resize(parent->window()->size() * 0.92);
    }

protected:
    void showEvent(QShowEvent* e) override {
        QDialog::showEvent(e);
        if (m_dots > 0.0) return;
        QTimer::singleShot(0, this, [this]() {
            const QSizeF s = m_setup.sheet();
            m_dots = m_fit = std::min((m_area->viewport()->width() - 24) / s.width(), (m_area->viewport()->height() - 24) / s.height());
            redraw();
        });
    }
    bool eventFilter(QObject* o, QEvent* e) override {
        if (e->type() == QEvent::Wheel) {
            const auto* w = static_cast<QWheelEvent*>(e);
            const QSizeF s = m_setup.sheet();
            // Oltre questa grandezza l'immagine occuperebbe troppa memoria.
            const double most = std::sqrt(60.0e6 / (s.width() * s.height()));
            const double next = std::clamp(m_dots * std::pow(1.25, w->angleDelta().y() / 120.0), m_fit, std::max(most, m_fit));
            const QPointF p = m_page->mapFromGlobal(w->globalPosition());
            const QPoint v = m_area->viewport()->mapFromGlobal(w->globalPosition().toPoint());
            const double k = next / m_dots;
            m_dots = next;
            redraw();
            m_area->horizontalScrollBar()->setValue(int(p.x() * k) - v.x());
            m_area->verticalScrollBar()->setValue(int(p.y() * k) - v.y());
            return true;
        }
        if (o == m_page && e->type() == QEvent::MouseButtonPress) {
            m_from = static_cast<QMouseEvent*>(e)->globalPosition().toPoint();
        } else if (o == m_page && e->type() == QEvent::MouseMove && static_cast<QMouseEvent*>(e)->buttons() != Qt::NoButton) {
            const QPoint now = static_cast<QMouseEvent*>(e)->globalPosition().toPoint();
            m_area->horizontalScrollBar()->setValue(m_area->horizontalScrollBar()->value() - now.x() + m_from.x());
            m_area->verticalScrollBar()->setValue(m_area->verticalScrollBar()->value() - now.y() + m_from.y());
            m_from = now;
        }
        return QDialog::eventFilter(o, e);
    }

private:
    void redraw() {
        const QSizeF s = m_setup.sheet();
        QImage image(std::max(1, int(s.width() * m_dots)), std::max(1, int(s.height() * m_dots)), QImage::Format_RGB32);
        image.fill(Qt::white);
        QApplication::setOverrideCursor(Qt::WaitCursor);
        LC_AcadPlotDialog::render(m_graphic, image, m_setup, nullptr);
        QApplication::restoreOverrideCursor();
        m_page->setPixmap(QPixmap::fromImage(image));
        m_page->resize(image.size());
    }
    RS_Graphic& m_graphic;
    LC_PlotSetup m_setup;
    QScrollArea* m_area;
    QLabel* m_page;
    double m_dots = 0.0, m_fit = 1.0;  // pixel per millimetro
    QPoint m_from;
};

QDoubleSpinBox* number(QWidget* parent, const double lo, const double hi, const int decimals) {
    auto* s = new QDoubleSpinBox(parent);
    s->setLocale(QLocale::c());
    s->setRange(lo, hi);
    s->setDecimals(decimals);
    s->setButtonSymbols(QAbstractSpinBox::NoButtons);
    s->setKeyboardTracking(false);
    return s;
}
}

bool LC_AcadPlotDialog::render(RS_Graphic& graphic, QPaintDevice& device, const LC_PlotSetup& setup, QPrinter* printer) {
    RS_Painter painter(&device);
    if (!painter.isActive()) return false;
    const QSizeF sheet = setup.sheet();
    const double width = device.width(), height = device.height();
    // Per la stampante valgono i suoi pixel per millimetro, per l'immagine quelli del foglio.
    const double fx = printer != nullptr ? printer->logicalDpiX() / 25.4 : width / sheet.width();
    const double fy = printer != nullptr ? printer->logicalDpiY() / 25.4 : height / sheet.height();
    if (setup.upsideDown) {
        painter.translate(width, height);
        painter.rotate(180.0);
    }
    const double left = (setup.margins.left() + setup.offset.x) * fx;
    const double bottom = (setup.margins.bottom() + setup.offset.y) * fy;
    const QRectF printable(setup.margins.left() * fx, setup.margins.top() * fy,
                           width - (setup.margins.left() + setup.margins.right()) * fx,
                           height - (setup.margins.top() + setup.margins.bottom()) * fy);
    const double w = (setup.hi.x - setup.lo.x) * setup.scale * fx, h = (setup.hi.y - setup.lo.y) * setup.scale * fy;
    painter.QPainter::setClipRect(QRectF(left, height - bottom - h, w, h).adjusted(-1, -1, 1, 1).intersected(printable));

    LC_GraphicViewport viewport;
    viewport.setDocument(&graphic);
    viewport.setBorders(0, 0, 0, 0);
    viewport.setSize(int(width), int(height));
    LC_PrintViewportRenderer renderer(&viewport, &painter);
    viewport.loadSettings();
    renderer.loadSettings();
    renderer.setLineWidthScaling(setup.scaleLineWidths);
    renderer.setPlotLineWidths(setup.lineWidths);
    if (!setup.plotStyle.isEmpty()) renderer.setPlotStyle(LC_PlotStyle::load(setup.plotStyle));
    renderer.setPaperScale(setup.scale / RS_Units::getFactorToMM(graphic.getUnit()));
    const double factor = (fx + fy) / 2.0 * setup.scale;
    viewport.justSetOffsetAndFactor(left - setup.lo.x * factor, bottom - setup.lo.y * factor, factor);
    painter.setViewPort(&viewport);
    renderer.render();
    return true;
}

LC_AcadPlotDialog::LC_AcadPlotDialog(QWidget* parent, RS_GraphicView* view, const QString& fileName, const bool pageOnly)
    : QDialog(parent), m_view(view), m_graphic(view->getGraphic()), m_fileName(fileName), m_pageOnly(pageOnly) {
    const QString folder = fileName.isEmpty() ? QString() : QFileInfo(fileName).absolutePath();
    if (!folder.isEmpty()) {
        LC_PlotStyle::addFolder(folder);
        LC_PlotStyle::addFolder(QDir(folder).filePath("PlotCfgs"));
    }
    const std::uint32_t shown = m_graphic->shownLayoutHandle();
    m_layout = shown != 0;
    const LC_Layout* layout = m_layout ? m_graphic->findLayout(shown) : nullptr;
    setWindowTitle((pageOnly ? tr("Imposta pagina - %1") : tr("Stampa - %1")).arg(layout != nullptr ? QString::fromStdString(layout->name) : tr("Modello")));

    auto* columns = new QHBoxLayout();
    auto* left = new QVBoxLayout();
    auto* right = new QVBoxLayout();
    columns->addLayout(left, 3);
    columns->addLayout(right, 2);
    auto* outer = new QVBoxLayout(this);
    outer->addLayout(columns);

    auto* g = new QGroupBox(tr("Impostazione di pagina"), this);
    auto* grid = new QGridLayout(g);
    m_setup = new QComboBox(g);
    m_setup->addItems({tr("<Nessuna>"), tr("<Stampa precedente>")});
    grid->addWidget(new QLabel(tr("Nome:"), g), 0, 0);
    grid->addWidget(m_setup, 0, 1);
    grid->setColumnStretch(1, 1);
    left->addWidget(g);

    g = new QGroupBox(tr("Stampante/plotter"), this);
    grid = new QGridLayout(g);
    m_printer = new QComboBox(g);
    m_printer->addItem(PDF_NAME, QString());
    // I plotter PDF dell'utente con i suoi formati di foglio.
    for (const lc_acad::Plotter& plotter : lc_acad::pdfPlotters(folder)) m_printer->addItem(plotter.file, QString("pc3:" + plotter.file));
    for (const QString& name : QPrinterInfo::availablePrinterNames()) m_printer->addItem(name, name);
    m_plotter = new QLabel(g);
    m_where = new QLabel(g);
    m_note = new QLabel(g);
    m_note->setWordWrap(true);
    m_sheet = new QLabel(g);
    m_sheet->setFixedSize(110, 110);
    grid->addWidget(new QLabel(tr("Nome:"), g), 0, 0);
    grid->addWidget(m_printer, 0, 1, 1, 2);
    grid->addWidget(new QLabel(tr("Plotter:"), g), 1, 0);
    grid->addWidget(m_plotter, 1, 1);
    grid->addWidget(new QLabel(tr("Percorso:"), g), 2, 0);
    grid->addWidget(m_where, 2, 1);
    grid->addWidget(m_note, 3, 0, 1, 2);
    grid->addWidget(m_sheet, 1, 2, 3, 1);
    grid->setColumnStretch(1, 1);
    grid->setRowStretch(3, 1);
    left->addWidget(g);

    auto* pair = new QHBoxLayout();
    g = new QGroupBox(tr("Dimensioni foglio"), this);
    grid = new QGridLayout(g);
    m_paper = new QComboBox(g);
    grid->addWidget(m_paper, 0, 0);
    pair->addWidget(g, 3);
    g = new QGroupBox(tr("Numero di copie"), this);
    grid = new QGridLayout(g);
    m_copies = new QSpinBox(g);
    m_copies->setRange(1, 99);
    grid->addWidget(m_copies, 0, 0);
    pair->addWidget(g, 1);
    left->addLayout(pair);

    pair = new QHBoxLayout();
    auto* half = new QVBoxLayout();
    g = new QGroupBox(tr("Area di stampa"), this);
    grid = new QGridLayout(g);
    m_area = new QComboBox(g);
    if (m_layout) m_area->addItem(tr("Layout"), "layout");
    m_area->addItem(tr("Estensioni"), "extents");
    m_area->addItem(tr("Finestra"), "window");
    m_area->addItem(tr("Schermo"), "display");
    if (!m_layout) m_area->setCurrentIndex(2);
    m_window = new QPushButton(tr("Finestra<"), g);
    m_window->setAutoDefault(false);
    grid->addWidget(new QLabel(tr("Elementi da:"), g), 0, 0);
    grid->addWidget(m_area, 1, 0);
    grid->addWidget(m_window, 1, 1);
    half->addWidget(g);
    g = new QGroupBox(tr("Offset di stampa (origine sull'area stampabile)"), this);
    grid = new QGridLayout(g);
    m_offX = number(g, -5000, 5000, 2);
    m_offY = number(g, -5000, 5000, 2);
    m_center = new QCheckBox(tr("Stampa centrata"), g);
    grid->addWidget(new QLabel("X:", g), 0, 0);
    grid->addWidget(m_offX, 0, 1);
    grid->addWidget(new QLabel("mm", g), 0, 2);
    grid->addWidget(m_center, 0, 3);
    grid->addWidget(new QLabel("Y:", g), 1, 0);
    grid->addWidget(m_offY, 1, 1);
    grid->addWidget(new QLabel("mm", g), 1, 2);
    half->addWidget(g);
    pair->addLayout(half, 1);

    g = new QGroupBox(tr("Scala di stampa"), this);
    grid = new QGridLayout(g);
    m_fit = new QCheckBox(tr("Adatta al foglio"), g);
    m_scale = new QComboBox(g);
    m_scale->addItem(tr("Personalizzato"), 0.0);
    for (const double n : {1., 2., 5., 10., 20., 25., 50., 75., 100., 200., 250., 500., 1000., 2000., 5000., 10000.}) {
        m_scale->addItem(QStringLiteral("1:%1").arg(n), n);
    }
    // Disegni in metri: 1 mm = 0.1 unita' e' la scala 1:100.
    const double toMm = RS_Units::getFactorToMM(m_graphic->getUnit());
    if (m_graphic->getUnit() == RS2::Meter || m_graphic->getUnit() == RS2::Centimeter) {
        for (const double n : {1., 5., 10., 20., 25., 50., 75., 100., 200., 250., 500., 1000., 2000., 5000., 10000.}) {
            m_scale->addItem(m_graphic->getUnit() == RS2::Meter ? tr("1:%1 (disegno in metri)").arg(n) : tr("1:%1 (disegno in cm)").arg(n), n / toMm);
        }
    }
    m_mm = number(g, 0.0001, 1.0e7, 4);
    m_mm->setValue(1.0);
    m_units = number(g, 1.0e-7, 1.0e9, 6);
    m_units->setValue(1.0);
    m_scaleWidths = new QCheckBox(tr("Scala spessori linea"), g);
    grid->addWidget(m_fit, 0, 0, 1, 3);
    grid->addWidget(new QLabel(tr("Scala:"), g), 1, 0);
    grid->addWidget(m_scale, 1, 1, 1, 2);
    grid->addWidget(m_mm, 2, 1);
    grid->addWidget(new QLabel("mm  =", g), 2, 2);
    grid->addWidget(m_units, 3, 1);
    grid->addWidget(new QLabel(tr("unità"), g), 3, 2);
    grid->addWidget(m_scaleWidths, 4, 1, 1, 2);
    grid->setRowStretch(5, 1);
    pair->addWidget(g, 1);
    left->addLayout(pair);
    left->addStretch(1);

    g = new QGroupBox(tr("Tabella stili di stampa (ass. penne)"), this);
    grid = new QGridLayout(g);
    m_style = new QComboBox(g);
    m_style->addItem(tr("Nessuna"), QString());
    for (const QString& name : LC_PlotStyle::names()) m_style->addItem(name, name);
    grid->addWidget(m_style, 0, 0);
    right->addWidget(g);

    g = new QGroupBox(tr("Opzioni di stampa"), this);
    grid = new QGridLayout(g);
    m_widths = new QCheckBox(tr("Stampa spessori linea oggetto"), g);
    m_widths->setChecked(true);
    m_useStyle = new QCheckBox(tr("Stampa con stili di stampa"), g);
    m_useStyle->setChecked(true);
    grid->addWidget(m_widths, 0, 0);
    grid->addWidget(m_useStyle, 1, 0);
    right->addWidget(g);

    g = new QGroupBox(tr("Orientamento del disegno"), this);
    grid = new QGridLayout(g);
    m_portrait = new QRadioButton(tr("Verticale"), g);
    m_landscape = new QRadioButton(tr("Orizzontale"), g);
    m_landscape->setChecked(true);
    m_upside = new QCheckBox(tr("Stampa capovolta"), g);
    grid->addWidget(m_portrait, 0, 0);
    grid->addWidget(m_landscape, 1, 0);
    grid->addWidget(m_upside, 2, 0);
    right->addWidget(g);
    right->addStretch(1);

    auto* row = new QHBoxLayout();
    auto* previewButton = new QPushButton(tr("Anteprima..."), this);
    previewButton->setAutoDefault(false);
    m_ok = new QPushButton(tr("OK"), this);
    auto* toLayout = new QPushButton(tr("Applica al layout"), this);
    toLayout->setAutoDefault(false);
    toLayout->setToolTip(tr("Salva queste impostazioni nel layout, senza stampare"));
    toLayout->setVisible(m_layout && !pageOnly);
    connect(toLayout, &QPushButton::clicked, this, [this]() { applyToLayout(); });
    if (pageOnly) {
        m_copies->parentWidget()->hide();
        m_setup->parentWidget()->hide();
    }
    m_ok->setDefault(true);
    auto* cancel = new QPushButton(tr("Annulla"), this);
    cancel->setAutoDefault(false);
    row->addWidget(previewButton);
    row->addStretch(1);
    row->addWidget(toLayout);
    row->addWidget(m_ok);
    row->addWidget(cancel);
    outer->addLayout(row);
    connect(previewButton, &QPushButton::clicked, this, [this]() { if (preview()) accept(); });
    connect(m_ok, &QPushButton::clicked, this, [this]() {
        if (m_pageOnly) {
            applyToLayout();
            accept();
        } else if (print()) {
            accept();
        }
    });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_window, &QPushButton::clicked, this, [this]() { done(PickWindow); });

    connect(m_setup, &QComboBox::activated, this, [this](const int i) { if (i == 1) restore(); update(); });
    connect(m_printer, &QComboBox::activated, this, [this]() { fillPapers(); update(); });
    connect(m_area, &QComboBox::activated, this, [this]() {
        if (m_area->currentData() == "window" && !m_windowLo.valid) done(PickWindow);
        else update();
    });
    connect(m_style, &QComboBox::activated, this, [this]() { update(); });
    connect(m_paper, &QComboBox::activated, this, [this]() {
        if (m_paper->currentData(Qt::UserRole + 2).toBool()) pickCustomPaper();
        // Un formato che nasce orizzontale o verticale porta con se' l'orientamento.
        else if (const QVariant wide = m_paper->currentData(Qt::UserRole + 3); wide.isValid()) (wide.toBool() ? m_landscape : m_portrait)->setChecked(true);
        update();
    });
    connect(m_scale, &QComboBox::activated, this, [this]() {
        if (const double n = m_scale->currentData().toDouble(); n > 0.0) {
            const QSignalBlocker b1(m_mm), b2(m_units);
            m_mm->setValue(1.0);
            m_units->setValue(n);
        }
        update();
    });
    for (QDoubleSpinBox* s : {m_mm, m_units}) {
        connect(s, &QDoubleSpinBox::valueChanged, this, [this]() {
            if (!m_updating) m_scale->setCurrentIndex(0);
            update();
        });
    }
    for (QDoubleSpinBox* s : {m_offX, m_offY}) connect(s, &QDoubleSpinBox::valueChanged, this, [this]() { update(); });
    for (QAbstractButton* b : std::initializer_list<QAbstractButton*>{m_fit, m_center, m_widths, m_useStyle, m_scaleWidths, m_upside, m_landscape}) {
        connect(b, &QAbstractButton::toggled, this, [this]() { update(); });
    }

    fillPapers();
    if (layout != nullptr) {
        loadLayout();
    } else {
        m_fit->setChecked(true);
        m_center->setChecked(true);
    }
    update();
}

void LC_AcadPlotDialog::fillPapers() {
    const QSizeF before = m_paper->currentData().toSizeF();
    m_paper->clear();
    const QString name = printerName();
    const QPrinterInfo info = name.isEmpty() ? QPrinterInfo() : QPrinterInfo::printerInfo(name);
    if (!info.isNull()) {
        for (const QPageSize& s : info.supportedPageSizes()) {
            QSizeF mm = s.size(QPageSize::Millimeter);
            if (mm.width() > mm.height()) mm.transpose();
            m_paper->addItem(QStringLiteral("%1 (%2 x %3 mm)").arg(s.name()).arg(std::round(mm.width())).arg(std::round(mm.height())), mm);
        }
    }
    for (const lc_acad::Plotter& plotter : lc_acad::pdfPlotters(m_fileName.isEmpty() ? QString() : QFileInfo(m_fileName).absolutePath())) {
        if (plotter.file != plotterFile()) continue;
        for (const lc_acad::Sheet& sheet : plotter.sheets) {
            const bool wide = sheet.size.width() > sheet.size.height();
            m_paper->addItem(sheet.label, wide ? sheet.size.transposed() : sheet.size);
            m_paper->setItemData(m_paper->count() - 1, sheet.name, Qt::UserRole + 1);
            m_paper->setItemData(m_paper->count() - 1, wide, Qt::UserRole + 3);
        }
    }
    if (m_paper->count() == 0) {
        for (const Paper& p : ISO) m_paper->addItem(QStringLiteral("%1 (%2 x %3 mm)").arg(QLatin1String(p.name)).arg(p.w).arg(p.h), QSizeF(p.w, p.h));
    }
    if (info.isNull()) {
        // Formati scritti dall'utente, per le tavole allungate.
        for (const QString& text : LC_GET_ONE_STR(GROUP, "CustomPapers", "").split(';', Qt::SkipEmptyParts)) {
            const double w = text.section('x', 0, 0).toDouble(), h = text.section('x', 1).toDouble();
            if (w < 10.0 || h < 10.0) continue;
            m_paper->addItem(lc_acad::sheetName(w, h), QSizeF(std::min(w, h), std::max(w, h)));
            m_paper->setItemData(m_paper->count() - 1, w > h, Qt::UserRole + 3);
        }
        m_paper->addItem(tr("Formato personalizzato..."), QSizeF(210, 297));
        m_paper->setItemData(m_paper->count() - 1, true, Qt::UserRole + 2);
    }
    int best = 0;
    for (int i = 0; i < m_paper->count(); ++i) {
        const QSizeF s = m_paper->itemData(i).toSizeF();
        const QSizeF want = before.isEmpty() ? QSizeF(210, 297) : before;
        if (!m_paper->itemData(i, Qt::UserRole + 2).toBool() && best == 0 &&
            std::abs(s.width() - want.width()) < 1.5 && std::abs(s.height() - want.height()) < 1.5) best = i;
    }
    m_paper->setCurrentIndex(best);
    m_plotter->setText(name.isEmpty() ? (plotterFile().isEmpty() ? tr("File PDF") : tr("File PDF - %1 formati").arg(m_paper->count() - 1)) : (info.isNull() ? name : info.makeAndModel()));
    m_where->setText(name.isEmpty() ? tr("File") : (info.isNull() ? QString() : info.location()));
}

QString LC_AcadPlotDialog::printerName() const {
    const QString data = m_printer->currentData().toString();
    return data.startsWith("pc3:") ? QString() : data;
}

QString LC_AcadPlotDialog::plotterFile() const {
    const QString data = m_printer->currentData().toString();
    return data.startsWith("pc3:") ? data.mid(4) : QString();
}

void LC_AcadPlotDialog::pickCustomPaper() {
    bool ok = false;
    const QString text = QInputDialog::getText(this, tr("Formato personalizzato"), tr("Larghezza x altezza in millimetri (es. 630x297):"),
                                               QLineEdit::Normal, QString(), &ok);
    static const QRegularExpression numbers(QStringLiteral("([0-9]+(?:[.,][0-9]+)?)[^0-9.,]+([0-9]+(?:[.,][0-9]+)?)"));
    const QRegularExpressionMatch m = numbers.match(text);
    const double w = m.captured(1).replace(',', '.').toDouble(), h = m.captured(2).replace(',', '.').toDouble();
    if (!ok || w < 10.0 || h < 10.0 || w > 20000.0 || h > 20000.0) {
        m_paper->setCurrentIndex(0);
        return;
    }
    const QString entry = QStringLiteral("%1x%2").arg(w).arg(h);
    QStringList known = LC_GET_ONE_STR(GROUP, "CustomPapers", "").split(';', Qt::SkipEmptyParts);
    known.removeAll(entry);
    known.prepend(entry);
    LC_SET_ONE(GROUP, "CustomPapers", known.mid(0, 20).join(';'));
    const int at = m_paper->count() - 1;
    m_paper->insertItem(at, lc_acad::sheetName(w, h), QSizeF(std::min(w, h), std::max(w, h)));
    m_paper->setItemData(at, w > h, Qt::UserRole + 3);
    m_paper->setCurrentIndex(at);
    (w > h ? m_landscape : m_portrait)->setChecked(true);
}

void LC_AcadPlotDialog::loadLayout() {
    const std::uint32_t shown = m_graphic->shownLayoutHandle();
    const LC_Layout* layout = m_graphic->findLayout(shown);
    if (layout == nullptr) return;
    m_updating = true;
    // Plotter: quello del layout se c'e', altrimenti il PDF.
    const QString config = QString::fromStdString(layout->printerConfig);
    for (int i = 0; i < m_printer->count(); ++i) {
        const QString data = m_printer->itemData(i).toString();
        if ((data == "pc3:" + config || (!data.isEmpty() && data == config) || (i == 0 && config.compare("DWG To PDF.pc3", Qt::CaseInsensitive) == 0))) {
            m_printer->setCurrentIndex(i);
            break;
        }
    }
    fillPapers();
    RS_Vector lo, hi;
    m_graphic->layoutSheetExtents(shown, lo, hi);
    const double w = hi.x - lo.x, h = hi.y - lo.y;
    int found = -1;
    for (int i = m_paper->count() - 1; i >= 0; --i) {
        const QSizeF s = m_paper->itemData(i).toSizeF();
        if (m_paper->itemData(i, Qt::UserRole + 2).toBool()) continue;
        if (std::abs(s.width() - std::min(w, h)) < 1.5 && std::abs(s.height() - std::max(w, h)) < 1.5) found = i;
    }
    if (found < 0) {
        m_paper->insertItem(0, lc_acad::sheetName(w, h), QSizeF(std::min(w, h), std::max(w, h)));
        found = 0;
    }
    m_paper->setCurrentIndex(found);
    m_landscape->setChecked(w >= h);
    m_portrait->setChecked(w < h);
    m_upside->setChecked(layout->plotRotation == 2 || layout->plotRotation == 3);
    const QString area = layout->plotType == 5 ? "layout" : layout->plotType == 1 ? "extents" : layout->plotType == 4 ? "window" : layout->plotType == 0 ? "display" : "layout";
    if (layout->plotType == 4) {
        m_windowLo = RS_Vector(layout->windowMinX, layout->windowMinY);
        m_windowHi = RS_Vector(layout->windowMaxX, layout->windowMaxY);
    }
    if (const int i = m_area->findData(area); i >= 0) m_area->setCurrentIndex(i);
    m_fit->setChecked((layout->plotLayoutFlags & 16) != 0 && layout->scaleType == 0);
    m_center->setChecked((layout->plotLayoutFlags & 4) != 0);
    m_offX->setValue(layout->plotOriginX);
    m_offY->setValue(layout->plotOriginY);
    const double mm = layout->realWorldUnits > 0.0 ? layout->realWorldUnits : 1.0, units = layout->drawingUnits > 0.0 ? layout->drawingUnits : 1.0;
    m_mm->setValue(mm);
    m_units->setValue(units);
    m_scale->setCurrentIndex(0);
    for (int i = 1; i < m_scale->count(); ++i) {
        if (const double n = m_scale->itemData(i).toDouble(); std::abs(n * mm - units) < 1.0e-6 * units) {
            m_scale->setCurrentIndex(i);
            break;
        }
    }
    m_widths->setChecked((layout->plotLayoutFlags & 128) != 0);
    m_useStyle->setChecked((layout->plotLayoutFlags & 32) != 0);
    m_scaleWidths->setChecked((layout->plotLayoutFlags & 64) != 0);
    const QString style = QString::fromStdString(layout->currentStyleSheet);
    if (const int i = m_style->findText(style, Qt::MatchFixedString); i >= 0) {
        m_style->setCurrentIndex(i);
    } else if (!style.isEmpty()) {
        m_style->addItem(tr("%1 (non trovata)").arg(style), style);
        m_style->setCurrentIndex(m_style->count() - 1);
    }
    m_updating = false;
}

void LC_AcadPlotDialog::applyToLayout() {
    const std::uint32_t shown = m_graphic->shownLayoutHandle();
    const LC_PlotSetup s = setup();
    const QSizeF sheet = s.sheet();
    const QString area = m_area->currentData().toString();
    m_graphic->editLayout(shown, [&](LC_Layout& l) {
        // Cambia solo cio' che e' diverso: nomi del plotter e del foglio restano quelli di AutoCAD.
        const bool turned = l.plotRotation == 1 || l.plotRotation == 3;
        const double oldW = turned ? l.paperHeight : l.paperWidth, oldH = turned ? l.paperWidth : l.paperHeight;
        const QString chosen = m_paper->currentData(Qt::UserRole + 1).toString();
        const QString plotter = !plotterFile().isEmpty() ? plotterFile() : printerName().isEmpty() ? PDF_NAME + ".pc3" : printerName();
        const QString known = QString::fromStdString(l.printerConfig);
        // Un plotter del disegno che qui non c'e' e' mostrato come PDF: il suo nome si conserva.
        const bool missing = printerName().isEmpty() && plotterFile().isEmpty() && known.contains("PDF", Qt::CaseInsensitive);
        if (!missing) l.printerConfig = plotter.toStdString();
        const bool samePaper = std::abs(oldW - sheet.width()) < 0.05 && std::abs(oldH - sheet.height()) < 0.05;
        if (!samePaper || l.paperSize.empty()) {
            l.paperWidth = sheet.width();
            l.paperHeight = sheet.height();
            l.plotRotation = 0;
            l.paperSize = (chosen.isEmpty() ? lc_acad::canonicalSheet(sheet.width(), sheet.height()) : chosen).toStdString();
            l.paperImageOriginX = l.paperImageOriginY = 0.0;
        }
        if (!samePaper || !printerName().isEmpty()) {
            l.plotRotation = 0;
            l.paperWidth = sheet.width();
            l.paperHeight = sheet.height();
            l.marginLeft = s.margins.left();
            l.marginRight = s.margins.right();
            l.marginTop = s.margins.top();
            l.marginBottom = s.margins.bottom();
        }
        if (s.upsideDown != (l.plotRotation == 2 || l.plotRotation == 3)) l.plotRotation = (l.plotRotation + 2) % 4;
        l.paperUnits = 1;
        l.plotType = area == "layout" ? 5 : area == "extents" ? 1 : area == "window" ? 4 : 0;
        if (area == "window" && m_windowLo.valid) {
            l.windowMinX = m_windowLo.x;
            l.windowMinY = m_windowLo.y;
            l.windowMaxX = m_windowHi.x;
            l.windowMaxY = m_windowHi.y;
        }
        const bool sheetArea = area == "layout";
        const bool fit = m_fit->isChecked() && !sheetArea, center = m_center->isChecked() && !sheetArea;
        l.plotOriginX = m_offX->value();
        l.plotOriginY = m_offY->value();
        l.realWorldUnits = m_mm->value();
        l.drawingUnits = m_units->value();
        const bool one = std::abs(m_mm->value() - m_units->value()) < 1.0e-9;
        l.scaleType = one && !fit ? 16 : 0;
        l.scaleFactor = m_mm->value() / m_units->value();
        const auto flag = [&l](const int bit, const bool on) { l.plotLayoutFlags = on ? l.plotLayoutFlags | bit : l.plotLayoutFlags & ~bit; };
        flag(4, center);
        flag(16, one || fit);
        flag(32, m_useStyle->isChecked());
        flag(64, m_scaleWidths->isChecked());
        flag(128, m_widths->isChecked());
        l.currentStyleSheet = m_style->currentData().toString().toStdString();
        l.limMinX = -l.marginLeft - l.paperImageOriginX - l.plotOriginX;
        l.limMinY = -l.marginBottom - l.paperImageOriginY - l.plotOriginY;
        l.limMaxX = l.limMinX + sheet.width();
        l.limMaxY = l.limMinY + sheet.height();
    });
    m_view->redraw(RS2::RedrawAll);
    if (RS_DIALOGFACTORY != nullptr) {
        RS_DIALOGFACTORY->commandMessage(tr("Foglio del layout: %1.").arg(lc_acad::sheetName(sheet.width(), sheet.height())));
    }
}

bool LC_AcadPlotDialog::setupPage(QWidget* parent, RS_GraphicView* view, const QString& fileName) {
    if (view == nullptr || view->getGraphic() == nullptr || view->getGraphic()->shownLayoutHandle() == 0) return false;
    LC_AcadPlotDialog dialog(parent, view, fileName, true);
    int result;
    while ((result = dialog.exec()) == PickWindow) {
        const int index = dialog.m_area->findData("window");
        if (dialog.pickWindow()) dialog.m_area->setCurrentIndex(index);
        else if (!dialog.m_windowLo.valid) dialog.m_area->setCurrentIndex(dialog.m_area->findData("layout"));
        dialog.update();
    }
    return result == Accepted;
}

QSizeF LC_AcadPlotDialog::paperSize() const {
    const QSizeF s = m_paper->currentData().toSizeF();
    return s.isEmpty() ? QSizeF(210, 297) : s;
}

QMarginsF LC_AcadPlotDialog::margins() const {
    const QString name = printerName();
    if (name.isEmpty()) {
        // Il layout fatto per un foglio con margini li conserva: il disegno non si sposta.
        const LC_Layout* l = m_layout ? m_graphic->findLayout(m_graphic->shownLayoutHandle()) : nullptr;
        if (l != nullptr) {
            const QSizeF s = paperSize();
            if (std::abs(s.width() - std::min(l->paperWidth, l->paperHeight)) < 0.05 && std::abs(s.height() - std::max(l->paperWidth, l->paperHeight)) < 0.05) {
                return l->plotRotation == 1 || l->plotRotation == 3 ? QMarginsF(l->marginBottom, l->marginLeft, l->marginTop, l->marginRight)
                                                                    : QMarginsF(l->marginLeft, l->marginTop, l->marginRight, l->marginBottom);
            }
        }
        return {0, 0, 0, 0};
    }
    QPrinter printer(QPrinterInfo::printerInfo(name), QPrinter::HighResolution);
    printer.setPageSize(QPageSize(paperSize(), QPageSize::Millimeter, QString(), QPageSize::FuzzyMatch));
    printer.setPageOrientation(m_landscape->isChecked() ? QPageLayout::Landscape : QPageLayout::Portrait);
    QPageLayout layout = printer.pageLayout();
    layout.setUnits(QPageLayout::Millimeter);
    return layout.minimumMargins();
}

bool LC_AcadPlotDialog::areaRect(RS_Vector& lo, RS_Vector& hi) const {
    const QString area = m_area->currentData().toString();
    if (area == "layout") {
        // L'origine del layout e' l'angolo dell'area stampabile; il foglio e' quello scelto qui.
        const LC_Layout* l = m_graphic->findLayout(m_graphic->shownLayoutHandle());
        const QMarginsF m = margins();
        const QSizeF sheet = m_landscape->isChecked() ? paperSize().transposed() : paperSize();
        lo = l != nullptr ? RS_Vector(-l->paperImageOriginX, -l->paperImageOriginY) : RS_Vector(0.0, 0.0);
        hi = lo + RS_Vector(sheet.width() - m.left() - m.right(), sheet.height() - m.top() - m.bottom());
    } else if (area == "window" && m_windowLo.valid) {
        lo = m_windowLo;
        hi = m_windowHi;
    } else if (area == "display") {
        const LC_GraphicViewport* v = m_view->getViewPort();
        const RS_Vector a = v->toWorldFromUi(0, 0), b = v->toWorldFromUi(v->getWidth(), v->getHeight());
        lo = RS_Vector::minimum(a, b);
        hi = RS_Vector::maximum(a, b);
    } else {
        m_graphic->calculateBorders();
        lo = m_graphic->getMin();
        hi = m_graphic->getMax();
    }
    return lo.valid && hi.valid && hi.x - lo.x > 1.0e-9 && hi.y - lo.y > 1.0e-9;
}

LC_PlotSetup LC_AcadPlotDialog::setup() const {
    LC_PlotSetup s;
    s.printer = printerName();
    s.paper = paperSize();
    s.landscape = m_landscape->isChecked();
    s.upsideDown = m_upside->isChecked();
    s.margins = margins();
    areaRect(s.lo, s.hi);
    s.plotStyle = m_useStyle->isChecked() ? m_style->currentData().toString() : QString();
    s.lineWidths = m_widths->isChecked();
    s.scaleLineWidths = m_scaleWidths->isChecked();
    const QSizeF sheet = s.sheet();
    const double w = sheet.width() - s.margins.left() - s.margins.right(), h = sheet.height() - s.margins.top() - s.margins.bottom();
    const bool layout = m_area->currentData() == "layout";
    s.scale = m_fit->isChecked() && !layout ? std::min(w / (s.hi.x - s.lo.x), h / (s.hi.y - s.lo.y)) : m_mm->value() / m_units->value();
    s.offset = m_center->isChecked() && !layout
        ? RS_Vector((w - (s.hi.x - s.lo.x) * s.scale) / 2.0, (h - (s.hi.y - s.lo.y) * s.scale) / 2.0)
        : RS_Vector(m_offX->value(), m_offY->value());
    return s;
}

void LC_AcadPlotDialog::update() {
    if (m_updating) return;
    m_updating = true;
    RS_Vector lo, hi;
    const bool ok = areaRect(lo, hi);
    const bool layout = m_area->currentData() == "layout";
    m_window->setVisible(m_area->currentData() == "window");
    m_fit->setEnabled(!layout);
    m_center->setEnabled(!layout);
    const bool fit = m_fit->isChecked() && !layout, center = m_center->isChecked() && !layout;
    m_scale->setEnabled(!fit);
    m_mm->setEnabled(!fit);
    m_units->setEnabled(!fit);
    m_offX->setEnabled(!center);
    m_offY->setEnabled(!center);
    m_style->setEnabled(m_useStyle->isChecked());
    m_ok->setEnabled(ok);
    if (ok) {
        const LC_PlotSetup s = setup();
        if (fit) {
            m_scale->setCurrentIndex(0);
            m_mm->setValue(1.0);
            m_units->setValue(1.0 / s.scale);
        }
        if (center) {
            m_offX->setValue(s.offset.x);
            m_offY->setValue(s.offset.y);
        }
        drawSheet(s);
    }
    m_updating = false;
}

void LC_AcadPlotDialog::drawSheet(const LC_PlotSetup& s) {
    // Foglio, area stampata tratteggiata; rosso il lato che esce dall'area stampabile.
    const qreal ratio = 2.0;
    QPixmap pm(m_sheet->size() * ratio);
    pm.setDevicePixelRatio(ratio);
    pm.fill(QColor(0x22, 0x29, 0x33));
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QSizeF sheet = s.sheet();
    const double k = std::min((m_sheet->width() - 30) / sheet.width(), (m_sheet->height() - 30) / sheet.height());
    const QRectF page((m_sheet->width() - sheet.width() * k) / 2.0 - 5, (m_sheet->height() - sheet.height() * k) / 2.0 + 6, sheet.width() * k, sheet.height() * k);
    p.fillRect(page, Qt::white);
    const double x = s.margins.left() + s.offset.x, y = s.margins.bottom() + s.offset.y;
    const double w = (s.hi.x - s.lo.x) * s.scale, h = (s.hi.y - s.lo.y) * s.scale;
    const QRectF area(page.left() + x * k, page.bottom() - (y + h) * k, w * k, h * k);
    p.fillRect(area.intersected(page), QBrush(QColor(0x60, 0x68, 0x74), Qt::BDiagPattern));
    p.setPen(QPen(Qt::red, 2.0));
    const double eps = 0.05;
    if (x < s.margins.left() - eps) p.drawLine(page.topLeft(), page.bottomLeft());
    if (y < s.margins.bottom() - eps) p.drawLine(page.bottomLeft(), page.bottomRight());
    if (x + w > sheet.width() - s.margins.right() + eps) p.drawLine(page.topRight(), page.bottomRight());
    if (y + h > sheet.height() - s.margins.top() + eps) p.drawLine(page.topLeft(), page.topRight());
    p.setPen(QColor(0xe8, 0xea, 0xee));
    QFont f = p.font();
    f.setPixelSize(10);
    p.setFont(f);
    p.drawText(QRectF(0, 1, m_sheet->width(), 13), Qt::AlignCenter, tr("%1 mm").arg(std::round(sheet.width())));
    p.save();
    p.translate(m_sheet->width() - 1, m_sheet->height() / 2.0);
    p.rotate(90);
    p.drawText(QRectF(-60, 0, 120, 13), Qt::AlignCenter, tr("%1 mm").arg(std::round(sheet.height())));
    p.restore();
    p.end();
    m_sheet->setPixmap(pm);
}

bool LC_AcadPlotDialog::print() {
    const LC_PlotSetup s = setup();
    QPrinter printer(QPrinter::HighResolution);
    QString file;
    if (s.printer.isEmpty()) {
        QString name = m_fileName.isEmpty() ? tr("Disegno1") : QFileInfo(m_fileName).completeBaseName();
        if (m_layout) {
            if (const LC_Layout* layout = m_graphic->findLayout(m_graphic->shownLayoutHandle())) name += "-" + QString::fromStdString(layout->name);
        }
        const QString folder = m_fileName.isEmpty() ? LC_GET_ONE_STR(GROUP, "Folder", QDir::homePath()) : QFileInfo(m_fileName).absolutePath();
        file = qEnvironmentVariable("ALCOCAD_PLOTFILE");  // solo per le prove automatiche
        if (file.isEmpty()) {
            file = QFileDialog::getSaveFileName(this, tr("Sfoglia file di stampa"), QDir(folder).filePath(name + ".pdf"), tr("File PDF (*.pdf)"));
        }
        if (file.isEmpty()) return false;
        if (!file.endsWith(".pdf", Qt::CaseInsensitive)) file += ".pdf";
        LC_SET_ONE(GROUP, "Folder", QFileInfo(file).absolutePath());
        printer.setOutputFormat(QPrinter::PdfFormat);
        printer.setOutputFileName(file);
        printer.setResolution(600);
    } else {
        printer.setPrinterName(s.printer);
        printer.setCopyCount(m_copies->value());
    }
    printer.setDocName(QFileInfo(m_fileName).completeBaseName());
    printer.setFullPage(true);
    printer.setPageLayout(QPageLayout(QPageSize(s.paper, QPageSize::Millimeter, QString(), s.printer.isEmpty() ? QPageSize::ExactMatch : QPageSize::FuzzyMatch),
                                      s.landscape ? QPageLayout::Landscape : QPageLayout::Portrait, QMarginsF(0, 0, 0, 0), QPageLayout::Millimeter));
    printer.setFullPage(true);
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool done = render(*m_graphic, printer, s, &printer);
    QApplication::restoreOverrideCursor();
    if (!done) {
        QMessageBox::critical(this, tr("Stampa"), file.isEmpty() ? tr("Impossibile avviare la stampa su %1.").arg(s.printer)
                                                                 : tr("Impossibile scrivere il file\n%1\nForse è aperto in un altro programma.").arg(QDir::toNativeSeparators(file)));
        return false;
    }
    save();
    if (RS_DIALOGFACTORY != nullptr) {
        RS_DIALOGFACTORY->commandMessage(file.isEmpty() ? tr("Stampa inviata a %1.").arg(s.printer) : tr("Stampa completata: %1").arg(QDir::toNativeSeparators(file)));
    }
    if (!file.isEmpty() && !qEnvironmentVariableIsSet("ALCOCAD_PLOTFILE")) QDesktopServices::openUrl(QUrl::fromLocalFile(file));
    return true;
}

bool LC_AcadPlotDialog::preview() {
    PreviewDialog dialog(*m_graphic, setup(), this);
    return dialog.exec() == QDialog::Accepted && print();
}

void LC_AcadPlotDialog::save() const {
    LC_SET_ONE(GROUP, "Printer", m_printer->currentText());
    LC_SET_ONE(GROUP, "Paper", m_paper->currentText());
    LC_SET_ONE(GROUP, "Area", m_area->currentData().toString());
    LC_SET_ONE(GROUP, "Style", m_style->currentText());
    LC_SET_ONE(GROUP, "Mm", m_mm->text());
    LC_SET_ONE(GROUP, "Units", m_units->text());
    LC_SET_ONE(GROUP, "ScaleIndex", m_scale->currentIndex());
    LC_SET_ONE(GROUP, "OffX", m_offX->text());
    LC_SET_ONE(GROUP, "OffY", m_offY->text());
    LC_SET_ONE(GROUP, "Fit", m_fit->isChecked());
    LC_SET_ONE(GROUP, "Center", m_center->isChecked());
    LC_SET_ONE(GROUP, "Widths", m_widths->isChecked());
    LC_SET_ONE(GROUP, "UseStyle", m_useStyle->isChecked());
    LC_SET_ONE(GROUP, "ScaleWidths", m_scaleWidths->isChecked());
    LC_SET_ONE(GROUP, "Upside", m_upside->isChecked());
    LC_SET_ONE(GROUP, "Landscape", m_landscape->isChecked());
}

void LC_AcadPlotDialog::restore() {
    m_updating = true;
    const auto pick = [](QComboBox* box, const QString& text) {
        if (const int i = box->findText(text); i >= 0) box->setCurrentIndex(i);
    };
    pick(m_printer, LC_GET_ONE_STR(GROUP, "Printer", PDF_NAME));
    fillPapers();
    pick(m_paper, LC_GET_ONE_STR(GROUP, "Paper", m_paper->currentText()));
    const QString area = LC_GET_ONE_STR(GROUP, "Area", "extents");
    if (const int i = m_area->findData(area); i >= 0 && (area != "window" || m_windowLo.valid)) m_area->setCurrentIndex(i);
    pick(m_style, LC_GET_ONE_STR(GROUP, "Style", m_style->currentText()));
    m_mm->setValue(LC_GET_ONE_STR(GROUP, "Mm", "1").toDouble());
    m_units->setValue(LC_GET_ONE_STR(GROUP, "Units", "1").toDouble());
    m_scale->setCurrentIndex(qBound(0, LC_GET_ONE_INT(GROUP, "ScaleIndex", 0), m_scale->count() - 1));
    m_offX->setValue(LC_GET_ONE_STR(GROUP, "OffX", "0").toDouble());
    m_offY->setValue(LC_GET_ONE_STR(GROUP, "OffY", "0").toDouble());
    m_fit->setChecked(LC_GET_ONE_BOOL(GROUP, "Fit", true));
    m_center->setChecked(LC_GET_ONE_BOOL(GROUP, "Center", true));
    m_widths->setChecked(LC_GET_ONE_BOOL(GROUP, "Widths", true));
    m_useStyle->setChecked(LC_GET_ONE_BOOL(GROUP, "UseStyle", true));
    m_scaleWidths->setChecked(LC_GET_ONE_BOOL(GROUP, "ScaleWidths", false));
    m_upside->setChecked(LC_GET_ONE_BOOL(GROUP, "Upside", false));
    (LC_GET_ONE_BOOL(GROUP, "Landscape", true) ? m_landscape : m_portrait)->setChecked(true);
    m_updating = false;
}

bool LC_AcadPlotDialog::pickWindow() {
    const auto say = [](const QString& text) { if (RS_DIALOGFACTORY != nullptr) RS_DIALOGFACTORY->commandMessage(text); };
    ClickCatcher clicks(m_view);
    QPoint a, b;
    say(tr("Specificare la finestra di stampa. Specificare primo angolo:"));
    if (!clicks.wait(a)) return false;
    QRubberBand band(QRubberBand::Rectangle, m_view);
    clicks.moved = [&](const QPoint p) {
        band.setGeometry(QRect(a, p).normalized());
        band.show();
    };
    say(tr("Specificare angolo opposto:"));
    if (!clicks.wait(b) || (a - b).manhattanLength() < 4) return false;
    const LC_GraphicViewport* v = m_view->getViewPort();
    const RS_Vector p = v->toWorldFromUi(a.x(), a.y()), q = v->toWorldFromUi(b.x(), b.y());
    m_windowLo = RS_Vector::minimum(p, q);
    m_windowHi = RS_Vector::maximum(p, q);
    return true;
}

void LC_AcadPlotDialog::run(QWidget* parent, RS_GraphicView* view, const QString& fileName, const bool pdf, const bool previewNow) {
    if (view == nullptr || view->getGraphic() == nullptr) return;
    LC_AcadPlotDialog dialog(parent, view, fileName);
    if (pdf) {
        if (!dialog.printerName().isEmpty()) dialog.m_printer->setCurrentIndex(0);
    } else if (dialog.m_layout) {
        // Il plotter e il foglio sono quelli del layout.
    } else if (const int i = dialog.m_printer->findText(LC_GET_ONE_STR(GROUP, "Printer", PDF_NAME)); i > 0) {
        dialog.m_printer->setCurrentIndex(i);
    }
    // La tabella penne usata l'ultima volta, se il layout non ne indica una.
    if (dialog.m_style->currentIndex() == 0 && !dialog.m_layout) {
        if (const int i = dialog.m_style->findText(LC_GET_ONE_STR(GROUP, "Style", "")); i > 0) dialog.m_style->setCurrentIndex(i);
    }
    if (!dialog.m_layout) dialog.fillPapers();
    dialog.update();
    if (previewNow) QTimer::singleShot(0, &dialog, [&dialog]() { if (dialog.preview()) dialog.accept(); });
    while (dialog.exec() == PickWindow) {
        const int index = dialog.m_area->findData("window");
        if (dialog.pickWindow()) dialog.m_area->setCurrentIndex(index);
        else if (!dialog.m_windowLo.valid) dialog.m_area->setCurrentIndex(dialog.m_area->findData("extents"));
        dialog.update();
    }
}
