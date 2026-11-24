// mainwindow.h — Almanac Desktop's window: one tab per app, on the card that is open.
#pragma once

#include <QMainWindow>

class QTabWidget;
class Tab;

class MainWindow : public QMainWindow
{
    Q_OBJECT
  public:
    explicit MainWindow(QWidget *parent = nullptr);
    // Opens a card or folder; false (after telling the user) if it has no Almanac data.
    bool openCard(const QString &folder, bool ask = true);

  protected:
    void closeEvent(QCloseEvent *e) override;

  private:
    void chooseCard();
    void reload();
    void tabChanged(int index);

    QTabWidget *tabs_;
    int lastTab_ = -1;
};
