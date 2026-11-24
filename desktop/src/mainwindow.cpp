#include "mainwindow.h"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QFileDialog>
#include <QKeySequence>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QSettings>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabWidget>
#include <QToolBar>

#include "calendartab.h"
#include "card.h"
#include "contactstab.h"
#include "memotab.h"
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
    file->addAction(quit);
    menuBar()->addMenu(tr("&Help"))->addAction(about);
    QToolBar *tb = addToolBar(tr("Main"));
    tb->setObjectName("main");
    tb->setMovable(false);
    tb->addAction(open);
    tb->addAction(reloadAct);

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
    lastTab_ = tabs_->currentIndex();
    static_cast<Tab *>(tabs_->currentWidget())->activate(true);
    return true;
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
