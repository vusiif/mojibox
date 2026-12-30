#include "RecoveryWorkspace.h"
#include "LossyGbkRecovery.h"
#include "ToolFrame.h"
#include <ElaScrollArea.h>
#include <ElaTheme.h>
#include <QButtonGroup>
#include <QEvent>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QSyntaxHighlighter>
#include <QTextBlock>
#include <QTextCursor>
#include <QVBoxLayout>
using mojibake::CharEvidence;
namespace {
QColor themeColor(const ElaThemeType::ThemeColor role) { return eTheme->getThemeColor(eTheme->getThemeMode(), role); }
bool darkTheme() { return eTheme->getThemeMode() == ElaThemeType::Dark; }
QString oneLine(QString text) {
    text.replace("\r\n", " ").replace('\n', ' ').replace('\r', ' ').replace('\t', ' ');
    return text.left(200);
}
QFont sized(QFont font, const int pixels, const bool bold = false) { font.setPixelSize(pixels); font.setBold(bold); return font; }
constexpr int TitlePixels = 13, NotePixels = 12, CardPadding = 7, LineGap = 2;
}
// ------------------------------------------------------------------ card
CandidateCard::CandidateCard(QWidget* parent) : ElaPushButton(parent) {
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setProperty("tbOwnHeight", true);
    setFixedHeight(CandidateCard::sizeHint().height());
    connect(eTheme, &ElaTheme::themeModeChanged, this, [this] { update(); });
}
QSize CandidateCard::sizeHint() const {
    const int note = QFontMetrics(sized(font(), NotePixels)).height();
    int height = 2 * CardPadding + QFontMetrics(sized(font(), TitlePixels, true)).height() + LineGap + note;
    if (!m_content.text.isEmpty()) height += LineGap + note + 6;
    return {200, height};
}
void CandidateCard::changeEvent(QEvent* event) {
    ElaPushButton::changeEvent(event);
    if (event->type() == QEvent::FontChange) setFixedHeight(CandidateCard::sizeHint().height());
}
void CandidateCard::setContent(const WorkspaceCandidate& content) {
    m_content = content;
    // Accessible names and tooltips carry what the custom painting shows.
    setToolTip(ui::plainToolTip(content.title + (content.subtitle.isEmpty() ? QString() : "\n" + content.subtitle)));
    setAccessibleName(content.title);
    setFixedHeight(CandidateCard::sizeHint().height());
    update();
}
void CandidateCard::enterEvent(QEnterEvent* event) { m_hover = true; update(); ElaPushButton::enterEvent(event); }
void CandidateCard::leaveEvent(QEvent* event) { m_hover = false; update(); ElaPushButton::leaveEvent(event); }
void CandidateCard::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    const bool on = isChecked();
    const QRectF frame = QRectF(rect()).adjusted(1, 1, -1, -1);
    QPainterPath shape; shape.addRoundedRect(frame, 7, 7);
    p.fillPath(shape, themeColor(ElaThemeType::BasicBase));
    if (on || m_hover) {
        QColor tint = themeColor(on ? ElaThemeType::PrimaryNormal : ElaThemeType::BasicHover);
        if (on) tint.setAlpha(darkTheme() ? 70 : 34);
        p.fillPath(shape, tint);
    }
    p.setPen(QPen(themeColor(on ? ElaThemeType::PrimaryNormal : ElaThemeType::BasicBorder), on ? 1.6 : 1.0));
    p.drawPath(shape);
    const QRect area = rect().adjusted(10, CardPadding, -10, -CardPadding);
    int top = area.top();
    // Title line with an optional badge.
    const QFont badgeFont = sized(font(), 11, true);
    int badgeWidth = 0;
    if (!m_content.badge.isEmpty()) {
        const QFontMetrics metrics(badgeFont);
        badgeWidth = metrics.horizontalAdvance(m_content.badge) + 12;
        const QRect badge(area.right() - badgeWidth + 1, top, badgeWidth, metrics.height() + 2);
        const bool accent = m_content.accentBadge;
        p.setPen(Qt::NoPen);
        p.setBrush(themeColor(accent ? ElaThemeType::PrimaryNormal : ElaThemeType::BasicBaseDeep));
        p.drawRoundedRect(badge, 4, 4);
        p.setFont(badgeFont);
        p.setPen(themeColor(accent ? ElaThemeType::BasicTextInvert : ElaThemeType::BasicText));
        p.drawText(badge, Qt::AlignCenter, m_content.badge);
    }
    const QFont titleFont = sized(font(), TitlePixels, true);
    const QFontMetrics titleMetrics(titleFont);
    p.setFont(titleFont);
    p.setPen(themeColor(ElaThemeType::BasicText));
    p.drawText(QRect(area.left(), top, area.width() - badgeWidth - 6, titleMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
               titleMetrics.elidedText(m_content.title, Qt::ElideRight, area.width() - badgeWidth - 6));
    top += titleMetrics.height() + LineGap;
    // Evidence summary and score.
    const QFont smallFont = sized(font(), NotePixels);
    const QFontMetrics smallMetrics(smallFont);
    p.setFont(smallFont);
    p.setPen(themeColor(ElaThemeType::BasicDetailsText));
    QString score;
    if (m_content.score >= 0) score = QString::number(m_content.score, 'f', 0);
    const int scoreWidth = score.isEmpty() ? 0 : smallMetrics.horizontalAdvance(score) + 6;
    p.drawText(QRect(area.left(), top, area.width() - scoreWidth, smallMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
               smallMetrics.elidedText(m_content.subtitle, Qt::ElideRight, area.width() - scoreWidth));
    if (!score.isEmpty()) p.drawText(QRect(area.right() - scoreWidth, top, scoreWidth, smallMetrics.height()), Qt::AlignRight | Qt::AlignVCenter, score);
    if (m_content.text.isEmpty()) return;
    top += smallMetrics.height() + LineGap;
    // Preview of the text itself.
    p.setPen(themeColor(ElaThemeType::BasicText));
    p.drawText(QRect(area.left(), top, area.width(), smallMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter,
               smallMetrics.elidedText(oneLine(m_content.text), Qt::ElideRight, area.width()));
    // Score bar: a quality index, not a probability.
    if (m_content.score >= 0) {
        const QRectF track(area.left(), area.bottom() - 2, area.width(), 3);
        p.setPen(Qt::NoPen);
        p.setBrush(themeColor(ElaThemeType::BasicBaseDeep));
        p.drawRoundedRect(track, 1.5, 1.5);
        p.setBrush(themeColor(ElaThemeType::PrimaryNormal));
        p.drawRoundedRect(QRectF(track.left(), track.top(), track.width() * std::clamp(m_content.score, 0.0, 100.0) / 100.0, 3), 1.5, 1.5);
    }
}
// ------------------------------------------------------------ preview
class EvidenceHighlighter : public QSyntaxHighlighter {
public:
    using QSyntaxHighlighter::QSyntaxHighlighter;
    QByteArray evidence;  // aligned with document positions
protected:
    void highlightBlock(const QString& text) override {
        if (evidence.isEmpty()) return;
        const int start = currentBlock().position();
        const bool dark = darkTheme();
        const auto at = [&](const int i) { return start + i < evidence.size() ? evidence[start + i] : static_cast<char>(CharEvidence::Exact); };
        for (int i = 0; i < text.size();) {
            const char e = at(i);
            int j = i + 1;
            while (j < text.size() && at(j) == e) ++j;
            if (e != static_cast<char>(CharEvidence::Exact)) {
                QTextCharFormat format;
                format.setBackground(EvidenceView::color(e, dark));
                if (e == EvidenceView::GuessMark) format.setUnderlineStyle(QTextCharFormat::DotLine);
                if (e == EvidenceView::DraftMark) format.setUnderlineStyle(QTextCharFormat::DashUnderline);
                setFormat(i, j - i, format);
            }
            i = j;
        }
    }
};
EvidenceView::EvidenceView(QWidget* parent) : ElaPlainTextEdit(parent), m_highlighter(new EvidenceHighlighter(document())) {
    setReadOnly(true);
    setUndoRedoEnabled(false);  // in-place changes are not the user's edits
    connect(eTheme, &ElaTheme::themeModeChanged, this, [this] { m_highlighter->rehighlight(); });
}
QColor EvidenceView::color(char evidence, const bool dark) {
    if (evidence == FoundMark) return dark ? QColor("#4A2F66") : QColor("#E6D6FB");
    if (evidence == GuessMark) return dark ? QColor("#6B2A55") : QColor("#FBCFE8");
    if (evidence == DoubtMark) return dark ? QColor("#70400F") : QColor("#FFD2A8");
    if (evidence == DraftMark) return dark ? QColor("#0F4F55") : QColor("#C9EFF0");
    switch (static_cast<CharEvidence>(evidence)) {
    case CharEvidence::Partial: return dark ? QColor("#5C4B12") : QColor("#FFEDB0");
    case CharEvidence::Guided: return dark ? QColor("#1E3D66") : QColor("#D3E6FF");
    // Voted characters: the stronger the green, the more replies agree.
    case CharEvidence::Agreed: return dark ? QColor("#25794A") : QColor("#8FDBA6");
    case CharEvidence::Majority: return dark ? QColor("#1B5233") : QColor("#C0EDCC");
    case CharEvidence::Minority: return dark ? QColor("#19382A") : QColor("#E4F8E9");
    case CharEvidence::Unknown: return dark ? QColor("#5E2A2A") : QColor("#FFD3D3");
    default: return {};
    }
}
qsizetype EvidenceView::show(const QString& text, const QByteArray& evidence, const qsizetype limit) {
    // Display only: CR LF becomes one line break so evidence stays aligned with
    // document positions. Copying and saving use the candidate text itself.
    QString shown; QByteArray marks;
    shown.reserve(std::min(text.size(), limit)); if (!evidence.isEmpty()) marks.reserve(shown.capacity());
    for (qsizetype i = 0; i < text.size() && shown.size() < limit; ++i) {
        QChar c = text[i];
        if (c == '\r') { if (i + 1 < text.size() && text[i + 1] == '\n') continue; c = '\n'; }
        if (shown.size() + 1 == limit && c.isHighSurrogate()) break;
        shown += c;
        if (!evidence.isEmpty()) marks += i < evidence.size() ? evidence[i] : static_cast<char>(CharEvidence::Exact);
    }
    const auto before = toPlainText();
    const auto old = m_highlighter->evidence;
    m_highlighter->evidence = marks;
    const auto sameShape = [&] {
        if (before.isEmpty() || before.size() != shown.size()) return false;
        for (qsizetype i = 0; i < shown.size(); ++i) if ((before[i] == '\n') != (shown[i] == '\n')) return false;
        return true;
    };
    if (!sameShape()) { setPlainText(shown); return shown.size(); }
    if (before != shown) {
        QTextCursor edit(document());
        edit.beginEditBlock();
        for (qsizetype i = 0; i < shown.size(); ++i) {
            if (before[i] == shown[i]) continue;
            qsizetype end = i + 1;
            while (end < shown.size() && before[end] != shown[end]) ++end;
            edit.setPosition(static_cast<int>(i)); edit.setPosition(static_cast<int>(end), QTextCursor::KeepAnchor);
            edit.insertText(shown.mid(i, end - i));
            i = end;
        }
        edit.endEditBlock();
    }
    // Edited blocks were coloured again already; the same characters may also have a new kind.
    if (old != marks)
        for (auto block = document()->begin(); block.isValid(); block = block.next())
            if (old.mid(block.position(), block.length()) != marks.mid(block.position(), block.length())) m_highlighter->rehighlightBlock(block);
    return shown.size();
}
// ---------------------------------------------------------- workspace
RecoveryWorkspace::RecoveryWorkspace(const QString& prefix, const QString& previewName, QWidget* parent) : QWidget(parent) {
    auto* layout = new QHBoxLayout(this); layout->setContentsMargins(0, 0, 0, 0); layout->setSpacing(12);
    const auto candidates = ui::makePane(this);
    m_list = candidates.widget; m_listTitle = candidates.title;
    m_scroll = new ElaScrollArea(m_list);
    ui::styleToolScrollArea(m_scroll);
    m_scroll->setMinimumHeight(150);
    auto* cards = new QWidget(m_scroll);
    m_scroll->setWidget(cards);
    cards->setAutoFillBackground(false); m_scroll->viewport()->setAutoFillBackground(false);
    auto* column = new QVBoxLayout(cards); column->setContentsMargins(0, 0, 0, 0); column->setSpacing(4);
    m_group = new QButtonGroup(this); m_group->setExclusive(true);
    for (int i = 0; i < Slots; ++i) {
        auto* card = new CandidateCard(cards);
        card->setObjectName(i < LocalSlots ? QString("%1Candidate%2").arg(prefix).arg(i + 1) : prefix + (i == AiSlot ? "AiCandidate" : i == FoundSlot ? "FoundCandidate" : "GuessCandidate"));
        card->setEnabled(false); card->hide();
        m_cards.append(card); m_group->addButton(card, i);
    }
    // The found original and the AI result sit above the local ones.
    column->addWidget(m_cards[FoundSlot]); column->addWidget(m_cards[AiSlot]); column->addWidget(m_cards[GuessSlot]);
    for (int i = 0; i < LocalSlots; ++i) column->addWidget(m_cards[i]);
    column->addStretch();
    candidates.body->addWidget(m_scroll, 1);
    m_list->setFixedWidth(240);
    layout->addWidget(m_list);
    const auto text = ui::makePane(this);
    m_previewTitle = text.title; m_actions = text.header; m_column = text.body;
    m_reading = new QWidget(text.widget);
    auto* reading = new QVBoxLayout(m_reading); reading->setContentsMargins(0, 0, 0, 0); reading->setSpacing(4);
    m_preview = new EvidenceView(m_reading); m_preview->setObjectName(previewName); m_preview->setMinimumHeight(150);
    reading->addWidget(m_preview, 1);
    m_legend = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, m_reading); m_legend->setTextFormat(Qt::RichText);
    m_stats = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, m_reading); m_stats->setObjectName(prefix + "EvidenceStats"); m_stats->setTextFormat(Qt::PlainText);
    reading->addWidget(m_legend); reading->addWidget(m_stats);
    m_column->addWidget(m_reading, 1);
    layout->addWidget(text.widget, 1);
    connect(m_group, &QButtonGroup::idClicked, this, [this](const int id) { select(id); });
    connect(eTheme, &ElaTheme::themeModeChanged, this, [this] { showSelected(); });
    retranslate();
}
ElaPushButton* RecoveryWorkspace::card(const int index) const { return index >= 0 && index < m_cards.size() ? m_cards[index] : nullptr; }
void RecoveryWorkspace::setDetails(QWidget* details) {
    m_details = details;
    m_details->hide();
    m_column->addWidget(m_details, 1);
}
void RecoveryWorkspace::showDetails(const bool on) {
    if (!m_details) return;
    ui::crossFade(m_details->parentWidget(), [this, on] {
        // Hide first: both at once would need more height than either.
        ui::setVisibleInPage(on ? m_reading : m_details, false);
        ui::setVisibleInPage(on ? m_details : m_reading, true);
    });
}
void RecoveryWorkspace::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    m_list->setFixedWidth(qBound(160, width() * 32 / 100, 280));
}
const WorkspaceCandidate* RecoveryWorkspace::candidate(const int index) const {
    if (index == AiSlot) return m_ai ? &*m_ai : nullptr;
    if (index == FoundSlot) return m_found ? &*m_found : nullptr;
    if (index == GuessSlot) return m_guess ? &*m_guess : nullptr;
    return index >= 0 && index < m_local.size() ? &m_local[index] : nullptr;
}
void RecoveryWorkspace::setCandidates(const QList<WorkspaceCandidate>& local, const WorkspaceCandidate* ai, const WorkspaceCandidate* found,
                                      const WorkspaceCandidate* guess) {
    m_local = local.mid(0, LocalSlots);
    m_ai = ai ? std::optional(*ai) : std::nullopt;
    m_found = found ? std::optional(*found) : std::nullopt;
    m_guess = guess ? std::optional(*guess) : std::nullopt;
    for (int i = 0; i < Slots; ++i) {
        const auto* content = candidate(i);
        auto* card = m_cards[i];
        card->setEnabled(content); card->setVisible(content);
        if (content) card->setContent(*content);
    }
    if (m_selected == GuessSlot && !m_guess && m_ai) m_selected = AiSlot;
    if (!candidate(m_selected)) m_selected = !m_local.isEmpty() ? 0 : m_ai ? AiSlot : -1;
    showSelected();
}
void RecoveryWorkspace::select(const int index) {
    if (!candidate(index)) return;
    const bool changed = index != m_selected;
    m_selected = index;
    showSelected();
    if (changed) emit selectionChanged(index);
}
void RecoveryWorkspace::showSelected() {
    m_group->setExclusive(false);
    for (int i = 0; i < Slots; ++i) m_cards[i]->setChecked(i == m_selected);
    m_group->setExclusive(true);
    if (m_selected >= 0 && m_selected != m_lastShown) m_scroll->ensureWidgetVisible(m_cards[m_selected], 0, 0);
    const auto* current = candidate(m_selected);
    if (!current) { m_preview->show({}, {}, m_limit); m_shown = 0; m_lastShown = -1; m_legend->clear(); m_stats->clear(); return; }
    // Re-showing the same card (for example as AI chunks arrive) keeps the reading position.
    const bool same = m_selected == m_lastShown;
    const int scroll = m_preview->verticalScrollBar()->value();
    m_shown = m_preview->show(current->text, current->evidence, m_limit);
    if (same) m_preview->verticalScrollBar()->setValue(scroll);
    m_lastShown = m_selected;
    QStringList legend, stats;
    const auto& e = current->evidence;
    const bool dark = darkTheme();
    const auto mark = [&](const char kind, const QString& name) {
        if (!e.contains(kind)) return;
        legend << QString("<span style=\"background:%1\">&nbsp;&nbsp;&nbsp;</span>&nbsp;%2").arg(EvidenceView::color(kind, dark).name(), name.toHtmlEscaped().replace(' ', "&nbsp;"));
    };
    const auto chip = [&](const CharEvidence kind, const QString& name) { mark(static_cast<char>(kind), name); };
    if (!e.isEmpty()) {
        chip(CharEvidence::Partial, tr("guessed from one surviving byte"));
        const auto doubtful = e.count(EvidenceView::DoubtMark);
        mark(EvidenceView::DoubtMark, tr("possibly misread"));
        const auto filled = std::ranges::count_if(e, [](const char c) { return mojibake::filledByAi(static_cast<CharEvidence>(c)); });
        const auto found = e.count(EvidenceView::FoundMark);
        const auto drafted = e.count(EvidenceView::DraftMark);
        const auto guessed = e.count(EvidenceView::GuessMark);
        mark(EvidenceView::FoundMark, tr("from the found original"));
        mark(EvidenceView::DraftMark, tr("provisional, still being written"));
        mark(EvidenceView::GuessMark, tr("made up by AI"));
        chip(CharEvidence::Agreed, tr("AI, nearly all replies agree"));
        chip(CharEvidence::Majority, tr("AI, half or more agree"));
        chip(CharEvidence::Minority, tr("AI, fewer agree"));
        chip(CharEvidence::Guided, tr("filled in by AI"));
        chip(CharEvidence::Unknown, tr("lost"));
        stats << tr("%1 certain, %2 guessed, %3 AI, %4 lost").arg(e.count(static_cast<char>(CharEvidence::Exact))).arg(e.count(static_cast<char>(CharEvidence::Partial)))
                     .arg(filled).arg(e.count(static_cast<char>(CharEvidence::Unknown)));
        if (doubtful) stats << tr("%1 possibly misread").arg(doubtful);
        if (found) stats << tr("%1 from the found original").arg(found);
        if (drafted) stats << tr("%1 provisional").arg(drafted);
        if (guessed) stats << tr("%1 made up by AI").arg(guessed);
        if (!current->note.isEmpty()) stats << current->note;
    }
    if (m_shown < current->text.size()) stats << tr("Preview shows the first %1 characters.").arg(m_shown);
    m_legend->setText(legend.join("&nbsp;&nbsp; "));
    m_legend->setVisible(!legend.isEmpty());
    m_stats->setText(stats.join("  "));
    m_stats->setVisible(!stats.isEmpty());
}
void RecoveryWorkspace::retranslate() { m_listTitle->setText(tr("Candidates")); m_previewTitle->setText(tr("Text")); showSelected(); }
void RecoveryWorkspace::changeEvent(QEvent* event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::LanguageChange) retranslate();
}
