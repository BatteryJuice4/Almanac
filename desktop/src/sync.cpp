#include "sync.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QSaveFile>
#include <QSet>
#include <QUrl>
#include <functional>
#include <vector>

#include "card.h"

namespace
{

enum Kind { KMemo, KContact, KEvent, KTodo, KCount };
const char *const kKindName[KCount] = {"memo", "contact", "event", "todo"};
const char *const kKindLabel[KCount] = {"Memos", "Address", "Date Book", "To Do"};

struct Rec {
    QByteArray text;
    QString title;
    QByteArray hash;
};
using Recs = QMap<QString, Rec>; // by ID

struct Ops {
    QStringList remove;                         // IDs
    QList<QPair<QString, QByteArray>> add;      // ID (memos: file name), text
};

struct BaseEntry {
    QByteArray card, pc; // each side's checksum after the last sync
};
using Base = QMap<QString, BaseEntry>; // by ID

QByteArray hashOf(const QByteArray &text)
{
    return QCryptographicHash::hash(text, QCryptographicHash::Sha1).toHex().left(20);
}

QString memoDir(const QString &root)
{
    return root + "/PDA/memos";
}

// Runs an export-style call (index, buffer, cap -> length or -1 if it does not fit) with
// a growing buffer.
QByteArray exportWith(const std::function<int(char *, int)> &fn)
{
    for (int cap = 64 * 1024; cap <= 8 * 1024 * 1024; cap *= 4) {
        std::vector<char> buf((size_t)cap);
        int n = fn(buf.data(), cap);
        if (n >= 0) {
            return QByteArray(buf.data(), n);
        }
    }
    return {};
}

// One side (a folder holding PDA/), read and written with the device's code.
class Side
{
  public:
    explicit Side(const QString &root) : root_(root) {}

    // Lists one kind. `normalize`: first give records without a stored ID one, and save
    // it, so IDs stay the same from one sync to the next. False (with a reason) if the
    // kind's file cannot be read completely (the device would show it read-only).
    bool list(Kind k, bool normalize, Recs *out, QString *why)
    {
        out->clear();
        if (k == KMemo) {
            return listMemos(out);
        }
        Card &c = Card::instance();
        c.useFolder(root_);
        Card::Data d = k == KContact ? Card::Address : k == KEvent ? Card::DateBook : Card::ToDo;
        if (c.use(d) < 0 || !writable(k)) {
            *why = QObject::tr("%1: a file on %2 could not be read completely; it was left as "
                               "it is.")
                       .arg(kKindLabel[k], root_);
            return false;
        }
        if (normalize && needsIds(k)) {
            if (save(k) < 0 || c.use(d, true) < 0) {
                *why = QObject::tr("%1: could not save %2.").arg(kKindLabel[k], root_);
                return false;
            }
        }
        if (k == KContact) {
            for (int i = 0; i < addr_db_count(); i++) {
                Rec r;
                r.text = exportWith([i](char *b, int cap) { return addr_db_export(i, b, cap); });
                char name[96];
                addr_db_name(i, name, sizeof(name));
                r.title = QString::fromUtf8(name);
                add(out, QString::fromUtf8(addr_db_field(i, ADDR_UID)), r);
            }
        } else if (k == KEvent) {
            for (int i = 0; i < dbk_db_count(); i++) {
                if (dbk_db_get(i)->flags & DBK_F_MOVED) {
                    continue; /* exported with its series */
                }
                Rec r;
                r.text = exportWith([i](char *b, int cap) { return dbk_db_export(i, b, cap); });
                const dbk_event_t *e = dbk_db_get(i);
                r.title = fromDays(e->day).toString(Qt::ISODate) + " " +
                          QString::fromUtf8(dbk_db_text(i, DBK_T_SUMMARY));
                add(out, QString::fromUtf8(dbk_db_text(i, DBK_T_UID)), r);
            }
        } else {
            for (int i = 0; i < todo_db_count(); i++) {
                const todo_t *t = todo_db_get(i);
                Rec r;
                r.text = exportWith([t](char *b, int cap) { return todo_db_format(t, b, cap); });
                r.title = QString::fromUtf8(t->text);
                add(out, QString::fromUtf8(t->id), r);
            }
        }
        return true;
    }

