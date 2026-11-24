// contactstab.h — Address Book (PDA/contacts.vcf).
#pragma once

#include "tab.h"

class QCheckBox;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;

class ContactsTab : public Tab
{
    Q_OBJECT
  public:
    explicit ContactsTab(QWidget *parent = nullptr);
    void activate(bool reload) override;
    bool leave() override;

  private:
    void fill(const QString &selectUid = {});
    void show(int rec);
    bool saveCurrent();
    void newContact();
    void deleteContact();
    void markDirty();

    QLabel *banner_;
    QLineEdit *search_;
    QListWidget *list_;
    QWidget *form_;
    QLineEdit *field_[14]; // ADDR_LAST .. ADDR_COUNTRY (ADDR_NOTE, 14, is note_)
    QPlainTextEdit *note_;
    QCheckBox *private_;
    QLabel *info_;
    QPushButton *new_, *save_, *delete_;
    int cur_ = -1; // record shown, -1 = a new one
    bool dirty_ = false;
    bool filling_ = false;
};
