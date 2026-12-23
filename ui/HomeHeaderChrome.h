#pragma once

#include <QFrame>

class QLabel;
class QPushButton;

// The one-line banner above the "bento" home view. Other views start with the search box.
class HomeHeaderChrome : public QFrame {
    Q_OBJECT

public:
    explicit HomeHeaderChrome(QWidget* parent = nullptr);

    void setToolCount(int count);
    void retranslate();
    void refreshThemeStyles();

signals:
    void openThemeStudioRequested();

private:
    int m_toolCount = 0;
    QLabel* m_icon = nullptr;
    QLabel* m_title = nullptr;
    QLabel* m_count = nullptr;
    QPushButton* m_studioBtn = nullptr;
};
