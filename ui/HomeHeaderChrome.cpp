#include "HomeHeaderChrome.h"

#include "ToolFrame.h"
#include "UiTheme.h"
#include "theme/ThemeColorMath.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <algorithm>

HomeHeaderChrome::HomeHeaderChrome(QWidget* parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("homeBentoHero"));
    setMinimumWidth(0);
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(12, 6, 8, 6);
    row->setSpacing(10);
    m_icon = new QLabel(this);
    m_icon->setFixedSize(28, 28);
    m_icon->setAlignment(Qt::AlignCenter);
    m_title = new QLabel(this);
    m_title->setTextFormat(Qt::PlainText);
    m_count = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, this);
    m_count->setWordWrap(false);
    m_studioBtn = ui::flatButton(this, "homeHeroStudioBtn");
    connect(m_studioBtn, &QPushButton::clicked, this, &HomeHeaderChrome::openThemeStudioRequested);
    row->addWidget(m_icon);
    row->addWidget(m_title);
    row->addWidget(m_count);
    row->addStretch(1);
    row->addWidget(m_studioBtn);
}

void HomeHeaderChrome::setToolCount(const int count)
{
    m_toolCount = count;
    m_count->setText(tr("%1 tools").arg(count));
}

void HomeHeaderChrome::retranslate()
{
    m_title->setText(tr("Mojibox"));
    m_studioBtn->setText(tr("Theme Studio"));
    setToolCount(m_toolCount);
}

void HomeHeaderChrome::refreshThemeStyles()
{
    const auto p = ui::activePalette();
    const auto m = ui::activeMetrics();
    setStyleSheet(QStringLiteral(
        "QFrame#homeBentoHero { background: %1; border: %2px solid %3; border-radius: %4px; }")
        .arg(theme::ThemeColorMath::blend(p.surfaceBg, p.primaryTint, 0.72).name())
        .arg(std::max(1, m.borderWidth))
        .arg(theme::ThemeColorMath::blend(p.border, p.primary, 0.35).name())
        .arg(m.radiusLg));
    m_icon->setPixmap(ui::appIcon().pixmap(QSize(26, 26), std::max<qreal>(1.0, devicePixelRatioF())));
    m_title->setFont(ui::headingFont(12, true));
    m_title->setStyleSheet(QStringLiteral("background: transparent; color: %1;").arg(p.textPrimary.name()));
}
