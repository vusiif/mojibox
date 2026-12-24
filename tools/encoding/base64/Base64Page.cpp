#include "Base64Page.h"
#include "Base64Codec.h"
#include <ElaPlainTextEdit.h>
#include <ElaPushButton.h>
#include <QByteArrayView>
#include <QClipboard>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStringDecoder>
#include <QTextOption>
#include <QTimer>

namespace {
// Longer input is converted once typing pauses instead of on every key.
constexpr int kLongInput = 100'000;

// Base64 has no word breaks, and looking for them freezes the page for half a
// minute on a few hundred kilobytes. Such text may break anywhere.
void setWrap(QPlainTextEdit* edit, const bool base64, const qsizetype length)
{
    const auto mode = base64 || length > kLongInput ? QTextOption::WrapAnywhere : QTextOption::WrapAtWordBoundaryOrAnywhere;
    if (edit->wordWrapMode() != mode) edit->setWordWrapMode(mode);
}
}

Base64Page::Base64Page(QWidget* parent) : ToolPage(parent)
{
    setObjectName("base64Page");
    m_frame = new ui::ToolFrame(this);
    m_mode = new ui::Segmented(this);
    m_mode->add("encodeButton");
    m_mode->add("decodeButton");
    m_frame->setMode(m_mode);

    const auto editor = [this](ui::Pane& pane, const char* name) {
        pane = ui::makePane(m_frame->content());
        auto* edit = new ElaPlainTextEdit(pane.widget);
        edit->setObjectName(name);
        edit->setMinimumHeight(88);
        edit->setFont(ui::monoFont(11));
        pane.body->addWidget(edit, 1);
        return edit;
    };
    m_input = editor(m_inputPane, "inputText");
    m_output = editor(m_outputPane, "outputText");
    m_output->setReadOnly(true);
    m_paste = ui::flatButton(m_inputPane.widget, "pasteButton", ElaIconType::Paste);
    m_clear = ui::flatButton(m_inputPane.widget, "clearButton");
    m_reuse = ui::flatButton(m_outputPane.widget, "reuseButton", ElaIconType::RightLeft);
    m_inputPane.header->addWidget(m_paste);
    m_inputPane.header->addWidget(m_clear);
    m_outputPane.header->addWidget(m_reuse);
    m_frame->addSplit(m_inputPane.widget, m_outputPane.widget, 1, 1);

    m_copy = new ElaPushButton(this);
    m_copy->setObjectName("copyButton");
    m_copy->setCursor(Qt::PointingHandCursor);
    ui::primaryButton(m_copy);
    m_frame->addFooterButton(m_copy);

    m_delay = new QTimer(this);
    m_delay->setSingleShot(true);
    m_delay->setInterval(250);
    connect(m_delay, &QTimer::timeout, this, &Base64Page::convert);
    connect(m_input, &ElaPlainTextEdit::textChanged, this, [this] {
        const auto length = m_input->document()->characterCount();
        setWrap(m_input, m_mode->current() == 1, length);
        if (length > kLongInput) m_delay->start();
        else convert();
    });
    m_mode->onChanged = [this](int) {
        setWrap(m_input, m_mode->current() == 1, m_input->document()->characterCount());
        retranslate();
        convert();
    };
    connect(m_paste, &QPushButton::clicked, this, [this] { setInput(QGuiApplication::clipboard()->text()); });
    connect(m_clear, &QPushButton::clicked, m_input, &ElaPlainTextEdit::clear);
    connect(m_reuse, &QPushButton::clicked, this, [this] {
        const auto text = m_output->toPlainText();
        m_mode->setCurrent(1 - m_mode->current());
        setInput(text);
    });
    connect(m_copy, &ElaPushButton::clicked, this, [this] {
        // A delayed conversion must not leave an older result on the clipboard.
        if (m_delay->isActive()) convert();
        if (m_output->toPlainText().isEmpty()) return;
        QGuiApplication::clipboard()->setText(m_output->toPlainText());
        // Windows refuses the text while another program holds the clipboard.
        m_status = QGuiApplication::clipboard()->ownsClipboard() ? Status::Copied : Status::CopyFailed;
        refreshStatus();
    });
    retranslate();
    showResult(Status::Ready, {});
}

