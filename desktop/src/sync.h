// sync.h — two-way sync between the PC's copy (the library) and an Almanac card.
//
// Records are matched by their stable IDs (vCard / iCalendar UID, to-do "id", memo file
// name; docs/decisions.md 2026-11-24) and compared with how each side looked after the
// last sync (the "base", one line per record with a checksum of each side's copy):
//
//   changed on one side only        -> copied to the other side
//   new on one side                 -> copied to the other side
//   deleted on one side, unchanged  -> deleted on the other side
//   deleted on one, changed on other -> the changed copy comes back
//   changed on both, differently    -> both kept: the card's copy keeps the ID on both
//                                      sides, the PC's copy becomes a new record (new ID)
//                                      on both sides
//
// A merge (the first sync, or a card that does not look like the last one) has no base:
// nothing is deleted, records only on one side are copied, different copies of the same
// record are both kept. All file reading and writing goes through the device's own code
// (firmware/apps/*/*_db.c), so both sides stay files the device reads.
#pragma once

#include <QStringList>

struct SyncResult {
    int toCard = 0, toPc = 0;        // records copied (new or changed)
    int deletedCard = 0, deletedPc = 0;
    int conflicts = 0;               // records kept twice
    QStringList log;                 // one line per change, for the user
    QStringList errors;              // kinds that could not be synced, and why
    bool ok() const
    {
        return errors.isEmpty();
    }
    int changes() const
    {
        return toCard + toPc + deletedCard + deletedPc + conflicts;
    }
};

class Sync
{
  public:
    // pcRoot and cardRoot hold PDA/ folders; the base is kept in baseFile.
    Sync(const QString &pcRoot, const QString &cardRoot, const QString &baseFile);

    // True if there is no base yet (the first sync: a merge).
    bool firstSync() const;
    // Data kinds whose card side has fewer than half of the records the last sync left
    // there (a different card, or one restored from an old backup): merge instead.
    QStringList unfamiliarKinds();

    // Syncs memos, contacts, events and to-dos. `merge`: never delete (see above).
    SyncResult run(bool merge);

  private:
    QString pc_, card_, baseFile_;
};
