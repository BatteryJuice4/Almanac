// memotab.h — Memo Pad (PDA/memos/*.md).
#pragma once

#include "tab.h"

class QCheckBox;
class QListWidget;
class QPlainTextEdit;
class QPushButton;

class MemoTab : public Tab
{
    Q_OBJECT
  public:
    explicit MemoTab(QWidget *parent = nullptr);
    void activate(bool reload) override;
    bool leave() override;

  private:
    void fill(const QString &selectName = {});
    void show(int i);
    bool saveCurrent(); // false if the user cancelled or saving failed
    void newMemo();
    void deleteMemo();

    QLabel *banner_;
    QListWidget *list_;
    QPlainTextEdit *edit_;
    QCheckBox *private_;
    QPushButton *new_, *save_, *delete_;
    int cur_ = -1; // memo shown, -1 = a new one
    bool dirty_ = false;
    bool filling_ = false;
};
