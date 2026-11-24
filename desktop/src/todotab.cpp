#include "todotab.h"

#include <QDate>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include "card.h"

namespace
{
enum { COL_DONE, COL_PRIO, COL_DUE, COL_TEXT, COL_PRIV, COLS };
}

TodoTab::TodoTab(QWidget *parent) : Tab(parent)
{
    banner_ = makeBanner(this);
    table_ = new QTableWidget(0, COLS, this);
    table_->setHorizontalHeaderLabels(
        {tr("Done"), tr("Priority"), tr("Due"), tr("Item"), tr("Private")});
    table_->horizontalHeader()->setSectionResizeMode(COL_TEXT, QHeaderView::Stretch);
    table_->verticalHeader()->hide();
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setToolTip(tr("Priority 1 (highest) to 5. Due: YYYY-MM-DD, or empty."));
    new_ = new QPushButton(tr("&New Item"), this);
    delete_ = new QPushButton(tr("&Delete"), this);
    purge_ = new QPushButton(tr("&Purge Done"), this);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(new_);
    buttons->addWidget(delete_);
    buttons->addWidget(purge_);
    buttons->addStretch();
    auto *lay = new QVBoxLayout(this);
    lay->addWidget(banner_);
    lay->addWidget(table_);
    lay->addLayout(buttons);

    connect(table_, &QTableWidget::cellChanged, this, &TodoTab::cellChanged);
    connect(new_, &QPushButton::clicked, this, &TodoTab::addItem);
    connect(delete_, &QPushButton::clicked, this, &TodoTab::deleteItem);
    connect(purge_, &QPushButton::clicked, this, &TodoTab::purgeDone);
}

void TodoTab::activate(bool reload)
{
    int n = Card::instance().use(Card::ToDo, reload);
    if (n < 0) {
        setBanner(banner_, tr("Cannot read the to-do list (%1).").arg(n));
    }
    fill();
}

void TodoTab::fill(const QString &selectId)
{
    filling_ = true;
    bool ok = Card::instance().current() == Card::ToDo;
    bool writable = ok && todo_db_writable();
    if (ok && !writable) {
        setBanner(banner_, tr("PDA/todo.json could not be read completely (a typo in the "
                              "file?). It is shown read-only and will not be overwritten."));
    } else if (ok) {
        setBanner(banner_, {});
    }
    int n = ok ? todo_db_count() : 0;
    table_->setRowCount(n);
    int selectRow = -1;
    for (int i = 0; i < n; i++) {
        const todo_t *t = todo_db_get(i);
        auto check = [&](bool on) {
            auto *it = new QTableWidgetItem;
            it->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            it->setCheckState(on ? Qt::Checked : Qt::Unchecked);
            return it;
        };
        table_->setItem(i, COL_DONE, check(t->done));
        table_->setItem(i, COL_PRIO, new QTableWidgetItem(QString::number(t->priority)));
        table_->setItem(i, COL_DUE,
                        new QTableWidgetItem(t->due == TODO_NO_DUE
                                                 ? QString()
                                                 : fromDays(t->due).toString(Qt::ISODate)));
        table_->setItem(i, COL_TEXT, new QTableWidgetItem(QString::fromUtf8(t->text)));
        table_->setItem(i, COL_PRIV, check(t->priv));
        if (!writable) {
            for (int c = 0; c < COLS; c++) {
                table_->item(i, c)->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            }
        }
        if (!selectId.isEmpty() && selectId == QString::fromUtf8(t->id)) {
            selectRow = i;
        }
    }
    new_->setEnabled(writable);
    delete_->setEnabled(writable);
    purge_->setEnabled(writable);
    if (selectRow >= 0) {
        table_->selectRow(selectRow);
        table_->scrollToItem(table_->item(selectRow, COL_TEXT));
    }
    filling_ = false;
    emit status(tr("%n to-do item(s)", nullptr, n));
}

bool TodoTab::save()
{
    int r = todo_db_save();
    if (r < 0) {
        QMessageBox::warning(this, tr("To Do"), tr("Saving PDA/todo.json failed (%1).").arg(r));
        return false;
    }
    return true;
}

void TodoTab::cellChanged(int row, int col)
{
    if (filling_ || Card::instance().use(Card::ToDo) < 0 || row >= todo_db_count()) {
        return;
    }
    todo_t *t = todo_db_get(row);
    QTableWidgetItem *it = table_->item(row, col);
    QString v = it->text().trimmed();
    switch (col) {
    case COL_DONE:
        t->done = it->checkState() == Qt::Checked;
        break;
    case COL_PRIV:
        t->priv = it->checkState() == Qt::Checked;
        break;
    case COL_PRIO: {
        int p = v.toInt();
        t->priority = (uint8_t)(p < 1 ? 1 : p > 5 ? 5 : p);
        break;
    }
    case COL_DUE: {
        QDate d = QDate::fromString(v, Qt::ISODate);
        if (v.isEmpty()) {
            t->due = TODO_NO_DUE;
        } else if (d.isValid()) {
            t->due = toDays(d);
        } else {
            QMessageBox::information(this, tr("To Do"),
                                     tr("Write the date as YYYY-MM-DD, or leave it empty."));
        }
        break;
    }
    case COL_TEXT: {
        QByteArray b = v.toUtf8();
        if (b.isEmpty()) {
            QMessageBox::information(this, tr("To Do"), tr("An item needs some text."));
        } else {
            snprintf(t->text, sizeof(t->text), "%s", b.constData());
        }
        break;
    }
    }
    QString id = QString::fromUtf8(t->id);
    todo_db_resort(row);
    save();
    fill(id);
}

void TodoTab::addItem()
{
    if (Card::instance().use(Card::ToDo) < 0) {
        return;
    }
    todo_t t{};
    snprintf(t.text, sizeof(t.text), "%s", tr("New item").toUtf8().constData());
    t.priority = 1;
    t.due = TODO_NO_DUE;
    int at = todo_db_add(&t);
    if (at < 0) {
        QMessageBox::warning(this, tr("To Do"), tr("The list is full (%1 items).").arg(TODO_MAX));
        return;
    }
    QString id = QString::fromUtf8(todo_db_get(at)->id);
    save();
    fill(id);
    for (int r = 0; r < table_->rowCount(); r++) {
        if (table_->item(r, COL_TEXT)->isSelected()) {
            table_->editItem(table_->item(r, COL_TEXT));
            break;
        }
    }
}

void TodoTab::deleteItem()
{
    QList<int> rows;
    for (const auto &r : table_->selectionModel()->selectedRows()) {
        rows << r.row();
    }
    if (rows.isEmpty() || Card::instance().use(Card::ToDo) < 0) {
        return;
    }
    if (QMessageBox::question(this, tr("To Do"), tr("Delete %n item(s)?", nullptr, rows.size())) !=
        QMessageBox::Yes) {
        return;
    }
    std::sort(rows.begin(), rows.end(), std::greater<int>());
    for (int r : rows) {
        todo_db_remove(r);
    }
    save();
    fill();
}

void TodoTab::purgeDone()
{
    if (Card::instance().use(Card::ToDo) < 0) {
        return;
    }
    if (QMessageBox::question(this, tr("To Do"), tr("Delete all completed items?")) !=
        QMessageBox::Yes) {
        return;
    }
    todo_db_purge_done();
    save();
    fill();
}
