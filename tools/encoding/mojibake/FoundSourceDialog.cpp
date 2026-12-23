#include "FoundSourceDialog.h"
#include "MojibakeAi.h"
#include "RecoveryWorkspace.h"
#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrentRun>
using namespace mojibake;
FoundSourceDialog::FoundSourceDialog(std::shared_ptr<const LossyRecovery> base, const bool overAi, const QString& pasted, QWidget* parent)
    : QDialog(parent), m_base(std::move(base)) {
    m_result.overAi = overAi;
    if (parent && parent->testAttribute(Qt::WA_DontShowOnScreen)) setAttribute(Qt::WA_DontShowOnScreen);
    setObjectName("foundSourceDialog");
    setWindowTitle(tr("Use a found original")); resize(680, 560);
    auto* layout = new QVBoxLayout(this);
    const auto label = [this, layout](const QString& text) {
        auto* l = new QLabel(text, this);
        l->setTextFormat(Qt::PlainText); l->setWordWrap(true); layout->addWidget(l);
        return l;
    };
    label(tr("Not found yet? Look for it with a few phrases that survived complete. Pressing the button opens your browser and sends this line, and nothing else, to the search engine. Check it for private words first."));
    layout->addWidget(searchRow());
    label(tr("Paste the original, or any text that contains part of it, such as a web page. Extra text does no harm. It is compared on this computer and not sent anywhere."));
    label(overAi ? tr("Matching parts go into the AI result; the rest of it stays as it is.")
                 : tr("Matching parts go into the local result. To keep AI fills as well, select the AI result first."));
    m_text = new QPlainTextEdit(this); m_text->setObjectName("foundSourceText"); layout->addWidget(m_text, 1);
    m_status = label({}); m_status->setObjectName("foundSourceStatus");
    m_status->setMinimumHeight(m_status->fontMetrics().lineSpacing() * 4);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_use = buttons->button(QDialogButtonBox::Ok); m_use->setText(tr("Use matching parts")); m_use->setObjectName("foundSourceUse"); m_use->setEnabled(false);
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Cancel"));
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    m_delay.setSingleShot(true); m_delay.setInterval(300);
    connect(&m_delay, &QTimer::timeout, this, &FoundSourceDialog::check);
    connect(m_text, &QPlainTextEdit::textChanged, this, [this] {
        // The shown result no longer belongs to the text.
        if (m_cancel) m_cancel->store(true);
        m_use->setEnabled(false); m_result.match.reset();
        m_status->setText(m_text->document()->isEmpty() ? QString() : tr("Comparing…"));
        m_delay.start();
    });
    connect(&m_watcher, &QFutureWatcher<SourceMatch>::finished, this, [this] {
        const auto match = m_watcher.result();
        if (match.cancelled || m_checking != m_text->toPlainText()) return;
        show(match);
    });
    m_text->setPlainText(pasted);
    m_text->setFocus();
}
FoundSourceDialog::~FoundSourceDialog() {
    if (m_cancel) m_cancel->store(true);
    static_cast<void>(m_watcher.disconnect(this));
}
QWidget* FoundSourceDialog::searchRow() {
    auto* row = new QWidget(this);
    auto* layout = new QHBoxLayout(row); layout->setContentsMargins(0, 0, 0, 0);
    m_query = new QLineEdit(row); m_query->setObjectName("foundSourceQuery"); m_query->setMaxLength(100);
    m_query->setPlaceholderText(tr("Words to search for")); m_query->setAccessibleName(m_query->placeholderText());
    auto* other = new QPushButton(tr("Other phrases"), row); other->setObjectName("foundSourceOtherPhrases");
    m_engine = new QComboBox(row); m_engine->setObjectName("foundSourceEngine"); m_engine->setAccessibleName(tr("Search engine"));
    m_engine->addItem(tr("Bing"), QStringLiteral("https://www.bing.com/search?q="));
    m_engine->addItem(tr("Baidu"), QStringLiteral("https://www.baidu.com/s?wd="));
    m_engine->addItem(tr("Google"), QStringLiteral("https://www.google.com/search?q="));
    auto* go = new QPushButton(tr("Search in the browser"), row); go->setObjectName("foundSourceSearch");
    layout->addWidget(m_query, 1); layout->addWidget(other); layout->addWidget(m_engine); layout->addWidget(go);
    go->setDefault(true);  // Enter in the line searches; it must not accept the dialog
    connect(m_query, &QLineEdit::textChanged, go, [go](const QString& text) { go->setEnabled(!text.trimmed().isEmpty()); });
    connect(other, &QPushButton::clicked, this, &FoundSourceDialog::suggestSearch);
    connect(go, &QPushButton::clicked, this, &FoundSourceDialog::search);
    go->setEnabled(false);
    m_phrases = LossySourceMatch::searchPhrases(*m_base, SearchPhrases * SearchSets);
    other->setVisible(m_phrases.size() > SearchPhrases);
    suggestSearch();
    return row;
}
void FoundSourceDialog::suggestSearch() {
    // A short text may leave a word or less, which would find anything: better to let the user type.
    if (m_phrases.join(QString()).size() < FewCharacters) return;
    QStringList quoted;
    for (const auto& phrase : m_phrases.mid(m_nextPhrase, SearchPhrases)) quoted << u'"' + phrase + u'"';
    m_nextPhrase += SearchPhrases;
    if (m_nextPhrase >= m_phrases.size()) m_nextPhrase = 0;
    m_query->setText(quoted.join(u' ')); m_query->setCursorPosition(0);
}
void FoundSourceDialog::search() {
    const auto query = m_query->text().trimmed();
    if (query.isEmpty()) return;
    const auto url = QUrl::fromEncoded(m_engine->currentData().toString().toLatin1() + QUrl::toPercentEncoding(query), QUrl::StrictMode);
    if (!QDesktopServices::openUrl(url)) m_status->setText(tr("The browser could not be opened. Copy the words and search for them yourself."));
}
void FoundSourceDialog::check() {
    m_checking = m_text->toPlainText();
    if (m_checking.trimmed().isEmpty()) { m_status->clear(); return; }
    m_cancel = std::make_shared<std::atomic_bool>(false);
    // The worker owns copies only; a closed dialog just drops its answer.
    m_watcher.setFuture(QtConcurrent::run([base = m_base, text = m_checking, cancel = m_cancel] { return LossySourceMatch::apply(*base, text, cancel); }));
}
QStringList FoundSourceDialog::summary(const SourceMatch& match) {
    int lost = 0;
    for (const char e : match.recovery.evidence) {
        const auto kind = static_cast<CharEvidence>(e);
        lost += kind == CharEvidence::Unknown || kind == CharEvidence::Guided || kind == CharEvidence::Agreed;
    }
    QStringList lines{tr("Fits in %1 places and supplies %2 of the %3 characters that lost all their bytes.").arg(match.adopted.size()).arg(match.filled).arg(lost)};
    if (match.differences) lines << tr("It visibly differs in %1 places; those are left as they were.").arg(match.differences);
    if (match.differences > FewDifferences && match.differences * DifferentVersion > match.filled)
        lines << tr("With this many differences it may be another version. Check the supplied characters before relying on them.");
    lines << tr("Fitting the bytes is not proof: a different wording cannot be noticed where no byte survived.");
    return lines;
}
void FoundSourceDialog::show(const SourceMatch& match) {
    if (!match.success) { m_status->setText(tr("This result cannot be compared with a found text.")); return; }
    if (match.adopted.isEmpty()) {
        m_status->setText(tr("No part of this text fits the surviving bytes. It may be a different text, a version in other characters (such as Traditional Chinese), or too short to tell."));
        return;
    }
    m_status->setText(summary(match).join('\n'));
    m_result.pasted = m_checking;
    m_result.match = std::make_shared<const SourceMatch>(match);
    m_use->setEnabled(true);
}
std::optional<FoundSource> FoundSourceDialog::ask(QWidget* parent, const std::shared_ptr<const LossyRecovery>& local, const MojibakeAi* ai, const QString& pasted) {
    if (!local) return std::nullopt;
    const auto refined = ai ? ai->recovery() : nullptr;
    QPointer<FoundSourceDialog> dialog(new FoundSourceDialog(refined ? refined : local, refined != nullptr, pasted, parent));
    const bool accepted = dialog->exec() == QDialog::Accepted;
    if (!dialog) return std::nullopt;  // the page was closed underneath it
    const auto found = dialog->result();
    delete dialog.data();
    return accepted && found.match ? std::optional(found) : std::nullopt;
}
WorkspaceCandidate FoundSourceDialog::card(const FoundSource& found) {
    WorkspaceCandidate w;
    w.title = tr("With the found original");
    w.badge = tr("Compared");
    const auto& m = *found.match;
    w.subtitle = m.differences ? tr("%1 characters supplied, %2 differences").arg(m.filled).arg(m.differences) : tr("%1 characters supplied").arg(m.filled);
    w.text = m.recovery.text;
    w.evidence = m.recovery.evidence;
    for (const auto& s : m.adopted)
        for (auto i = s.textBegin; i < s.textEnd; ++i)
            if (static_cast<CharEvidence>(w.evidence[i]) != CharEvidence::Exact) w.evidence[i] = EvidenceView::FoundMark;
    return w;
}
QStringList FoundSourceDialog::explanation(const FoundSource& found) {
    return QStringList{found.overAi ? tr("A text you pasted was compared with the damaged text and put into the AI result.")
                                    : tr("A text you pasted was compared with the damaged text and put into the local result."),
                       tr("It was damaged in the same way, and only parts whose damage is identical were used. The result still reproduces the damaged text exactly.")}
           + summary(*found.match);
}