    // Removes, then adds (a replaced record is removed and added again with its ID).
    bool apply(Kind k, const Ops &ops, QString *why)
    {
        if (ops.remove.isEmpty() && ops.add.isEmpty()) {
            return true;
        }
        if (k == KMemo) {
            return applyMemos(ops, why);
        }
        Card &c = Card::instance();
        c.useFolder(root_);
        Card::Data d = k == KContact ? Card::Address : k == KEvent ? Card::DateBook : Card::ToDo;
        if (c.use(d) < 0 || !writable(k)) {
            *why = QObject::tr("%1: %2 could not be read.").arg(kKindLabel[k], root_);
            return false;
        }
        QSet<QString> gone(ops.remove.begin(), ops.remove.end());
        if (k == KTodo) {
            for (int i = todo_db_count() - 1; i >= 0; i--) {
                if (gone.contains(QString::fromUtf8(todo_db_get(i)->id))) {
                    todo_db_remove(i);
                }
            }
            for (const auto &a : ops.add) {
                todo_t t;
                if (!todo_db_parse(a.second.constData(), (int)a.second.size(), &t) ||
                    todo_db_add(&t) < 0) {
                    *why = QObject::tr("To Do: the list on %1 is full, or an item could not "
                                       "be read.")
                               .arg(root_);
                    return false;
                }
            }
            if (todo_db_save() < 0) {
                *why = QObject::tr("To Do: could not save %1.").arg(root_);
                return false;
            }
            return true;
        }
        /* Contacts and events: removals through the database, then the received texts
         * are appended to the file (as when beamed), so the database is not saved again. */
        if (!gone.isEmpty()) {
            int n = k == KContact ? addr_db_count() : dbk_db_count();
            for (int i = n - 1; i >= 0; i--) {
                if (k == KContact && gone.contains(QString::fromUtf8(addr_db_field(i, ADDR_UID)))) {
                    addr_db_remove(i);
                } else if (k == KEvent && i < dbk_db_count() &&
                           !(dbk_db_get(i)->flags & DBK_F_MOVED) &&
                           gone.contains(QString::fromUtf8(dbk_db_text(i, DBK_T_UID)))) {
                    dbk_db_remove(i); /* and the moved dates of its series */
                }
            }
            if (save(k) < 0) {
                *why = QObject::tr("%1: could not save %2.").arg(kKindLabel[k], root_);
                return false;
            }
        }
        c.useFolder(root_); /* unloaded: the imports below write the file directly */
        for (const auto &a : ops.add) {
            int rc;
            if (k == KContact) {
                rc = addr_db_import(a.second.constData(), (int)a.second.size());
            } else {
                char uid[RECID_MAX];
                rc = dbk_db_import(a.second.constData(), (int)a.second.size(), uid, sizeof(uid));
            }
            if (rc < 0) {
                *why = QObject::tr("%1: could not write a record to %2 (%3).")
                           .arg(kKindLabel[k], root_)
                           .arg(rc);
                return false;
            }
        }
        return true;
    }

  private:
    static bool writable(Kind k)
    {
        return k == KContact ? addr_db_writable() : k == KEvent ? dbk_db_writable() : todo_db_writable();
    }

    static int save(Kind k)
    {
        return k == KContact ? addr_db_save() : k == KEvent ? dbk_db_save() : todo_db_save();
    }

    bool needsIds(Kind k) const
    {
        if (k == KContact) {
            for (int i = 0; i < addr_db_count(); i++) {
                if (addr_db_get(i)->flags & ADDR_F_NEWUID) {
                    return true;
                }
            }
        } else if (k == KEvent) {
            for (int i = 0; i < dbk_db_count(); i++) {
                if (dbk_db_get(i)->flags & DBK_F_NEWUID) {
                    return true;
                }
            }
        } else if (todo_db_count() > 0) {
            /* Items loaded without an "id" got one in memory only. */
            QFile f(root_ + "/PDA/todo.json");
            if (f.open(QIODevice::ReadOnly)) {
                return f.readAll().count("\"id\"") < todo_db_count();
            }
        }
        return false;
    }

    static void add(Recs *out, const QString &id, Rec r)
    {
        if (id.isEmpty() || out->contains(id)) {
            return; /* (a second record with the same ID is left alone) */
        }
        r.hash = hashOf(r.text);
        out->insert(id, r);
    }

    bool listMemos(Recs *out)
    {
        QDir d(memoDir(root_));
        for (const QFileInfo &fi : d.entryInfoList(QDir::Files, QDir::Name)) {
            QString name = fi.fileName();
            if (!name.endsWith(".md") || name.toUtf8().size() >= MEMO_NAME_MAX) {
                continue; /* the device does not list it either */
            }
            QFile f(fi.absoluteFilePath());
            if (!f.open(QIODevice::ReadOnly)) {
                continue;
            }
            Rec r;
            r.text = f.readAll();
            char title[MEMO_TITLE_MAX];
            QByteArray z = r.text;
            memo_title_of(z.constData(), title, sizeof(title));
            r.title = QString::fromUtf8(title);
            add(out, name, r);
        }
        return true;
    }

