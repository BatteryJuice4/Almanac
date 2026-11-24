#include "calendartab.h"

#include <QCalendarWidget>
#include <QCheckBox>
#include <QDateEdit>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTextCharFormat>
#include <QTimeEdit>
#include <QVBoxLayout>

#include "card.h"

static const int kDayMax = 256; // events listed for one day

static bool isRepeating(const dbk_event_t &e)
{
    return e.freq != DBK_NONE || (e.flags & (DBK_F_CUSTOM | DBK_F_MOVED));
}

static QString minutes(int m)
{
    return QTime(0, 0).addSecs(m * 60).toString(QLocale().timeFormat(QLocale::ShortFormat));
}

CalendarTab::CalendarTab(QWidget *parent) : Tab(parent)
{
    banner_ = makeBanner(this);
    cal_ = new QCalendarWidget(this);
    cal_->setGridVisible(true);
    day_ = new QListWidget(this);

    auto *form = new QWidget(this);
    auto *fl = new QFormLayout(form);
    summary_ = new QLineEdit(form);
    date_ = new QDateEdit(form);
    date_->setCalendarPopup(true);
    untimed_ = new QCheckBox(tr("No time (all day)"), form);
    start_ = new QTimeEdit(form);
    end_ = new QTimeEdit(form);
    auto *times = new QHBoxLayout;
    times->addWidget(start_);
    times->addWidget(new QLabel(tr("to"), form));
    times->addWidget(end_);
    times->addWidget(untimed_);
    times->addStretch();
    note_ = new QPlainTextEdit(form);
    private_ = new QCheckBox(tr("&Private"), form);
    repeat_ = new QLabel(form);
    repeat_->setWordWrap(true);
    fl->addRow(tr("Event:"), summary_);
    fl->addRow(tr("Date:"), date_);
    fl->addRow(tr("Time:"), times);
    fl->addRow(tr("Repeat:"), repeat_);
    fl->addRow(tr("Note:"), note_);
    fl->addRow(QString(), private_);

    new_ = new QPushButton(tr("&New Event"), this);
    save_ = new QPushButton(tr("&Save"), this);
    delete_ = new QPushButton(tr("&Delete"), this);
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(new_);
    buttons->addWidget(delete_);
    buttons->addWidget(save_);

    auto *left = new QWidget(this);
    auto *ll = new QVBoxLayout(left);
    ll->setContentsMargins(0, 0, 0, 0);
    ll->addWidget(cal_);
    ll->addWidget(day_);
    auto *right = new QWidget(this);
    auto *rl = new QVBoxLayout(right);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->addWidget(form);
    rl->addLayout(buttons);
    auto *split = new QSplitter(this);
    split->addWidget(left);
    split->addWidget(right);
    split->setStretchFactor(1, 2);
    auto *lay = new QVBoxLayout(this);
    lay->addWidget(banner_);
    lay->addWidget(split);

    connect(cal_, &QCalendarWidget::selectionChanged, this, [this] {
        if (saveCurrent()) {
            fillDay();
        }
    });
    connect(cal_, &QCalendarWidget::currentPageChanged, this, [this] { markMonth(); });
    connect(day_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *it) {
        if (filling_) {
            return;
        }
        int ev = it ? it->data(Qt::UserRole).toInt() : -1;
        if (ev != cur_ && saveCurrent()) {
            show(ev);
        }
    });
    connect(summary_, &QLineEdit::textEdited, this, &CalendarTab::markDirty);
    connect(date_, &QDateEdit::dateChanged, this, &CalendarTab::markDirty);
    connect(start_, &QTimeEdit::timeChanged, this, &CalendarTab::markDirty);
    connect(end_, &QTimeEdit::timeChanged, this, &CalendarTab::markDirty);
    connect(note_, &QPlainTextEdit::textChanged, this, &CalendarTab::markDirty);
    connect(private_, &QCheckBox::toggled, this, &CalendarTab::markDirty);
    connect(untimed_, &QCheckBox::toggled, this, [this](bool on) {
        start_->setEnabled(!on && !summary_->isReadOnly());
        end_->setEnabled(!on && !summary_->isReadOnly());
        markDirty();
    });
    connect(new_, &QPushButton::clicked, this, &CalendarTab::newEvent);
    connect(save_, &QPushButton::clicked, this, [this] { saveCurrent(); });
    connect(delete_, &QPushButton::clicked, this, &CalendarTab::deleteEvent);
}

void CalendarTab::markDirty()
{
    if (!filling_) {
        dirty_ = true;
    }
}

