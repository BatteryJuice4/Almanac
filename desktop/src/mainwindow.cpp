#include "mainwindow.h"

#include <QAction>
#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QCloseEvent>
#include <QFileDialog>
#include <QKeySequence>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabWidget>
#include <QToolBar>

#include "calendartab.h"
#include "card.h"
#include "contactstab.h"
#include "memotab.h"
#include "sync.h"
#include "todotab.h"

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    setWindowTitle(tr("Almanac Desktop"));
    tabs_ = new QTabWidget(this);
    Tab *pages[] = {new CalendarTab(tabs_), new ContactsTab(tabs_), new TodoTab(tabs_),
                    new MemoTab(tabs_)};
    const char *names[] = {QT_TR_NOOP("Date Book"), QT_TR_NOOP("Address"), QT_TR_NOOP("To Do"),
                           QT_TR_NOOP("Memos")};
    for (int i = 0; i < 4; i++) {
        tabs_->addTab(pages[i], tr(names[i]));
        connect(pages[i], &Tab::status, this,
                [this](const QString &s) { statusBar()->showMessage(s); });
    }
    tabs_->setEnabled(false);
    setCentralWidget(tabs_);

    auto *open = new QAction(tr("&Open Card or Folder…"), this);
    open->setShortcut(QKeySequence::Open);
    connect(open, &QAction::triggered, this, &MainWindow::chooseCard);
    auto *reloadAct = new QAction(tr("&Reload"), this);
    reloadAct->setShortcut(QKeySequence::Refresh);
    reloadAct->setToolTip(tr("Read the files again (after the device or another program "
                             "changed them)"));
    connect(reloadAct, &QAction::triggered, this, &MainWindow::reload);
    syncAct_ = new QAction(tr("&Sync with Card…"), this);
    syncAct_->setShortcut(QKeySequence(tr("Ctrl+Shift+S")));
    syncAct_->setToolTip(tr("Copy changes both ways between this folder (the copy on the PC) "
                            "and the device's card"));
    syncAct_->setEnabled(false);
    connect(syncAct_, &QAction::triggered, this, [this] { syncWithCard(); });
    auto *quit = new QAction(tr("&Quit"), this);
    quit->setShortcut(QKeySequence::Quit);
    connect(quit, &QAction::triggered, this, &QWidget::close);
    auto *about = new QAction(tr("&About Almanac Desktop"), this);
    connect(about, &QAction::triggered, this, [this] {
        QMessageBox::about(this, tr("About Almanac Desktop"),
                           tr("<b>Almanac Desktop</b> %1<br>The companion app for the Almanac "
                              "handheld: view and edit its date book, contacts, to-do list "
                              "and memos on a card or in a folder.<br><br>Built with Qt %2 "
                              "(LGPLv3).")
                               .arg(ALMANAC_DESKTOP_VERSION, qVersion()));
    });

    QMenu *file = menuBar()->addMenu(tr("&File"));
    file->addAction(open);
    file->addAction(reloadAct);
    file->addSeparator();
    file->addAction(syncAct_);
    file->addSeparator();
    file->addAction(quit);
    menuBar()->addMenu(tr("&Help"))->addAction(about);
    QToolBar *tb = addToolBar(tr("Main"));
    tb->setObjectName("main");
    tb->setMovable(false);
    tb->addAction(open);
    tb->addAction(reloadAct);
    tb->addAction(syncAct_);

    connect(tabs_, &QTabWidget::currentChanged, this, &MainWindow::tabChanged);
    statusBar()->showMessage(tr("Open a card (or a folder holding its PDA folder) to begin."));

    QSettings s;
    if (!restoreGeometry(s.value("window/geometry").toByteArray())) {
        resize(980, 680);
    }
}

bool MainWindow::openCard(const QString &folder, bool ask)
{
    if (Card::instance().isOpen() && lastTab_ >= 0 &&
        !static_cast<Tab *>(tabs_->widget(lastTab_))->leave()) {
        return false;
    }
    QString state = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QString why;
    bool create = false;
    if (Card::findRoot(folder).isEmpty()) {
        if (!ask) {
            return false;
        }
        if (QMessageBox::question(this, tr("Almanac Desktop"),
                                  tr("%1 has no Almanac data yet. Start a new PDA folder "
                                     "there?")
                                      .arg(folder)) != QMessageBox::Yes) {
            return false;
        }
        create = true;
    }
    if (!Card::instance().open(folder, state, create, &why)) {
        QMessageBox::warning(this, tr("Almanac Desktop"), why);
        return false;
    }
    QSettings().setValue("card/last", Card::instance().root());
    setWindowTitle(tr("%1 — Almanac Desktop").arg(Card::instance().root()));
    tabs_->setEnabled(true);
    syncAct_->setEnabled(true);
    lastTab_ = tabs_->currentIndex();
    static_cast<Tab *>(tabs_->currentWidget())->activate(true);
    return true;
}

bool MainWindow::leaveTab()
{
    return lastTab_ < 0 || static_cast<Tab *>(tabs_->widget(lastTab_))->leave();
}