void Base64Page::setInput(const QString& text)
{
    // Before the text arrives, so that it is laid out only once.
    setWrap(m_input, m_mode->current() == 1, text.size());
    m_input->setPlainText(text);
}

void Base64Page::convert()
{
    m_delay->stop();
    const auto bytes = m_input->toPlainText().toUtf8();
    m_from = bytes.size();
    if (bytes.isEmpty()) { showResult(Status::Ready, {}); return; }
    const std::string text(bytes.constData(), bytes.size());
    if (m_mode->current() == 0) {
        const auto result = Base64Codec::encode(text);
        m_to = static_cast<qint64>(result.size());
        showResult(Status::Encoded, QString::fromLatin1(result.data(), m_to));
        return;
    }
    const auto result = Base64Codec::decode(text);
    if (!result) { showResult(Status::Invalid, {}); return; }
    m_to = static_cast<qint64>(result->size());
    const QByteArrayView view(result->data(), m_to);
    QStringDecoder decoder(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
    const QString decoded = decoder(view);
    if (decoder.hasError()) showResult(Status::DecodedBinary, QString::fromLatin1(view.toByteArray().toHex(' ').toUpper()));
    else showResult(Status::Decoded, decoded);
}

void Base64Page::showResult(const Status status, const QString& result)
{
    m_status = status;
    setWrap(m_output, m_mode->current() == 0, result.size());
    m_output->setPlainText(result);
    m_copy->setEnabled(!result.isEmpty());
    // Hex shown for binary data is neither text nor Base64, so it cannot go back in.
    m_reuse->setVisible(!result.isEmpty() && status != Status::DecodedBinary);
    m_clear->setVisible(!m_input->document()->isEmpty());
    refreshStatus();
}

void Base64Page::refreshStatus()
{
    switch (m_status) {
    case Status::Ready: m_frame->setStatus({}); break;
    case Status::Encoded: m_frame->setStatus(tr("%1 bytes → %2 characters").arg(m_from).arg(m_to)); break;
    case Status::Decoded: m_frame->setStatus(tr("Decoded %1 bytes").arg(m_to)); break;
    case Status::DecodedBinary: m_frame->setStatus(tr("Decoded %1 non-UTF-8 bytes (shown as hex)").arg(m_to)); break;
    case Status::Invalid: m_frame->setStatus(tr("Invalid Base64 input"), ui::Tone::Danger); break;
    case Status::Copied: m_frame->setStatus(tr("Copied to clipboard"), ui::Tone::Success); break;
    case Status::CopyFailed: m_frame->setStatus(tr("Another program is using the clipboard. Try again."), ui::Tone::Danger); break;
    }
}

void Base64Page::retranslate()
{
    const bool encoding = m_mode->current() == 0;
    m_mode->setText(0, tr("Encode"));
    m_mode->setText(1, tr("Decode"));
    m_frame->setTitle(tr("Base64", "page title"), tr("Encode text to Base64 or decode Base64 to text. The result follows the input; nothing leaves this computer."));
    m_inputPane.title->setText(encoding ? tr("Text") : tr("Base64"));
    m_outputPane.title->setText(tr("Result"));
    m_paste->setText(tr("Paste"));
    m_clear->setText(tr("Clear"));
    m_reuse->setText(tr("Use as input"));
    ui::setButtonText(m_copy, tr("Copy Result"));
    m_input->setPlaceholderText(encoding ? tr("Enter text to encode...") : tr("Enter Base64 to decode..."));
    m_output->setPlaceholderText(tr("Result will appear here..."));
    refreshStatus();
}
