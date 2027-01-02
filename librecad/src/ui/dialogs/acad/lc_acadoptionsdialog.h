/****************************************************************************
**
** This file is part of ALCOCAD, based on LibreCAD.
** Licensed under the GNU General Public License version 2.
**
** Finestra Opzioni (comando OPZIONI), organizzata come quella di AutoCAD.
**
****************************************************************************/
#ifndef LC_ACADOPTIONSDIALOG_H
#define LC_ACADOPTIONSDIALOG_H

#include <functional>

#include <QDialog>
#include <QList>

class QFormLayout;
class QTabWidget;

class LC_AcadOptionsDialog : public QDialog {
    Q_OBJECT
public:
    explicit LC_AcadOptionsDialog(QWidget* parent);
    /** Vero se l'utente ha chiesto la finestra con tutte le altre impostazioni. */
    bool wantsMore() const { return m_more; }

private:
    QTabWidget* m_tabs;
    QList<std::function<void()>> m_savers;
    bool m_more = false;

    QFormLayout* page(const QString& title);
    void section(QFormLayout* form, const QString& title);
    void file(QFormLayout* form, const QString& label, const char* group, const char* key, const QString& filter, const QString& none);
    void folder(QFormLayout* form, const QString& label, const char* group, const char* key);
    void check(QFormLayout* form, const QString& label, const char* group, const char* key, bool standard);
    void number(QFormLayout* form, const QString& label, const char* group, const char* key, int standard, int lo, int hi, const QString& unit);
    void color(QFormLayout* form, const QString& label, const char* key, const QString& standard);
    void choice(QFormLayout* form, const QString& label, const char* group, const char* key, const QStringList& texts, const QStringList& values, const QString& standard);
    void save();
};

#endif // LC_ACADOPTIONSDIALOG_H
