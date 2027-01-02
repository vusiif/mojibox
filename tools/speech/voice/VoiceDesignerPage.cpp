#include "VoiceDesignerPage.h"
#include "services/AppSettings.h"
#include "util/CoreUtils.h"
#include "UiTheme.h"
#include "fun_progress/FunProgressBar.h"
#include "AiReport.h"
#include <ElaPlainTextEdit.h>
#include <ElaPushButton.h>
#include <ElaSlider.h>
#include <QApplication>
#include <QAudioOutput>
#include <QBoxLayout>
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QLabel>
#include <QMediaPlayer>
#include <QPushButton>
#include <climits>
#include <QSignalBlocker>
#include <QTextDocument>

VoiceDesignerPage::VoiceDesignerPage(QWidget* parent, AppSettings* settings)
    : ToolPage(parent), m_settings(settings), m_service(new speech::MiMoTtsService(this)) {
    setObjectName("voiceDesignerPage");
    m_frame = new ui::ToolFrame(this);
    auto* content = m_frame->content();
    const auto editor = [content](ui::Pane& pane, const char* name) {
        pane = ui::makePane(content);
        auto* edit = new ElaPlainTextEdit(pane.widget);
        edit->setObjectName(name);
        edit->setMinimumHeight(130);
        pane.body->addWidget(edit, 1);
        return edit;
    };
    m_description = editor(m_descriptionPane, "voiceDescription");
    m_preview = editor(m_previewPane, "voicePreviewText");
    m_clear = ui::flatButton(m_previewPane.widget, "voiceClear");
    m_previewPane.header->addWidget(m_clear);
    m_frame->addSplit(m_descriptionPane.widget, m_previewPane.widget, 1, 1);

    m_playback = new QWidget(content);
    auto* playback = new QHBoxLayout(m_playback);
    playback->setContentsMargins(0, 0, 0, 0);
    playback->setSpacing(4);
    m_play = ui::flatButton(m_playback, "voicePlay", ElaIconType::Play, ui::FlatKind::Outline);
    m_stop = ui::flatButton(m_playback, "voiceStop");
    m_save = ui::flatButton(m_playback, "voiceSave", ElaIconType::FloppyDisk);
    m_position = new ElaSlider(Qt::Horizontal, m_playback);
    m_position->setObjectName("voicePosition");
    m_position->setRange(0, 0);
    m_position->setMinimumWidth(80);
    m_time = ui::label({}, ui::kBodySize, ui::Tone::Secondary, m_playback);
    m_time->setObjectName("voiceTime");
    m_time->setWordWrap(false);
    playback->addWidget(m_play);
    playback->addWidget(m_stop);
    playback->addWidget(m_position, 1);
    playback->addWidget(m_time);
    playback->addWidget(m_save);
    m_report = ui::aiReportButton(m_playback, "voiceAiReport");
    playback->addWidget(m_report);
    m_frame->body()->addWidget(m_playback);
    m_noticeLabel = ui::label({}, ui::kBodySize, ui::Tone::Secondary, content);
    m_noticeLabel->setTextFormat(Qt::PlainText);
    m_noticeLabel->setObjectName("voiceNotice");
    m_frame->body()->addWidget(m_noticeLabel);
    // Where the texts go and that it may cost money stays in view.
    m_connection = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, content);
    m_connection->setObjectName("voiceConnection");
    m_connection->setTextFormat(Qt::PlainText);
    m_frame->body()->addWidget(m_connection);

    m_progress = new ui::FunProgressBar(this);
    m_progress->setObjectName(QStringLiteral("voiceProgress"));
    m_progress->setRange(0, 0);
    m_progress->hide();
    m_frame->addProgress(m_progress);
    m_frame->status()->setObjectName("voiceStatus");
    m_frame->status()->setTextFormat(Qt::PlainText);
    m_cancel = ui::flatButton(this, "voiceCancel", ElaIconType::None, ui::FlatKind::Outline);
    m_generate = new ElaPushButton(this);
    m_generate->setObjectName("voiceGenerate");
    ui::primaryButton(m_generate);
    m_frame->addFooterButton(m_cancel);
    m_frame->addFooterButton(m_generate);
    connect(m_play, &QPushButton::clicked, this, &VoiceDesignerPage::togglePlayback);
    connect(m_stop, &QPushButton::clicked, this, [this] { if (m_player) m_player->stop(); refreshPlaybackUi(); });
    connect(m_position, &QSlider::sliderMoved, this, [this](const int value) { if (m_player && m_sourceLoaded) m_player->setPosition(value); });
    connect(m_save, &QPushButton::clicked, this, [this] {
        if (!resultIsCurrent()) return;
        if (const auto path = QFileDialog::getSaveFileName(this, tr("Save WAV"), "voice-preview.wav", tr("WAV audio (*.wav)"), nullptr, QFileDialog::DontConfirmOverwrite);
            !path.isEmpty()) saveWav(path);
    });
    connect(m_description, &ElaPlainTextEdit::textChanged, this, &VoiceDesignerPage::invalidate);
    connect(m_preview, &ElaPlainTextEdit::textChanged, this, &VoiceDesignerPage::invalidate);
    connect(m_generate, &ElaPushButton::clicked, this, &VoiceDesignerPage::generate);
    connect(m_cancel, &QPushButton::clicked, this, &VoiceDesignerPage::cancel);
    connect(m_clear, &QPushButton::clicked, this, [this] {
        const QSignalBlocker blockDescription(m_description), blockPreview(m_preview);
        m_description->clear(); m_preview->clear(); m_result.reset(); m_wav.reset(); invalidate();
    });
    if (settings) {
        connect(settings, &AppSettings::voiceConfigurationChanged, this, &VoiceDesignerPage::invalidate);
    }
    connect(m_service, &speech::MiMoTtsService::completed, this, [this](const speech::VoiceDesignResult& result) {
        if (result.snapshot.revision != m_revision) return;
        unloadPlayback();
        m_saved = false;
        m_result = result; m_wav = speech::MiMoTtsService::wavInfo(result.audioData);
        m_state = State::Success; m_timer.stop(); refresh();
    });
    connect(m_service, &speech::MiMoTtsService::failed, this, [this](speech::VoiceDesignError, const QString& error, const quint64 revision) {
        if (revision != m_revision) return;
        m_error = error; m_state = State::Error; m_timer.stop(); refresh();
    });
    connect(m_service, &speech::MiMoTtsService::cancelled, this, [this](const quint64 revision) {
        if (revision != m_revision) return;
        m_state = State::Cancelled; m_timer.stop(); refresh();
    });
    m_timer.setInterval(500); connect(&m_timer, &QTimer::timeout, this, &VoiceDesignerPage::refresh);
    retranslate();
}
speech::VoiceDesignRequest VoiceDesignerPage::input() const {
    // toRawText retains NBSP; paragraph separators represent editor line breaks.
    const auto text = [](const ElaPlainTextEdit* editor) {
        auto value = editor->document()->toRawText();
        value.replace(QChar::ParagraphSeparator, '\n'); value.replace("\r\n", "\n"); value.replace('\r', '\n');
        return value;
    };
    return {.voiceDescription = text(m_description), .previewText = text(m_preview), .revision = m_revision};
}
VoiceDesignerPage::~VoiceDesignerPage() {
    // Release the buffer while the widgets still exist, without refreshing a half-destroyed page.
    if (m_player) { static_cast<void>(m_player->disconnect(this)); unloadPlayback(); }
}
void VoiceDesignerPage::invalidate() {
    ++m_revision; m_state = State::Ready; m_error.clear(); m_timer.stop();
    unloadPlayback(); setNotice({}, false); m_service->cancel(); refresh();
}
void VoiceDesignerPage::generate() {
    if (!m_settings || m_service->isBusy()) return;
    unloadPlayback(); setNotice({}, false);
    ++m_revision; m_state = State::Running; m_error.clear(); m_elapsed.start(); refresh();
    if (m_service->generate(m_settings->voiceConfiguration(), input())) m_timer.start();
    refresh();
}
void VoiceDesignerPage::cancel() {
    if (!m_service->isBusy()) return;
    ++m_revision; m_state = State::Cancelled; m_timer.stop(); m_service->cancel(); refresh();
}
QList<ToolPage::Unfinished> VoiceDesignerPage::unfinished() const {
    if (m_service->isBusy()) return {{tr("The voice preview is still being generated and will be lost."), true}};
    if (resultIsCurrent() && !m_saved) return {{tr("The generated audio was not saved and will be lost.")}};
    return {};
}
void VoiceDesignerPage::onDeactivated() {
    if (m_player) m_player->pause();
    cancel();
}
namespace {
QString formatClock(const qint64 ms) {
    const auto seconds = qMax<qint64>(0, ms) / 1000;
    return QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'));
}
}
bool VoiceDesignerPage::isPlaying() const { return m_player && m_player->playbackState() == QMediaPlayer::PlayingState; }
void VoiceDesignerPage::ensurePlayer() {
    if (m_player) return;
    m_player = new QMediaPlayer(this);
    m_audioOutput = new QAudioOutput(m_player);
    m_player->setAudioOutput(m_audioOutput);
    m_buffer = new QBuffer(m_player); // Owned by the player so it can never outlive or predecease it.
    connect(m_player, &QMediaPlayer::playbackStateChanged, this, &VoiceDesignerPage::refreshPlaybackUi);
    connect(m_player, &QMediaPlayer::positionChanged, this, [this](const qint64 position) {
        if (!m_position->isSliderDown()) {
            const QSignalBlocker blocker(m_position);
            m_position->setValue(static_cast<int>(qBound(qint64{0}, position, static_cast<qint64>(m_position->maximum()))));
        }
        refreshPlaybackUi();
    });
    connect(m_player, &QMediaPlayer::errorOccurred, this, [this](const QMediaPlayer::Error error) {
        if (error == QMediaPlayer::NoError) return;
        // Backend messages may be untranslated or technical; the WAV itself is already validated.
        setNotice(tr("This system could not play the audio. You can still save the WAV and open it in another player."), true);
        refresh();
    });
}
void VoiceDesignerPage::unloadPlayback() {
    if (!m_player) return;
    m_player->stop();
    m_player->setSourceDevice(nullptr);
    m_buffer->close(); m_buffer->setData(QByteArray());
    m_sourceLoaded = false;
    const QSignalBlocker blocker(m_position); m_position->setValue(0);
}
void VoiceDesignerPage::togglePlayback() {
    if (!resultIsCurrent()) return;
    ensurePlayer();
    if (isPlaying()) { m_player->pause(); return; }
    if (!m_sourceLoaded) {
        m_buffer->setData(m_result->audioData);
        if (!m_buffer->open(QIODevice::ReadOnly)) { setNotice(tr("This system could not play the audio. You can still save the WAV and open it in another player."), true); refresh(); return; }
        // The URL is only a format hint for the backend; nothing is read from disk.
        m_player->setSourceDevice(m_buffer, QUrl(QStringLiteral("voice-preview.wav")));
        m_sourceLoaded = true;
    }
    setNotice({}, false);
    m_player->play();
}
void VoiceDesignerPage::setNotice(const QString& text, const bool error) { m_notice = text; m_noticeError = error; }
bool VoiceDesignerPage::saveWav(const QString& path) {
    if (!resultIsCurrent()) return false;
    const auto status = toolbox::saveBytesNewOnly(path, m_result->audioData);
    if (status == toolbox::SaveBytesStatus::Saved) {
        m_saved = true;
        setNotice(tr("Saved to %1").arg(QDir::toNativeSeparators(path)), false);
        refresh();
        return true;
    }
    setNotice(status == toolbox::SaveBytesStatus::WriteFailed
        ? tr("Could not write the WAV file. Check free space and permissions.")
        : tr("Could not create the file. Choose a new filename; existing files are never overwritten."), true);
    refresh();
    return false;
}
void VoiceDesignerPage::refresh() {
    const auto request = input();
    const auto configuration = m_settings ? m_settings->voiceConfiguration() : ai::Configuration{};
    const auto validation = speech::MiMoTtsService::validate(configuration, request);
    const bool busy = m_service->isBusy();
    if (m_progress) m_progress->setVisible(busy || m_state == State::Running);
    m_generate->setEnabled(m_settings && !busy && validation.isEmpty());
    m_generate->setVisible(!busy);
    m_cancel->setEnabled(busy);
    m_cancel->setVisible(busy);
    m_clear->setVisible(busy || !request.voiceDescription.isEmpty() || !request.previewText.isEmpty() || m_result.has_value());
    m_generate->setToolTip(validation);
    // Show the host only: the URL is configuration, never a source of rich text.
    const QUrl url(configuration.baseUrl, QUrl::StrictMode);
    m_connection->setText((m_settings && !m_settings->hasVoiceConfiguration()
        ? tr("API host: %1 · Model: %2\nThe voice API is not saved in Settings yet. Configure the voice API address, key and model in Settings before generating.")
        : tr("API host: %1 · Model: %2\nUses the voice API saved in Settings and may incur charges."))
        .arg(url.host().isEmpty() ? tr("Not configured") : url.host(), configuration.model.trimmed().isEmpty() ? tr("Not configured") : configuration.model.trimmed()));
    QString status;
    if (m_state == State::Running) status = tr("Generating preview… %1 s elapsed. You can cancel; editing either text also cancels this request.").arg(m_elapsed.elapsed() / 1000);
    else if (m_state == State::Error) status = m_error;
    else if (m_state == State::Cancelled) status = tr("Generation cancelled.");
    else if (m_state == State::Success && resultIsCurrent()) status = tr("WAV received and validated (%1, %2 Hz, %3 KiB). Play it here or save it as a WAV file.")
        .arg(formatClock(m_wav ? m_wav->durationMs() : 0)).arg(m_wav ? m_wav->sampleRate : 0).arg((m_result->audioData.size() + 1023) / 1024);
    else if (m_result && !resultIsCurrent()) status = tr("Inputs or API settings changed. The previous audio is out of date; generate a new preview.");
    else if (request.voiceDescription.trimmed().isEmpty() || request.previewText.trimmed().isEmpty()) status = tr("Enter a voice description and the exact text to read aloud.");
    else if (!validation.isEmpty()) status = validation;
    else status = tr("Ready. Only Generate preview sends these two texts to the configured API.");
    m_frame->setStatus(status, m_state == State::Error ? ui::Tone::Danger : m_state == State::Success ? ui::Tone::Success : ui::Tone::Secondary);
    refreshPlaybackUi();
    m_noticeLabel->setVisible(!m_notice.isEmpty()); m_noticeLabel->setText(m_notice);
    ui::setTone(m_noticeLabel, m_noticeError ? ui::Tone::Danger : ui::Tone::Success);
}
void VoiceDesignerPage::refreshPlaybackUi() {
    // Only the current result is playable or savable; stale audio stays visible as "out of date" only.
    const bool audio = resultIsCurrent() && m_wav.has_value();
    const bool playing = isPlaying();
    const auto duration = audio ? m_wav->durationMs() : 0;
    m_playback->setVisible(audio);
    m_play->setEnabled(audio); m_save->setEnabled(audio); m_position->setEnabled(audio && m_sourceLoaded);
    m_stop->setEnabled(audio && m_player && m_player->playbackState() != QMediaPlayer::StoppedState);
    m_play->setText(playing ? tr("Pause") : tr("Play"));
    const int maxPos = static_cast<int>(qMin<qint64>(duration, INT_MAX));
    if (m_position->maximum() != maxPos) { const QSignalBlocker blocker(m_position); m_position->setRange(0, maxPos); }
    const auto position = audio && m_player && m_sourceLoaded ? m_player->position() : 0;
    if (!m_position->isSliderDown()) {
        const QSignalBlocker blocker(m_position);
        m_position->setValue(static_cast<int>(qBound<qint64>(0, position, static_cast<qint64>(maxPos))));
    }
    m_time->setText(QStringLiteral("%1 / %2").arg(formatClock(position), formatClock(duration)));
}
void VoiceDesignerPage::retranslate() {
    m_frame->setTitle(tr("Voice Designer"), tr("Describe a voice, then generate a reading of your preview text. This uses an online API and may incur charges. Repeating a description does not guarantee the same voice."));
    m_descriptionPane.title->setText(tr("Voice description"));
    m_previewPane.title->setText(tr("Preview text"));
    m_description->setPlaceholderText(tr("For example: a warm, low adult voice, calm and clear, with an unhurried pace."));
    m_preview->setPlaceholderText(tr("Enter the text you want this voice to read. It will be submitted without automatic rewriting."));
    ui::setButtonText(m_generate, tr("Generate preview")); m_cancel->setText(tr("Cancel")); m_clear->setText(tr("Clear"));
    m_stop->setText(tr("Stop")); m_save->setText(tr("Save WAV…"));
    ui::retranslateAiReport(m_report);
    refresh();
}