void CalendarTab::activate(bool reload)
{
    int n = Card::instance().use(Card::DateBook, reload);
    if (n < 0) {
        setBanner(banner_, tr("Cannot read the date book (%1).").arg(n));
    } else if (!dbk_db_writable()) {
        setBanner(banner_, tr("PDA/datebook.ics could not be read completely. It is shown "
                              "read-only and will not be overwritten."));
    } else {
        setBanner(banner_, {});
    }
    markMonth();
    fillDay(reload ? -1 : cur_);
    emit status(tr("%n event(s)", nullptr, n < 0 ? 0 : n));
}

bool CalendarTab::leave()
{
    return saveCurrent();
}

void CalendarTab::markMonth()
{
    cal_->setDateTextFormat(QDate(), QTextCharFormat()); // clear
    if (Card::instance().current() != Card::DateBook) {
        return;
    }
    QTextCharFormat busy;
    busy.setFontWeight(QFont::Bold);
    busy.setFontUnderline(true);
    QDate first(cal_->yearShown(), cal_->monthShown(), 1);
    int16_t idx[1];
    for (QDate d = first.addDays(-7); d < first.addMonths(1).addDays(14); d = d.addDays(1)) {
        if (dbk_db_day(toDays(d), idx, nullptr, 1) > 0) {
            cal_->setDateTextFormat(d, busy);
        }
    }
}

void CalendarTab::fillDay(int selectEvent)
{
    filling_ = true;
    day_->clear();
    bool ok = Card::instance().current() == Card::DateBook;
    static int16_t idx[kDayMax], start[kDayMax];
    int n = ok ? dbk_db_day(toDays(cal_->selectedDate()), idx, start, kDayMax) : 0;
    QListWidgetItem *sel = nullptr;
    for (int i = 0; i < n; i++) {
        const dbk_event_t *e = dbk_db_get(idx[i]);
        QString when = start[i] == DBK_UNTIMED ? QStringLiteral("—") : minutes(start[i]);
        QString text = QString::fromUtf8(dbk_db_text(idx[i], DBK_T_SUMMARY));
        if (isRepeating(*e)) {
            text += QStringLiteral("  ↻");
        }
        auto *it = new QListWidgetItem(when + QStringLiteral("   ") + text, day_);
        it->setData(Qt::UserRole, (int)idx[i]);
        if (idx[i] == selectEvent || (!sel && i == 0)) {
            sel = it;
        }
    }
    day_->setCurrentItem(sel);
    filling_ = false;
    show(sel ? sel->data(Qt::UserRole).toInt() : -1);
    new_->setEnabled(ok && dbk_db_writable());
}

void CalendarTab::show(int ev)
{
    filling_ = true;
    cur_ = ev;
    dirty_ = false;
    bool ok = Card::instance().current() == Card::DateBook;
    bool editable = ok && dbk_db_writable();
    bool dateEditable = editable;
    if (ev >= 0 && ok) {
        dbk_event_t w = *dbk_db_get(ev);
        dbk_to_local(&w);
        summary_->setText(QString::fromUtf8(dbk_db_text(ev, DBK_T_SUMMARY)));
        note_->setPlainText(QString::fromUtf8(dbk_db_text(ev, DBK_T_NOTE)));
        date_->setDate(fromDays(w.day));
        untimed_->setChecked(w.start == DBK_UNTIMED);
        start_->setTime(QTime(0, 0).addSecs((w.start == DBK_UNTIMED ? 9 * 60 : w.start) * 60));
        end_->setTime(
            QTime(0, 0).addSecs((w.start == DBK_UNTIMED ? 10 * 60 : (w.end % 1440)) * 60));
        private_->setChecked(w.flags & DBK_F_PRIVATE);
        char rule[160];
        dbk_rule_text(&w, rule, sizeof(rule));
        QString zone = QString::fromUtf8(dbk_zone_name(&w));
        repeat_->setText(QString::fromUtf8(rule) +
                         (zone.isEmpty() ? QString() : tr("  (time zone %1)").arg(zone)));
        if (w.flags & DBK_F_LOCKED) {
            editable = false;
        }
        // Repeats are edited on the device for now; their dates stay as they are here.
        dateEditable = editable && !isRepeating(w);
    } else {
        summary_->clear();
        note_->clear();
        date_->setDate(cal_->selectedDate());
        untimed_->setChecked(false);
        start_->setTime(QTime(9, 0));
        end_->setTime(QTime(10, 0));
        private_->setChecked(false);
        repeat_->setText(tr("None"));
    }
    summary_->setReadOnly(!editable);
    note_->setReadOnly(!editable);
    date_->setEnabled(dateEditable);
    untimed_->setEnabled(dateEditable);
    start_->setEnabled(editable && !untimed_->isChecked());
    end_->setEnabled(editable && !untimed_->isChecked());
    private_->setEnabled(editable);
    save_->setEnabled(editable);
    delete_->setEnabled(ok && dbk_db_writable() && ev >= 0);
    filling_ = false;
}

