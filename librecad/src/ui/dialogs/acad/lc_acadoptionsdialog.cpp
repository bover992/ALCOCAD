/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
****************************************************************************/
#include "lc_acadoptionsdialog.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTabWidget>
#include <QVBoxLayout>

#include "lc_plotstyle.h"
#include "lc_plotters.h"
#include "rs_settings.h"

LC_AcadOptionsDialog::LC_AcadOptionsDialog(QWidget* parent) : QDialog(parent), m_tabs(new QTabWidget(this)) {
    setWindowTitle(tr("Opzioni"));
    auto* column = new QVBoxLayout(this);
    column->addWidget(m_tabs, 1);

    QFormLayout* f = page(tr("File"));
    section(f, tr("Modello per i disegni nuovi e per l'avvio"));
    file(f, tr("File di modello (DWT):"), "Paths", "Template", tr("Modelli di disegno (*.dwt *.dwg *.dxf)"), tr("Modello di ALCOCAD (millimetri, Layout1)"));
    section(f, tr("Cartelle"));
    folder(f, tr("Apri:"), "Paths", "Open");
    folder(f, tr("Salva:"), "Paths", "Save");
    folder(f, tr("Libreria di blocchi:"), "Paths", "Library");
    folder(f, tr("Modelli di tratteggio:"), "Paths", "Patterns");
    folder(f, tr("Font:"), "Paths", "Fonts");

    f = page(tr("Visualizzazione"));
    section(f, tr("Colori"));
    color(f, tr("Sfondo dello spazio modello:"), "background", RS_Settings::BACKGROUND);
    color(f, tr("Linee della griglia:"), "gridLines", RS_Settings::COLOR_GRID_LINES);
    color(f, tr("Oggetti selezionati:"), "select", RS_Settings::SELECT);
    section(f, tr("Prestazioni"));
    check(f, tr("Linee e archi uniformi (antialias)"), "Appearance", "Antialiasing", false);
    number(f, tr("Oggetti mostrati nell'anteprima dei comandi:"), "Appearance", "AcadMaxPreview", 5000, 100, 100000, QString());
    section(f, tr("Finestra"));
    check(f, tr("Barre di scorrimento nella finestra di disegno"), "Appearance", "AcadScrollBars", false);

    f = page(tr("Apri e salva"));
    section(f, tr("Avvio"));
    check(f, tr("Riapri i disegni dell'ultima sessione (altrimenti si parte dal modello)"), "Startup", "OpenLastOpenedFiles", false);
    check(f, tr("Cerca gli aggiornamenti all'avvio"), "Startup", "CheckForNewVersions", true);
    section(f, tr("Sicurezza dei file"));
    check(f, tr("Salvataggio automatico"), "Defaults", "AutoBackupDocument", true);
    number(f, tr("Minuti tra i salvataggi:"), "Defaults", "AutoSaveTime", 5, 1, 120, tr(" min"));
    auto* note = new QLabel(tr("I DWG si salvano in formato 2018; a ogni salvataggio la versione precedente resta nel file .bak."), this);
    note->setWordWrap(true);
    f->addRow(note);

    f = page(tr("Stampa"));
    section(f, tr("Impostazioni di stampa di default per il Modello"));
    QStringList plotters{"DWG To PDF"}, styles{QString()};
    for (const lc_acad::Plotter& p : lc_acad::pdfPlotters(QString())) plotters << p.file;
    QStringList styleTexts{tr("Nessuna")};
    for (const QString& s : LC_PlotStyle::names()) {
        styles << s;
        styleTexts << s;
    }
    choice(f, tr("Plotter:"), "AcadPlot", "Printer", plotters, plotters, "DWG To PDF");
    choice(f, tr("Tabella stili di stampa:"), "AcadPlot", "Style", styleTexts, styles, QString());
    note = new QLabel(tr("I layout usano il foglio, il plotter e lo stile salvati nel disegno: si cambiano con il tasto destro sulla scheda, Imposta pagina."), this);
    note->setWordWrap(true);
    f->addRow(note);

    f = page(tr("Preferenze utente"));
    section(f, tr("Disegno"));
    check(f, tr("Griglia spenta nei disegni nuovi"), "Defaults", "GridOffForNewDrawing", false);
    check(f, tr("Inquadra tutto all'apertura"), "CADPreferences", "AutoZoomDrawing", true);
    section(f, tr("Mouse"));
    check(f, tr("Inverti la direzione dello zoom con la rotella"), "Defaults", "InvertZoomDirection", false);

    f = page(tr("Selezione"));
    section(f, tr("Grip e puntamento"));
    number(f, tr("Dimensione dei grip:"), "Appearance", "EntityHandleSize", 9, 2, 15, tr(" px"));
    number(f, tr("Distanza di cattura degli snap a oggetto:"), "Appearance", "AdvSnapEntityCatchRange", 8, 4, 100, tr(" px"));
    check(f, tr("Evidenzia l'oggetto sotto il cursore"), "Appearance", "VisualizeHovering", true);

    auto* row = new QHBoxLayout();
    auto* more = new QPushButton(tr("Altre impostazioni..."), this);
    more->setAutoDefault(false);
    connect(more, &QPushButton::clicked, this, [this]() {
        m_more = true;
        save();
        accept();
    });
    row->addWidget(more);
    row->addStretch(1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Annulla"));
    connect(buttons, &QDialogButtonBox::accepted, this, [this]() {
        save();
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    row->addWidget(buttons);
    column->addLayout(row);
    resize(760, 520);
}

QFormLayout* LC_AcadOptionsDialog::page(const QString& title) {
    auto* w = new QWidget(m_tabs);
    auto* form = new QFormLayout(w);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setVerticalSpacing(8);
    m_tabs->addTab(w, title);
    return form;
}

void LC_AcadOptionsDialog::section(QFormLayout* form, const QString& title) {
    auto* label = new QLabel(title, form->parentWidget());
    QFont bold = label->font();
    bold.setBold(true);
    label->setFont(bold);
    label->setContentsMargins(0, form->rowCount() > 0 ? 10 : 0, 0, 0);
    form->addRow(label);
}

void LC_AcadOptionsDialog::file(QFormLayout* form, const QString& label, const char* group, const char* key, const QString& filter, const QString& none) {
    auto* host = new QWidget(form->parentWidget());
    auto* row = new QHBoxLayout(host);
    row->setContentsMargins(0, 0, 0, 0);
    auto* edit = new QLineEdit(QDir::toNativeSeparators(LC_GET_ONE_STR(group, key, "")), host);
    edit->setPlaceholderText(none);
    edit->setClearButtonEnabled(true);
    auto* browse = new QPushButton(tr("Sfoglia..."), host);
    browse->setAutoDefault(false);
    row->addWidget(edit, 1);
    row->addWidget(browse);
    connect(browse, &QPushButton::clicked, this, [this, edit, filter]() {
        QString start = edit->text();
        if (start.isEmpty()) {
            // La cartella dei modelli di AutoCAD, se c'e'.
            const QDir local(qEnvironmentVariable("LOCALAPPDATA") + "/Autodesk");
            if (!qEnvironmentVariable("LOCALAPPDATA").isEmpty() && local.exists()) {
                for (const QString& app : local.entryList({"AutoCAD*"}, QDir::Dirs, QDir::Name | QDir::Reversed)) {
                    for (const QString& release : QDir(local.filePath(app)).entryList({"R*"}, QDir::Dirs)) {
                        const QDir r(local.filePath(app) + "/" + release);
                        for (const QString& language : r.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                            if (start.isEmpty() && QDir(r.filePath(language) + "/Template").exists()) start = r.filePath(language) + "/Template";
                        }
                    }
                }
            }
            if (start.isEmpty()) start = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        }
        const QString chosen = QFileDialog::getOpenFileName(this, tr("Seleziona file di modello"), start, filter);
        if (!chosen.isEmpty()) edit->setText(QDir::toNativeSeparators(chosen));
    });
    form->addRow(label, host);
    m_savers << [group, key, edit]() { LC_SET_ONE(group, key, QDir::fromNativeSeparators(edit->text().trimmed()));
        // Da qui in poi decide l'utente, non il modello trovato in AutoCAD.
        LC_SET_ONE("ALCOCAD", "TemplateChosen", true);
        LC_SET_ONE("ALCOCAD", "TemplateFromAcad", false);
    };
}

void LC_AcadOptionsDialog::folder(QFormLayout* form, const QString& label, const char* group, const char* key) {
    auto* host = new QWidget(form->parentWidget());
    auto* row = new QHBoxLayout(host);
    row->setContentsMargins(0, 0, 0, 0);
    auto* edit = new QLineEdit(QDir::toNativeSeparators(LC_GET_ONE_STR(group, key, "")), host);
    edit->setPlaceholderText(tr("Predefinita"));
    auto* browse = new QPushButton(tr("Sfoglia..."), host);
    browse->setAutoDefault(false);
    row->addWidget(edit, 1);
    row->addWidget(browse);
    connect(browse, &QPushButton::clicked, this, [this, edit]() {
        const QString chosen = QFileDialog::getExistingDirectory(this, tr("Seleziona cartella"), edit->text());
        if (!chosen.isEmpty()) edit->setText(QDir::toNativeSeparators(chosen));
    });
    form->addRow(label, host);
    m_savers << [group, key, edit, before = edit->text()]() {
        if (edit->text() != before) LC_SET_ONE(group, key, QDir::fromNativeSeparators(edit->text().trimmed()));
    };
}

void LC_AcadOptionsDialog::check(QFormLayout* form, const QString& label, const char* group, const char* key, const bool standard) {
    auto* box = new QCheckBox(label, form->parentWidget());
    box->setChecked(LC_GET_ONE_BOOL(group, key, standard));
    form->addRow(box);
    m_savers << [group, key, box]() { LC_SET_ONE(group, key, box->isChecked()); };
}

void LC_AcadOptionsDialog::number(QFormLayout* form, const QString& label, const char* group, const char* key, const int standard, const int lo, const int hi, const QString& unit) {
    auto* box = new QSpinBox(form->parentWidget());
    box->setRange(lo, hi);
    box->setSuffix(unit);
    box->setValue(LC_GET_ONE_INT(group, key, standard));
    box->setMaximumWidth(140);
    form->addRow(label, box);
    m_savers << [group, key, box]() { LC_SET_ONE(group, key, box->value()); };
}

void LC_AcadOptionsDialog::color(QFormLayout* form, const QString& label, const char* key, const QString& standard) {
    auto* button = new QPushButton(form->parentWidget());
    button->setAutoDefault(false);
    button->setMaximumWidth(140);
    const auto show = [button](const QColor& c) {
        button->setProperty("color", c.name());
        button->setText(c.name().toUpper());
        QPixmap pm(16, 16);
        pm.fill(c);
        button->setIcon(pm);
    };
    show(QColor(LC_GET_ONE_STR("Colors", key, standard)));
    connect(button, &QPushButton::clicked, this, [this, button, show]() {
        const QColor c = QColorDialog::getColor(QColor(button->property("color").toString()), this, tr("Seleziona colore"));
        if (c.isValid()) show(c);
    });
    form->addRow(label, button);
    m_savers << [key, button, before = button->property("color").toString()]() {
        const QString now = button->property("color").toString();
        if (now != before) LC_SET_ONE("Colors", key, now);
    };
}

void LC_AcadOptionsDialog::choice(QFormLayout* form, const QString& label, const char* group, const char* key, const QStringList& texts, const QStringList& values, const QString& standard) {
    auto* box = new QComboBox(form->parentWidget());
    for (int i = 0; i < texts.size(); ++i) box->addItem(texts.at(i), values.value(i));
    const QString now = LC_GET_ONE_STR(group, key, standard);
    int at = box->findData(now);
    if (at < 0 && !now.isEmpty()) {
        box->addItem(now, now);
        at = box->count() - 1;
    }
    box->setCurrentIndex(std::max(0, at));
    form->addRow(label, box);
    m_savers << [group, key, box]() { LC_SET_ONE(group, key, box->currentData().toString()); };
}

void LC_AcadOptionsDialog::save() {
    for (const auto& saver : std::as_const(m_savers)) saver();
    RS_SETTINGS->emitOptionsChanged();
}
