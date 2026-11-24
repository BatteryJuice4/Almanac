// todotab.h — the To Do list (PDA/todo.json).
#pragma once

#include "tab.h"

class QTableWidget;
class QPushButton;

class TodoTab : public Tab
{
    Q_OBJECT
  public:
    explicit TodoTab(QWidget *parent = nullptr);
    void activate(bool reload) override;

  private:
    void fill(const QString &selectId = {});
    void cellChanged(int row, int col);
    void addItem();
    void deleteItem();
    void purgeDone();
    bool save();

    QLabel *banner_;
    QTableWidget *table_;
    QPushButton *new_, *delete_, *purge_;
    bool filling_ = false;
};
