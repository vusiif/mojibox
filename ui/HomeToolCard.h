#pragma once

#include "tool/ToolDescriptor.h"

#include <QFrame>
#include <QString>
#include <functional>

class QLabel;
class QToolButton;
class QVBoxLayout;

struct HomeToolEntry {
    ToolDescriptor descriptor;
    QString groupId;
    QString groupName;
    int globalIndex = 0;
};

class HomeToolCard : public QFrame {
    Q_OBJECT

public:
    HomeToolCard(const HomeToolEntry& entry, bool pinned, const QString& objectNamePrefix,
                 const QString& viewMode, QWidget* parent = nullptr);

    QToolButton* pinButton() const { return m_pinButton; }
    const QString& toolId() const { return m_entry.descriptor.id; }
    void setViewMode(const QString& mode);
    void setPinned(bool pinned);
    void retranslate();
    void refreshTheme();

    std::function<void()> onActivated;

protected:
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    // Views whose cards are one line: icon, name and pin. The description is in the tooltip.
    bool singleLine() const { return m_viewMode == QLatin1String("list"); }
    void applyViewModeLayout();
    void elideTexts();
    void updatePinVisuals();

    HomeToolEntry m_entry;
    bool m_pinned = false;
    bool m_pressed = false;
    QString m_viewMode = QStringLiteral("cards");
    QString m_title;
    QString m_description;
    QVBoxLayout* m_layout = nullptr;
    QLabel* m_iconBadge = nullptr;
    QLabel* m_indexBadge = nullptr;
    QLabel* m_titleLabel = nullptr;
    QLabel* m_descLabel = nullptr;
    QToolButton* m_pinButton = nullptr;
};
