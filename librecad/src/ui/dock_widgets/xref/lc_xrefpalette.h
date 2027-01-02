// ALCOCAD - tavolozza "Riferimenti esterni" (comando XRIF), come in AutoCAD.
#ifndef LC_XREFPALETTE_H
#define LC_XREFPALETTE_H

#include <functional>
#include <QFileSystemWatcher>
#include <QSet>
#include <QWidget>

class QTreeWidget;
class QTreeWidgetItem;
class QLabel;
class QMenu;
class RS_Graphic;
class RS_Block;

class LC_XrefPalette : public QWidget {
    Q_OBJECT
public:
    explicit LC_XrefPalette(QWidget* parent = nullptr);

    std::function<RS_Graphic*()> currentGraphic;      ///< disegno attivo
    std::function<void()> redraw;                     ///< ridisegna la vista
    std::function<void(RS_Block*)> insertBlock;       ///< avvia l'inserimento
    std::function<void(const QString&)> openFile;     ///< apre un file in una nuova scheda
    std::function<void(const QString&)> message;      ///< messaggio nella riga di comando

    std::function<const class LC_ViewportEntity*()> viewport;  ///< finestra di layout attiva o selezionata
    std::function<void(const std::function<void(class LC_ViewportEntity*)>&)> changeViewports;

    /// Comando ALLEGA: sceglie un DWG/DXF e lo allega come riferimento esterno.
    void attachDwg();
    /// Aggiorna l'elenco (cambio disegno, caricamento, ...).
    void refresh();

private:
    RS_Block* selectedXref() const;
    void showInViewport(const QString& name, bool on);
    void addViewportActions(QMenu& menu, const QString& name);
    RS_Block* loadXrefFile(RS_Graphic* g, const QString& file, bool overlay, bool& created);
    void reload(RS_Block* block);
    void unload(RS_Block* block);
    void detach(RS_Block* block);
    void bind(RS_Block* block);
    void changePath(RS_Block* block);
    void showContextMenu(const QPoint& pos);
    void fileChanged(const QString& path);
    void updateWatcher();

    QTreeWidget* m_tree = nullptr;
    QLabel* m_details = nullptr;
    QFileSystemWatcher m_watcher;
    QSet<QString> m_changed;
    QString m_lastSig;  ///< file modificati dopo il caricamento
};

#endif