    bool applyMemos(const Ops &ops, QString *why)
    {
        QDir().mkpath(memoDir(root_));
        for (const QString &name : ops.remove) {
            QFile::remove(memoDir(root_) + "/" + name);
        }
        for (const auto &a : ops.add) {
            QSaveFile f(memoDir(root_) + "/" + a.first);
            if (!f.open(QIODevice::WriteOnly) || f.write(a.second) != a.second.size() || !f.commit()) {
                *why = QObject::tr("Memos: could not write %1 to %2.").arg(a.first, root_);
                return false;
            }
        }
        return true;
    }

    QString root_;
};

// Gives a vCard or iCalendar text a new UID (every UID line: an event's moved dates
// share their series' UID).
QByteArray withUid(const QByteArray &text, const QByteArray &uid)
{
    QList<QByteArray> lines = text.split('\n');
    QList<QByteArray> out;
    bool skip = false;
    for (const QByteArray &line : lines) {
        if (skip && (line.startsWith(' ') || line.startsWith('\t'))) {
            continue; /* folded rest of the old UID */
        }
        skip = false;
        if (line.size() > 3 && line.left(3).toUpper() == "UID" && (line[3] == ':' || line[3] == ';')) {
            out << "UID:" + uid + (line.endsWith('\r') ? "\r" : "");
            skip = true;
        } else {
            out << line;
        }
    }
    return out.join('\n');
}

QByteArray newId()
{
    char id[RECID_MAX];
    recid_new(id, sizeof(id));
    return QByteArray(id);
}

// The same record with a new identity, for keeping both copies. Memos: a new file name
// that neither side uses.
QPair<QString, QByteArray> copyOf(Kind k, const QString &id, const QByteArray &text,
                                  const Recs &a, const Recs &b, QSet<QString> *taken)
{
    if (k == KMemo) {
        QString stem = id.left(id.size() - 3);
        for (int n = 1;; n++) {
            QString name = stem + (n == 1 ? QString("-pc.md") : QString("-pc%1.md").arg(n));
            if (!a.contains(name) && !b.contains(name) && !taken->contains(name) &&
                name.toUtf8().size() < MEMO_NAME_MAX) {
                taken->insert(name);
                return {name, text};
            }
        }
    }
    QByteArray uid = newId();
    if (k == KTodo) {
        todo_t t;
        if (todo_db_parse(text.constData(), (int)text.size(), &t)) {
            snprintf(t.id, sizeof(t.id), "%s", uid.constData());
            QByteArray out = exportWith([&t](char *buf, int cap) { return todo_db_format(&t, buf, cap); });
            return {QString::fromUtf8(uid), out};
        }
        return {QString::fromUtf8(uid), text};
    }
    return {QString::fromUtf8(uid), withUid(text, uid)};
}

// ---- The base ----------------------------------------------------------------------------

QMap<int, Base> readBase(const QString &path)
{
    QMap<int, Base> base;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        return base;
    }
    while (!f.atEnd()) {
        QList<QByteArray> p = f.readLine().trimmed().split('\t');
        if (p.size() != 4) {
            continue; /* the header, or a damaged line */
        }
        for (int k = 0; k < KCount; k++) {
            if (p[0] == kKindName[k]) {
                base[k].insert(QUrl::fromPercentEncoding(p[1]), {p[2], p[3]});
            }
        }
    }
    return base;
}

bool writeBase(const QString &path, const QMap<int, Base> &base)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        return false;
    }
    f.write("# Almanac Desktop sync state: kind, id, card checksum, PC checksum\n");
    for (auto k = base.begin(); k != base.end(); ++k) {
        for (auto e = k->begin(); e != k->end(); ++e) {
            f.write(QByteArray(kKindName[k.key()]) + '\t' + QUrl::toPercentEncoding(e.key()) +
                    '\t' + e->card + '\t' + e->pc + '\n');
        }
    }
    return f.commit();
}

} // namespace

Sync::Sync(const QString &pcRoot, const QString &cardRoot, const QString &baseFile)
    : pc_(pcRoot), card_(cardRoot), baseFile_(baseFile)
{
}

bool Sync::firstSync() const
{
    return readBase(baseFile_).isEmpty();
}

