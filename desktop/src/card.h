// card.h — an Almanac card (or any folder holding its PDA/ folder) opened on the PC.
//
// The device's own C code reads and writes the files. It keeps one data set in memory at
// a time (each app's records come from the shared app heap), so the tabs take turns:
// use() releases the heap and loads the data set a tab needs. Every change is saved to
// the card straight away, so nothing is lost when another tab takes over.
#pragma once

#include <QString>

extern "C" {
#include "apps/address/addr_db.h"
#include "apps/datebook/dbk_db.h"
#include "apps/memo/memo_db.h"
#include "apps/todo/todo_db.h"
#include "hal.h"
#include "os/dt.h"
#include "os/recid.h"
}

class Card
{
  public:
    enum Data { None, DateBook, Address, ToDo, Memos };

    static Card &instance();

    // Opens a card: `folder` is the card's top folder (holding PDA/), or PDA/ itself.
    // `stateDir` keeps the desktop's own settings (time zone). False, with a reason, if
    // the folder has no PDA/ data and `create` is false.
    bool open(const QString &folder, const QString &stateDir, bool create, QString *why);
    bool isOpen() const
    {
        return !root_.isEmpty();
    }
    QString root() const
    {
        return root_;
    } // the folder holding PDA/

    // Loads a data set (reloads it if it is the current one and `reload`). Returns the
    // number of records, or a negative error.
    int use(Data d, bool reload = false);
    Data current() const
    {
        return current_;
    }

    // Points the device code at another folder holding PDA/ (empty: back to the open
    // card) for a sync, which works on two folders in turn. Unloads the data set.
    void useFolder(const QString &root);

    // Folder (holding PDA/) for `path`, or empty if it has none.
    static QString findRoot(const QString &path);

  private:
    QString root_;
    Data current_ = None;
};

// Days since 1970-01-01 <-> QDate, as the device counts them.
class QDate;
int32_t toDays(const QDate &d);
QDate fromDays(int32_t days);
