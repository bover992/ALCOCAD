/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
** Barra multifunzione in stile AutoCAD: schede in alto, pannelli con
** pulsanti grandi e piccoli, titolo del pannello in basso.
**
****************************************************************************/
#ifndef LC_ACADRIBBON_H
#define LC_ACADRIBBON_H

#include <QStringList>
#include <QHash>
#include <QWidget>

class LC_ActionGroupManager;
class QBoxLayout;
class QGridLayout;
class QStackedWidget;
class QTabBar;
class QToolButton;
class QHBoxLayout;
class QLabel;
class QMenu;

class LC_AcadRibbon : public QWidget {
    Q_OBJECT
public:
    LC_AcadRibbon(LC_ActionGroupManager* agm, QWidget* parent);

    // Pannello che ospita un widget esistente (es. barra penna: colore, tipo e spessore linea).
    void addWidgetPanel(int page, const QString& title, QWidget* widget);

    /** Scheda contestuale (es. "Creazione tratteggio"): compare in coda e diventa corrente. */
    int openContextPage(const QString& title);
    void closeContextPage(int page);
    /** Pulsante grande senza un'azione dietro. */
    static QToolButton* plainBigButton(QWidget* parent, const QString& icon, const QString& label);

    struct Panel {
        QWidget* frame{nullptr};
        QHBoxLayout* content{nullptr};
        QGridLayout* small{nullptr};
        int smallCount{0};
        class LC_AcadPanelTitle* title{nullptr};
        bool textColumn{false};
    };

    /** Voce di pulsante o di menu: nome dell'azione, etichetta di AutoCAD, icona (vuota = quella dell'azione). */
    struct Item {
        QString action;
        QString label;
        QString icon{};
    };
    using Items = QList<Item>;

    int addPage(const QString& title);
    Panel addPanel(int page, const QString& title);
    /** Pulsante grande: icona sopra, scritta sotto; con piu' voci la meta' bassa apre il menu. */
    QToolButton* bigButton(Panel& panel, const QString& actionName, const QString& label, const Items& menu = {});
    /** Pulsante piccolo con scritta a fianco. */
    QToolButton* smallButton(Panel& panel, const QString& actionName, const QString& label, const Items& menu = {});
    /** Pulsante piccolo con la sola icona. */
    QToolButton* iconButton(Panel& panel, const QString& actionName, const QString& label, const Items& menu = {});
    /** Pulsanti che compaiono espandendo il pannello dal titolo, come in AutoCAD. */
    void expandPanel(Panel& panel, const Items& items, int columns);
    /** Pulsante collegato a una tavolozza: acceso quando e' visibile. */
    QToolButton* dockButton(Panel& panel, const QString& dockName, const QString& label, const QString& icon, bool big);

protected:
    // ALCOCAD: come AutoCAD, se lo schermo e' stretto i pulsanti piccoli
    // perdono la scritta invece di far scorrere la barra.
    void resizeEvent(QResizeEvent* event) override;
    void fitToWidth();
private:
    // Pannelli già al loro posto che ricevono un widget (menu layer, proprietà oggetto).
    QHash<QString, Panel> m_widgetSlots;
    // Menu a tendina (layer, colore, spessore, tipo linea) con la larghezza di base:
    // se la barra ha spazio si allargano.
    QList<QPair<QWidget*, int>> m_combos;
    void setComboWidth(int extra);
    void build();
    QWidget* pageWidget(int page) const;
    void setupButton(QToolButton* button, const Item& item);
    QMenu* makeMenu(QToolButton* button, const Items& menu, bool relabel);
    void placeSmall(Panel& panel, QToolButton* button);

    LC_ActionGroupManager* m_agm{nullptr};
    QTabBar* m_tabs{nullptr};
    QStackedWidget* m_pages{nullptr};
    int m_beforeContext{0};
    int m_corePages{0};  // le schede fisse; quelle contestuali si dispongono da sole
};

#endif // LC_ACADRIBBON_H
