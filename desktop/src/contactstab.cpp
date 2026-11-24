#include "contactstab.h"

#include <QCheckBox>
#include <QDateTime>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QVBoxLayout>

#include "card.h"

static const char *const kLabels[15] = {
    QT_TRANSLATE_NOOP("ContactsTab", "Last name:"), QT_TRANSLATE_NOOP("ContactsTab", "First name:"),
    QT_TRANSLATE_NOOP("ContactsTab", "Company:"),   QT_TRANSLATE_NOOP("ContactsTab", "Title:"),
    QT_TRANSLATE_NOOP("ContactsTab", "Work:"),      QT_TRANSLATE_NOOP("ContactsTab", "Home:"),
    QT_TRANSLATE_NOOP("ContactsTab", "Mobile:"),    QT_TRANSLATE_NOOP("ContactsTab", "E-mail:"),
    QT_TRANSLATE_NOOP("ContactsTab", "Other:"),     QT_TRANSLATE_NOOP("ContactsTab", "Address:"),
    QT_TRANSLATE_NOOP("ContactsTab", "City:"),      QT_TRANSLATE_NOOP("ContactsTab", "State:"),
    QT_TRANSLATE_NOOP("ContactsTab", "Zip code:"),  QT_TRANSLATE_NOOP("ContactsTab", "Country:"),
    QT_TRANSLATE_NOOP("ContactsTab", "Note:"),
};
static_assert(ADDR_NOTE == 14 && ADDR_EDIT_FIELDS == 15, "Address fields changed");

ContactsTab::ContactsTab(QWidget *parent) : Tab(parent)
{
    banner_ = makeBanner(this);
    search_ = new QLineEdit(this);
    search_->setPlaceholderText(tr("Look up"));
    search_->setClearButtonEnabled(true);
    list_ = new QListWidget(this);

    form_ = new QWidget(this);
    auto *fl = new QFormLayout(form_);
    for (int i = 0; i < ADDR_NOTE; i++) {
        field_[i] = new QLineEdit(form_);
        fl->addRow(tr(kLabels[i]), field_[i]);
        connect(field_[i], &QLineEdit::textEdited, this, &ContactsTab::markDirty);
    }
    note_ = new QPlainTextEdit(form_);
    note_->setMinimumHeight(80);
    fl->addRow(tr(kLabels[ADDR_NOTE]), note_);
    private_ = new QCheckBox(tr("&Private"), form_);
    fl->addRow(QString(), private_);
    info_ = new QLabel(form_);
    info_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    info_->setStyleSheet("QLabel { color: gray; }");
    fl->addRow(QString(), info_);
    connect(note_, &QPlainTextEdit::textChanged, this, &ContactsTab::markDirty);
    connect(private_, &QCheckBox::toggled, this, &ContactsTab::markDirty);
    auto *scroll = new QScrollArea(this);
    scroll->setWidget(form_);
    scroll->setWidgetResizable(true);

    new_ = new QPushButton(tr("&New Contact"), this);
    save_ = new QPushButton(tr("&Save"), this);
    delete_ = new QPushButton(tr("&Delete"), this);
    auto *left = new QWidget(this);
    auto *ll = new QVBoxLayout(left);
    ll->setContentsMargins(0, 0, 0, 0);
    ll->addWidget(search_);
    ll->addWidget(list_);
    auto *right = new QWidget(this);
    auto *rl = new QVBoxLayout(right);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->addWidget(scroll);
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(new_);
    buttons->addWidget(delete_);
    buttons->addWidget(save_);
    rl->addLayout(buttons);
    auto *split = new QSplitter(this);
    split->addWidget(left);
    split->addWidget(right);
    split->setStretchFactor(1, 2);
    auto *lay = new QVBoxLayout(this);
    lay->addWidget(banner_);
    lay->addWidget(split);

    connect(search_, &QLineEdit::textChanged, this, [this](const QString &text) {
        for (int i = 0; i < list_->count(); i++) {
            QListWidgetItem *it = list_->item(i);
            it->setHidden(!text.isEmpty() && !it->text().contains(text, Qt::CaseInsensitive));
        }
    });
    connect(list_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *it) {
        if (filling_) {
            return;
        }
        int rec = it ? it->data(Qt::UserRole).toInt() : -1;
        if (rec == cur_) {
            return;
        }
        if (!saveCurrent()) {
            return;
        }
        // Saving may have re-sorted the list: find the record chosen by its ID.
        show(rec);
    });
    connect(new_, &QPushButton::clicked, this, &ContactsTab::newContact);
    connect(save_, &QPushButton::clicked, this, [this] { saveCurrent(); });
    connect(delete_, &QPushButton::clicked, this, &ContactsTab::deleteContact);
}

void ContactsTab::markDirty()
{
    if (!filling_) {
        dirty_ = true;
    }
}

void ContactsTab::activate(bool reload)
{
    QString uid = !reload && cur_ >= 0 && Card::instance().current() == Card::Address
                      ? QString::fromUtf8(addr_db_field(cur_, ADDR_UID))
                      : QString();
    int n = Card::instance().use(Card::Address, reload);
    setBanner(banner_, n < 0 ? tr("Cannot read the contacts (%1).").arg(n) : QString());
    fill(uid);
}

bool ContactsTab::leave()
{
    return saveCurrent();
}

