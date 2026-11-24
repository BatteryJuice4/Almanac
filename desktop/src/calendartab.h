// calendartab.h — Date Book (PDA/datebook.ics).
#pragma once

#include "tab.h"

class QCalendarWidget;
class QCheckBox;
class QDateEdit;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QTimeEdit;

class CalendarTab : public Tab
{
    Q_OBJECT
  public:
    explicit CalendarTab(QWidget *parent = nullptr);
    void activate(bool reload) override;
    bool leave() override;

  private:
    void fillDay(int selectEvent = -1);
    void markMonth();
    void show(int ev);
    bool saveCurrent();
    void newEvent();
    void deleteEvent();
    void markDirty();

    QLabel *banner_;
    QCalendarWidget *cal_;
    QListWidget *day_;
    QLineEdit *summary_;
    QDateEdit *date_;
    QCheckBox *untimed_;
    QTimeEdit *start_, *end_;
    QPlainTextEdit *note_;
    QCheckBox *private_;
    QLabel *repeat_;
    QPushButton *new_, *save_, *delete_;
    int cur_ = -1; // event shown, -1 = a new one
    bool dirty_ = false;
    bool filling_ = false;
};