bool CalendarTab::saveCurrent()
{
    if (!dirty_ || Card::instance().use(Card::DateBook) < 0 || !dbk_db_writable()) {
        return true;
    }
    QByteArray summary = summary_->text().simplified().toUtf8();
    QByteArray note = note_->toPlainText().toUtf8();
    dirty_ = false;
    if (summary.isEmpty()) {
        if (cur_ < 0 && note.trimmed().isEmpty()) {
            return true; // an empty new event: nothing to keep
        }
        QMessageBox::information(this, tr("Date Book"), tr("An event needs a description."));
        dirty_ = true;
        return false;
    }
    dbk_event_t w{};
    if (cur_ >= 0) {
        w = *dbk_db_get(cur_);
        dbk_to_local(&w);
    } else {
        w.until = DBK_FOREVER;
        w.alarm = DBK_NO_ALARM;
        w.interval = 1;
        w.freq = DBK_NONE;
        w.zone = DBK_ZONE_FLOAT;
    }
    if (cur_ < 0 || !isRepeating(w)) {
        w.day = toDays(date_->date());
    }
    if (untimed_->isChecked()) {
        if (w.start != DBK_UNTIMED) {
            w.span = 1;
        }
        w.start = DBK_UNTIMED;
        w.end = 0;
    } else {
        int s = start_->time().hour() * 60 + start_->time().minute();
        int e = end_->time().hour() * 60 + end_->time().minute();
        w.start = (int16_t)s;
        w.end = (int16_t)(e < s ? s : e);
        w.span = 1;
    }
    if (private_->isChecked()) {
        w.flags |= DBK_F_PRIVATE;
    } else {
        w.flags &= (uint8_t)~DBK_F_PRIVATE;
    }
    int at = cur_;
    if (cur_ >= 0) {
        dbk_event_t *e = dbk_db_get(cur_);
        dbk_from_local(&w); // back to the event's own zone
        uint32_t text = e->text;
        uint8_t keep = e->flags & DBK_F_LOCKED;
        *e = w;
        e->text = text;
        e->flags = (uint8_t)(e->flags | keep | DBK_F_DIRTY);
        if (!dbk_db_set_text(cur_, summary.constData(), note.constData())) {
            QMessageBox::warning(this, tr("Date Book"), tr("Not enough memory for this change."));
            return false;
        }
    } else if ((at = dbk_db_add(&w, summary.constData(), note.constData())) < 0) {
        QMessageBox::warning(this, tr("Date Book"), tr("The date book is full."));
        return false;
    }
    int r = dbk_db_save();
    if (r < 0) {
        QMessageBox::warning(this, tr("Date Book"),
                             tr("Saving PDA/datebook.ics failed (%1).").arg(r));
        return false;
    }
    markMonth();
    QListWidgetItem *picked = day_->currentItem();
    int pickedEv = picked ? picked->data(Qt::UserRole).toInt() : at;
    fillDay(pickedEv == cur_ || pickedEv < 0 ? at : pickedEv);
    return true;
}

void CalendarTab::newEvent()
{
    if (!saveCurrent()) {
        return;
    }
    filling_ = true;
    day_->setCurrentItem(nullptr);
    filling_ = false;
    show(-1);
    summary_->setFocus();
}

void CalendarTab::deleteEvent()
{
    if (cur_ < 0 || Card::instance().use(Card::DateBook) < 0) {
        return;
    }
    const dbk_event_t *e = dbk_db_get(cur_);
    QString what = QString::fromUtf8(dbk_db_text(cur_, DBK_T_SUMMARY));
    QString q = isRepeating(*e) ? tr("Delete every date of the repeating event \"%1\"?").arg(what)
                                : tr("Delete \"%1\"?").arg(what);
    if (QMessageBox::question(this, tr("Date Book"), q) != QMessageBox::Yes) {
        return;
    }
    dbk_db_remove(cur_);
    dirty_ = false;
    int r = dbk_db_save();
    if (r < 0) {
        QMessageBox::warning(this, tr("Date Book"),
                             tr("Saving PDA/datebook.ics failed (%1).").arg(r));
    }
    cur_ = -1;
    markMonth();
    fillDay();
}
