// tab.h — one app's page in the main window.
#pragma once

#include <QLabel>
#include <QWidget>

class Tab : public QWidget
{
    Q_OBJECT
  public:
    using QWidget::QWidget;
    // The tab is shown (or the card changed): load its data set and fill the view.
    virtual void activate(bool reload) = 0;
    // Another tab (or card) is about to take over: save what is being edited. False if
    // it could not be saved and the user chose to stay.
    virtual bool leave()
    {
        return true;
    }

  signals:
    void status(const QString &text);

  protected:
    // A warning line shown above the tab's contents (empty hides it).
    static QLabel *makeBanner(QWidget *parent)
    {
        auto *l = new QLabel(parent);
        l->setWordWrap(true);
        l->setStyleSheet("QLabel { background: #fff3c4; color: #000; padding: 6px; }");
        l->hide();
        return l;
    }
    static void setBanner(QLabel *l, const QString &text)
    {
        l->setText(text);
        l->setVisible(!text.isEmpty());
    }
};
