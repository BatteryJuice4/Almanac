// mainwindow.h — Almanac Desktop's window: one tab per app, on the card that is open.
#pragma once

#include <QMainWindow>

class QAction;
class QTabWidget;
class Tab;

class MainWindow : public QMainWindow
{
    Q_OBJECT
  public:
    explicit MainWindow(QWidget *parent = nullptr);
    // Opens a card or folder; false (after telling the user) if it has no Almanac data.
    bool openCard(const QString &folder, bool ask = true);
    // Syncs the open folder (the PC's copy) with a card; asks for the card if empty.
    void syncWithCard(const QString &card = {});

  protected:
    void closeEvent(QCloseEvent *e) override;

  private:
    void chooseCard();
    void reload();
    void tabChanged(int index);
    bool leaveTab();

    QTabWidget *tabs_;
    int lastTab_ = -1;
    QAction *syncAct_;
};
