// Almanac Desktop — the companion app for the Almanac handheld (CLAUDE.md, Phase 11).
#include <QApplication>
#include <QCommandLineParser>
#include <QSettings>
#include <QTabWidget>
#include <QTimer>

#include "mainwindow.h"

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName("Almanac Desktop");
    QApplication::setOrganizationName("Almanac");
    QApplication::setApplicationVersion(ALMANAC_DESKTOP_VERSION);

    QCommandLineParser args;
    args.setApplicationDescription(
        QApplication::tr("View and edit an Almanac card's date book, contacts, to-dos and memos."));
    args.addHelpOption();
    args.addVersionOption();
    args.addPositionalArgument("folder", QApplication::tr("The card, or a folder holding PDA/"));
    // For checking the window without a screen (QT_QPA_PLATFORM=offscreen).
    QCommandLineOption shot("screenshot", QApplication::tr("Save the window as FILE and quit."),
                            "FILE");
    QCommandLineOption tab("tab", QApplication::tr("Show tab N (0-3) first."), "N");
    QCommandLineOption syncOpt("sync", QApplication::tr("Sync with the card CARD first."), "CARD");
    args.addOption(syncOpt);
    args.addOption(shot);
    args.addOption(tab);
    args.process(app);

    MainWindow w;
    w.show();
    QString folder = args.positionalArguments().value(0);
    if (folder.isEmpty()) {
        folder = QSettings().value("card/last").toString();
        if (!folder.isEmpty()) {
            w.openCard(folder, false); // quietly: the card may not be plugged in
        }
    } else {
        w.openCard(folder);
    }
    if (args.isSet(tab)) {
        if (auto *tabs = w.findChild<QTabWidget *>()) {
            tabs->setCurrentIndex(args.value(tab).toInt());
        }
    }
    if (args.isSet(syncOpt)) {
        w.syncWithCard(args.value(syncOpt));
    }
    if (args.isSet(shot)) {
        QTimer::singleShot(300, &w, [&] {
            QWidget *top = QApplication::activeModalWidget();
            (top ? top : &w)->grab().save(args.value(shot));
            app.quit();
        });
    }
    return app.exec();
}