QStringList Sync::unfamiliarKinds()
{
    QStringList out;
    QMap<int, Base> base = readBase(baseFile_);
    Side card(card_);
    for (int k = 0; k < KCount; k++) {
        const Base &b = base.value(k);
        Recs recs;
        QString why;
        if (b.size() < 4 || !card.list((Kind)k, false, &recs, &why)) {
            continue;
        }
        int shared = 0;
        for (auto it = b.begin(); it != b.end(); ++it) {
            shared += recs.contains(it.key());
        }
        if (shared * 2 < b.size()) {
            out << QObject::tr(kKindLabel[k]);
        }
    }
    Card::instance().useFolder({});
    return out;
}

SyncResult Sync::run(bool merge)
{
    SyncResult res;
    QMap<int, Base> base = readBase(baseFile_);
    Side card(card_), pc(pc_);
    for (int ki = 0; ki < KCount; ki++) {
        Kind k = (Kind)ki;
        Recs C, P;
        QString why;
        if (!card.list(k, true, &C, &why) || !pc.list(k, true, &P, &why)) {
            res.errors << why;
            continue; /* its base stays as it was */
        }
        const Base b = merge ? Base() : base.value(k);
        Ops toCard, toPc;
        QSet<QString> taken;
        QSet<QString> ids;
        for (auto it = C.begin(); it != C.end(); ++it) {
            ids.insert(it.key());
        }
        for (auto it = P.begin(); it != P.end(); ++it) {
            ids.insert(it.key());
        }
        QStringList sorted(ids.begin(), ids.end());
        sorted.sort();
        const QString label = QObject::tr(kKindLabel[k]);
        for (const QString &id : sorted) {
            bool inC = C.contains(id), inP = P.contains(id), inB = b.contains(id);
            const Rec c = C.value(id), p = P.value(id);
            bool cChanged = inC && (!inB || c.hash != b[id].card);
            bool pChanged = inP && (!inB || p.hash != b[id].pc);
            if (inC && inP) {
                if (c.text == p.text || (!cChanged && !pChanged)) {
                    continue;
                }
                if (cChanged && pChanged) { /* both: keep both */
                    toPc.remove << id;
                    toPc.add << qMakePair(id, c.text);
                    auto copy = copyOf(k, id, p.text, C, P, &taken);
                    toPc.add << copy;
                    toCard.add << copy;
                    res.conflicts++;
                    res.log << QObject::tr("%1: \"%2\" was changed on both; both versions kept.")
                                   .arg(label, p.title);
                } else if (cChanged) {
                    toPc.remove << id;
                    toPc.add << qMakePair(id, c.text);
                    res.toPc++;
                    res.log << QObject::tr("%1: \"%2\" changed on the card.").arg(label, c.title);
                } else {
                    toCard.remove << id;
                    toCard.add << qMakePair(id, p.text);
                    res.toCard++;
                    res.log << QObject::tr("%1: \"%2\" changed on the PC.").arg(label, p.title);
                }
            } else if (inC) {
                if (inB && !cChanged) { /* deleted on the PC */
                    toCard.remove << id;
                    res.deletedCard++;
                    res.log << QObject::tr("%1: \"%2\" deleted (deleted on the PC).").arg(label, c.title);
                } else {
                    toPc.add << qMakePair(id, c.text);
                    res.toPc++;
                    res.log << (inB ? QObject::tr("%1: \"%2\" changed on the card, so it was not "
                                                  "deleted.")
                                    : QObject::tr("%1: \"%2\" new on the card."))
                                   .arg(label, c.title);
                }
            } else {
                if (inB && !pChanged) { /* deleted on the card */
                    toPc.remove << id;
                    res.deletedPc++;
                    res.log << QObject::tr("%1: \"%2\" deleted (deleted on the card).").arg(label, p.title);
                } else {
                    toCard.add << qMakePair(id, p.text);
                    res.toCard++;
                    res.log << (inB ? QObject::tr("%1: \"%2\" changed on the PC, so it was not "
                                                  "deleted.")
                                    : QObject::tr("%1: \"%2\" new on the PC."))
                                   .arg(label, p.title);
                }
            }
        }
        if (!card.apply(k, toCard, &why) || !pc.apply(k, toPc, &why)) {
            res.errors << why;
            continue;
        }
        /* The new base: each side's copy as it is now. */
        if (!card.list(k, false, &C, &why) || !pc.list(k, false, &P, &why)) {
            res.errors << why;
            continue;
        }
        Base nb;
        for (auto it = C.begin(); it != C.end(); ++it) {
            if (P.contains(it.key())) {
                nb.insert(it.key(), {it->hash, P[it.key()].hash});
            }
        }
        base[k] = nb;
    }
    Card::instance().useFolder({});
    if (!writeBase(baseFile_, base)) {
        res.errors << QObject::tr("Could not save the sync state (%1).").arg(baseFile_);
    }
    return res;
}
