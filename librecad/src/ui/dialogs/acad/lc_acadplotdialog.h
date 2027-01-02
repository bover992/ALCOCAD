/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
** Finestra Stampa come quella di AutoCAD.
**
****************************************************************************/
#ifndef LC_ACADPLOTDIALOG_H
#define LC_ACADPLOTDIALOG_H

#include <QDialog>
#include <QMarginsF>
#include <QRectF>
#include <QSizeF>

#include "rs_vector.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPaintDevice;
class QPrinter;
class QPushButton;
class QRadioButton;
class QSpinBox;
class RS_Graphic;
class RS_GraphicView;

/** Una stampa: tutto quello che serve per mettere il disegno su un foglio. */
struct LC_PlotSetup {
    QString printer;                 ///< vuoto = file PDF
    QSizeF paper{210.0, 297.0};      ///< millimetri, verticale
    bool landscape = true;
    bool upsideDown = false;
    QMarginsF margins{0, 0, 0, 0};
    RS_Vector lo{0., 0.}, hi{420., 297.};  ///< area di stampa nel disegno
    double scale = 1.0;              ///< millimetri sulla carta per unita' di disegno
    RS_Vector offset{0., 0.};        ///< millimetri, dall'angolo in basso a sinistra dell'area stampabile
    QString plotStyle;
    bool lineWidths = true;
    bool scaleLineWidths = false;

    QSizeF sheet() const { return landscape ? paper.transposed() : paper; }
};

class LC_AcadPlotDialog : public QDialog {
    Q_OBJECT
public:
    /** Punto d'ingresso del comando STAMPA; pdf propone il file PDF, preview apre subito l'anteprima. */
    static void run(QWidget* parent, RS_GraphicView* view, const QString& fileName, bool pdf, bool preview);
    /** Impostazione di pagina del layout mostrato (foglio, plotter, scala, stile): vero se e' cambiata. */
    static bool setupPage(QWidget* parent, RS_GraphicView* view, const QString& fileName);
    /** Disegna su stampante, PDF o immagine (gia' grande quanto il foglio). */
    static bool render(RS_Graphic& graphic, QPaintDevice& device, const LC_PlotSetup& setup, QPrinter* printer);

private:
    enum Result { PickWindow = 2 };
    LC_AcadPlotDialog(QWidget* parent, RS_GraphicView* view, const QString& fileName, bool pageOnly = false);
    RS_GraphicView* m_view;
    RS_Graphic* m_graphic;
    QString m_fileName;
    bool m_layout = false;
    bool m_pageOnly = false;  ///< "Imposta pagina": non stampa, salva nel layout
    bool m_updating = false;
    RS_Vector m_windowLo{false}, m_windowHi{false};

    QComboBox *m_setup, *m_printer, *m_paper, *m_area, *m_scale, *m_style;
    QLabel *m_plotter, *m_where, *m_note, *m_sheet;
    QPushButton *m_window, *m_ok;
    QDoubleSpinBox *m_offX, *m_offY, *m_mm, *m_units;
    QSpinBox* m_copies;
    QCheckBox *m_fit, *m_center, *m_widths, *m_useStyle, *m_scaleWidths, *m_upside;
    QRadioButton *m_portrait, *m_landscape;

    void fillPapers();
    QSizeF paperSize() const;
    QString printerName() const;     ///< vuoto = file PDF
    QString plotterFile() const;     ///< .pc3 scelto
    void pickCustomPaper();
    void loadLayout();
    void applyToLayout();
    QMarginsF margins() const;
    bool areaRect(RS_Vector& lo, RS_Vector& hi) const;
    void update();
    void drawSheet(const LC_PlotSetup& setup);
    LC_PlotSetup setup() const;
    bool print();
    bool preview();
    void save() const;
    void restore();
    bool pickWindow();
};

#endif // LC_ACADPLOTDIALOG_H