void ContactsTab::fill(const QString &selectUid)
{
    filling_ = true;
    list_->clear();
    bool ok = Card::instance().current() == Card::Address;
    bool writable = ok && addr_db_writable();
    if (ok && !writable) {
        setBanner(banner_, tr("PDA/contacts.vcf could not be read completely. It is shown "
                              "read-only and will not be overwritten."));
    }
    int n = ok ? addr_db_count() : 0;
    QListWidgetItem *sel = nullptr;
    char name[160];
    for (int pos = 0; pos < n; pos++) {
        int rec = addr_db_sorted(pos);
        addr_db_name(rec, name, sizeof(name));
        auto *it = new QListWidgetItem(name[0] ? QString::fromUtf8(name) : tr("(no name)"), list_);
        it->setData(Qt::UserRole, rec);
        if (!selectUid.isEmpty() && selectUid == QString::fromUtf8(addr_db_field(rec, ADDR_UID))) {
            sel = it;
        }
    }
    if (!sel && list_->count()) {
        sel = list_->item(0);
    }
    list_->setCurrentItem(sel);
    filling_ = false;
    show(sel ? sel->data(Qt::UserRole).toInt() : -1);
    search_->setText(search_->text()); // re-apply the filter
    emit search_->textChanged(search_->text());
    new_->setEnabled(writable);
    emit status(tr("%n contact(s)", nullptr, n));
}

void ContactsTab::show(int rec)
{
    filling_ = true;
    cur_ = rec;
    dirty_ = false;
    bool ok = Card::instance().current() == Card::Address;
    bool editable = ok && addr_db_writable();
    if (rec >= 0 && ok) {
        for (int i = 0; i < ADDR_NOTE; i++) {
            field_[i]->setText(QString::fromUtf8(addr_db_field(rec, i)));
        }
        note_->setPlainText(QString::fromUtf8(addr_db_field(rec, ADDR_NOTE)));
        private_->setChecked(addr_db_private(rec));
        if (addr_db_get(rec)->flags & ADDR_F_LOCKED) {
            editable = false;
        }
        QString rev = QString::fromUtf8(addr_db_field(rec, ADDR_REV));
        QDateTime when =
            QDateTime::fromSecsSinceEpoch(recid_parse_time(addr_db_field(rec, ADDR_REV)));
        info_->setText(tr("ID %1").arg(QString::fromUtf8(addr_db_field(rec, ADDR_UID))) +
                       (rev.isEmpty() ? QString()
                                      : tr("\nChanged %1")
                                            .arg(QLocale().toString(when.toLocalTime(),
                                                                    QLocale::ShortFormat))) +
                       ((addr_db_get(rec)->flags & ADDR_F_LOCKED)
                            ? tr("\nA field is too long to edit here: shown, kept as it is.")
                            : QString()));
    } else {
        for (auto *f : field_) {
            f->clear();
        }
        note_->clear();
        private_->setChecked(false);
        info_->setText(rec < 0 && ok ? tr("A new contact") : QString());
    }
    for (auto *f : field_) {
        f->setReadOnly(!editable);
    }
    note_->setReadOnly(!editable);
    private_->setEnabled(editable);
    save_->setEnabled(editable);
    delete_->setEnabled(ok && addr_db_writable() && rec >= 0);
    filling_ = false;
}

bool ContactsTab::saveCurrent()
{
    if (!dirty_ || Card::instance().use(Card::Address) < 0 || !addr_db_writable()) {
        return true;
    }
    QByteArray vals[ADDR_EDIT_FIELDS];
    const char *fields[ADDR_EDIT_FIELDS];
    bool empty = true;
    for (int i = 0; i < ADDR_EDIT_FIELDS; i++) {
        vals[i] = (i == ADDR_NOTE ? note_->toPlainText() : field_[i]->text()).trimmed().toUtf8();
        fields[i] = vals[i].constData();
        empty = empty && vals[i].isEmpty();
    }
    dirty_ = false;
    if (empty && cur_ < 0) {
        return true;
    }
    int rec = cur_;
    if (rec >= 0) {
        if (!addr_db_set(rec, fields)) {
            QMessageBox::warning(this, tr("Address"), tr("Not enough memory for this change."));
            return false;
        }
    } else if ((rec = addr_db_add(fields)) < 0) {
        QMessageBox::warning(this, tr("Address"), tr("The address book is full."));
        return false;
    }
    if (addr_db_private(rec) != private_->isChecked()) {
        addr_db_set_private(rec, private_->isChecked());
    }
    QString uid = QString::fromUtf8(addr_db_field(rec, ADDR_UID));
    int r = addr_db_save();
    if (r < 0) {
        QMessageBox::warning(this, tr("Address"),
                             tr("Saving PDA/contacts.vcf failed (%1).").arg(r));
        return false;
    }
    // A record picked in the list while this one was saved: keep that choice.
    QListWidgetItem *picked = list_->currentItem();
    int pickedRec = picked ? picked->data(Qt::UserRole).toInt() : -1;
    QString pickedUid = pickedRec >= 0 && pickedRec != cur_
                            ? QString::fromUtf8(addr_db_field(pickedRec, ADDR_UID))
                            : uid;
    fill(pickedUid);
    return true;
}

void ContactsTab::newContact()
{
    if (!saveCurrent()) {
        return;
    }
    filling_ = true;
    list_->setCurrentItem(nullptr);
    filling_ = false;
    show(-1);
    field_[ADDR_LAST]->setFocus();
}

void ContactsTab::deleteContact()
{
    if (cur_ < 0 || Card::instance().use(Card::Address) < 0) {
        return;
    }
    char name[160];
    addr_db_name(cur_, name, sizeof(name));
    if (QMessageBox::question(this, tr("Address"), tr("Delete %1?").arg(QString::fromUtf8(name))) !=
        QMessageBox::Yes) {
        return;
    }
    addr_db_remove(cur_);
    dirty_ = false;
    int r = addr_db_save();
    if (r < 0) {
        QMessageBox::warning(this, tr("Address"),
                             tr("Saving PDA/contacts.vcf failed (%1).").arg(r));
    }
    cur_ = -1;
    fill();
}