void MainWindow::syncWithCard(const QString &cardArg)
{
    Card &c = Card::instance();
    if (!c.isOpen() || !leaveTab()) {
        return;
    }
    QSettings s;
    QString card = cardArg;
    if (card.isEmpty()) {
        card = QFileDialog::getExistingDirectory(
            this, tr("Sync with which card? (the card, or the folder that holds its PDA folder)"),
            s.value("sync/card").toString());
        if (card.isEmpty()) {
            return;
        }
    }
    QString cardRoot = Card::findRoot(card);
    if (cardRoot.isEmpty()) {
        QMessageBox::warning(this, tr("Sync"),
                             tr("%1 has no Almanac data (no PDA folder). Choose the device's "
                                "card.")
                                 .arg(card));
        return;
    }
    if (QDir(cardRoot).canonicalPath() == QDir(c.root()).canonicalPath()) {
        QMessageBox::warning(this, tr("Sync"),
                             tr("That is the folder open here. Sync copies changes between "
                                "a folder on the PC (open one with File ▸ Open) and the card."));
        return;
    }
    s.setValue("sync/card", cardRoot);

    // One sync state per PC copy, in the app's own folder (nothing extra on the card).
    QString key = QCryptographicHash::hash(QDir(c.root()).canonicalPath().toUtf8(),
                                           QCryptographicHash::Sha1)
                      .toHex()
                      .left(16);
    QString base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) +
                   "/sync/" + key + ".tsv";
    Sync sync(c.root(), cardRoot, base);
    bool merge = sync.firstSync();
    if (!merge) {
        QStringList odd = sync.unfamiliarKinds();
        if (!odd.isEmpty()) {
            QMessageBox box(QMessageBox::Question, tr("Sync"),
                            tr("This card does not look like the one synced last time (%1). "
                               "It may be another card, or one restored from an old backup.")
                                .arg(odd.join(", ")),
                            QMessageBox::NoButton, this);
            box.setInformativeText(tr("<b>Merge</b> copies what is missing on each side and "
                                      "deletes nothing. <b>Sync</b> also deletes, on the PC, "
                                      "what is no longer on the card."));
            QPushButton *mergeBtn = box.addButton(tr("Merge"), QMessageBox::AcceptRole);
            QPushButton *syncBtn = box.addButton(tr("Sync"), QMessageBox::DestructiveRole);
            box.addButton(QMessageBox::Cancel);
            box.setDefaultButton(mergeBtn);
            box.exec();
            if (box.clickedButton() != mergeBtn && box.clickedButton() != syncBtn) {
                static_cast<Tab *>(tabs_->currentWidget())->activate(true);
                return;
            }
            merge = box.clickedButton() == mergeBtn;
        }
    }

    QApplication::setOverrideCursor(Qt::WaitCursor);
    SyncResult r = sync.run(merge);
    QApplication::restoreOverrideCursor();
    static_cast<Tab *>(tabs_->currentWidget())->activate(true);

    QString summary;
    if (r.changes() == 0) {
        summary = tr("Everything was already the same on both sides.");
    } else {
        QStringList parts;
        if (r.toCard) {
            parts << tr("Copied to the card: %1").arg(r.toCard);
        }
        if (r.toPc) {
            parts << tr("Copied to the PC: %1").arg(r.toPc);
        }
        if (r.deletedCard) {
            parts << tr("Deleted on the card: %1").arg(r.deletedCard);
        }
        if (r.deletedPc) {
            parts << tr("Deleted on the PC: %1").arg(r.deletedPc);
        }
        if (r.conflicts) {
            parts << tr("Changed on both sides, both versions kept: %1").arg(r.conflicts);
        }
        summary = parts.join("\n");
    }
    statusBar()->showMessage(tr("Synced with %1.").arg(cardRoot));
    QMessageBox *box = new QMessageBox(r.ok() ? QMessageBox::Information : QMessageBox::Warning,
                                       tr("Sync"),
                                       (merge ? tr("Merged with the card.") : tr("Synced with the card.")) +
                                           "\n\n" + summary,
                                       QMessageBox::Ok, this);
    box->setAttribute(Qt::WA_DeleteOnClose);
    if (!r.ok()) {
        box->setInformativeText(tr("Some data could not be synced:\n") + r.errors.join("\n"));
    }
    if (!r.log.isEmpty()) {
        box->setDetailedText(r.log.join("\n"));
    }
    box->open();
}

void MainWindow::chooseCard()
{
    QString start = Card::instance().isOpen() ? Card::instance().root()
                                              : QSettings().value("card/last").toString();
    QString dir = QFileDialog::getExistingDirectory(
        this, tr("Open the card (or the folder that holds its PDA folder)"), start);
    if (!dir.isEmpty()) {
        openCard(dir);
    }
}

void MainWindow::reload()
{
    if (!Card::instance().isOpen()) {
        return;
    }
    auto *tab = static_cast<Tab *>(tabs_->currentWidget());
    if (tab->leave()) {
        tab->activate(true);
    }
}

void MainWindow::tabChanged(int index)
{
    if (!Card::instance().isOpen() || index == lastTab_) {
        return;
    }
    if (lastTab_ >= 0 && !static_cast<Tab *>(tabs_->widget(lastTab_))->leave()) {
        QSignalBlocker block(tabs_);
        tabs_->setCurrentIndex(lastTab_);
        return;
    }
    lastTab_ = index;
    // Another data set took over the shared memory: always load it afresh.
    static_cast<Tab *>(tabs_->widget(index))->activate(true);
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    if (Card::instance().isOpen() && lastTab_ >= 0 &&
        !static_cast<Tab *>(tabs_->widget(lastTab_))->leave()) {
        e->ignore();
        return;
    }
    QSettings().setValue("window/geometry", saveGeometry());
    e->accept();
}
