#include "VaultPage.h"
#include "VaultCore.h"
#include "fun_progress/FunProgressBar.h"

#include <ElaPushButton.h>
#include <ElaLineEdit.h>

#include <QFileDialog>
#include <QFileInfo>
#include <QDir>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QTextBoundaryFinder>
#include <QtConcurrentRun>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace vault {

namespace {

struct PasswordWiper {
    QString& text;
    explicit PasswordWiper(QString& s) : text(s) {}
    ~PasswordWiper() {
        if (!text.isEmpty()) {
            QChar* data = text.data();
#ifdef _WIN32
            SecureZeroMemory(data, static_cast<size_t>(text.size()) * sizeof(QChar));
#else
            volatile char16_t* p = reinterpret_cast<volatile char16_t*>(data);
            for (qsizetype i = 0; i < text.size(); ++i) p[i] = 0;
#endif
            text.clear();
        }
    }
    PasswordWiper(const PasswordWiper&) = delete;
    PasswordWiper& operator=(const PasswordWiper&) = delete;
};

QString formatBytes(qint64 bytes) {
    if (bytes < 1024) return QString("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QString("%1 KB (%2 B)").arg(QString::number(bytes / 1024.0, 'f', 2)).arg(bytes);
    if (bytes < 1024 * 1024 * 1024) return QString("%1 MB (%2 B)").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 2)).arg(bytes);
    return QString("%1 GB").arg(QString::number(bytes / (1024.0 * 1024.0 * 1024.0), 'f', 2));
}

void setFileDetails(QLabel* label, const QString& text, qsizetype displayLimit = -1)
{
    label->setTextFormat(Qt::PlainText);
    label->setToolTip(QStringLiteral("<qt>%1</qt>").arg(text.toHtmlEscaped().replace('\n', "<br>")));

    // Add wrap points without splitting Unicode grapheme clusters.
    QString visible;
    QTextBoundaryFinder boundary(QTextBoundaryFinder::Grapheme, text);
    qsizetype start = 0;
    int runLength = 0;
    for (qsizetype end = boundary.toNextBoundary(); end >= 0; end = boundary.toNextBoundary()) {
        if (displayLimit > 0 && end > displayLimit) {
            visible += QChar(0x2026);
            break;
        }
        const auto cluster = QStringView(text).sliced(start, end - start);
        const QChar first = text[start];
        if (first.isSpace()) {
            runLength = 0;
        } else if (runLength == 16) {
            visible += QChar(0x200B);
            runLength = 0;
        }
        visible += cluster;
        if (first == '/' || first == '\\') {
            visible += QChar(0x200B);
            runLength = 0;
        } else if (!first.isSpace()) {
            ++runLength;
        }
        start = end;
        if (start == text.size()) break;
    }
    label->setText(visible);
}

} // namespace

VaultPage::VaultPage(QWidget* parent) : ToolPage(parent) {
    setObjectName("vaultPage");
    setAcceptDrops(true);

    m_frame = new ui::ToolFrame(this);
    auto* content = m_frame->content();
    const auto edit = [](QWidget* parent, const char* name, const bool password) {
        auto* line = new ElaLineEdit(parent);
        line->setObjectName(name);
        if (password) line->setEchoMode(QLineEdit::Password);
        return line;
    };
    const auto caption = [](QWidget* parent) { return ui::label({}, ui::kBodySize, ui::Tone::Primary, parent); };
    const auto row = [](std::initializer_list<QWidget*> widgets) {
        auto* line = new QHBoxLayout;
        line->setSpacing(4);
        for (auto* widget : widgets) line->addWidget(widget, qobject_cast<ElaLineEdit*>(widget) ? 1 : 0);
        return line;
    };

    auto* encrypt = m_frame->addMode("vaultEncryptMode");
    m_source = makeFileBox("vaultBrowseSource");
    encrypt->addWidget(m_source.pane.widget);
    m_encryptPane = ui::makePane(content);
    auto* encryptBox = m_encryptPane.widget;
    m_encPasswordLabel = caption(encryptBox);
    m_encPasswordEdit = edit(encryptBox, "vaultPassword", true);
    m_showPwdBtn = ui::flatButton(encryptBox, "vaultShowPassword", ElaIconType::Eye);
    m_copyPwdBtn = ui::flatButton(encryptBox, "vaultCopyPassword", ElaIconType::Copy);
    m_randomPwdBtn = ui::flatButton(encryptBox, "vaultRandomPassword", ElaIconType::Dice);
    m_encConfirmLabel = caption(encryptBox);
    m_encConfirmEdit = edit(encryptBox, "vaultConfirm", true);
    m_pwdStrengthLabel = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, encryptBox);
    m_pwdStrengthLabel->setObjectName("vaultStrength");
    m_destLabel = caption(encryptBox);
    m_destRpxEdit = edit(encryptBox, "vaultDestination", false);
    m_destBrowseBtn = ui::flatButton(encryptBox, "vaultBrowseDestination", ElaIconType::FolderOpen);
    auto* encryptForm = ui::makeForm();
    encryptForm->addRow(m_encPasswordLabel, row({m_encPasswordEdit, m_showPwdBtn, m_copyPwdBtn, m_randomPwdBtn}));
    encryptForm->addRow(m_encConfirmLabel, m_encConfirmEdit);
    encryptForm->addRow(QString(), m_pwdStrengthLabel);
    encryptForm->addRow(m_destLabel, row({m_destRpxEdit, m_destBrowseBtn}));
    m_encryptPane.body->addLayout(encryptForm);
    encrypt->addWidget(encryptBox);
    encrypt->addStretch();

    auto* decrypt = m_frame->addMode("vaultDecryptMode");
    m_container = makeFileBox("vaultBrowseContainer");
    decrypt->addWidget(m_container.pane.widget);
    m_decryptPane = ui::makePane(content);
    auto* decryptBox = m_decryptPane.widget;
    m_decPasswordLabel = caption(decryptBox);
    m_decPasswordEdit = edit(decryptBox, "vaultDecryptPassword", true);
    m_showDecPwdBtn = ui::flatButton(decryptBox, "vaultShowDecryptPassword", ElaIconType::Eye);
    m_decOutputLabel = caption(decryptBox);
    m_decOutputDirEdit = edit(decryptBox, "vaultOutputFolder", false);
    m_decOutputDirBrowseBtn = ui::flatButton(decryptBox, "vaultBrowseFolder", ElaIconType::FolderOpen);
    auto* decryptForm = ui::makeForm();
    decryptForm->addRow(m_decPasswordLabel, row({m_decPasswordEdit, m_showDecPwdBtn}));
    decryptForm->addRow(m_decOutputLabel, row({m_decOutputDirEdit, m_decOutputDirBrowseBtn}));
    m_decryptPane.body->addLayout(decryptForm);
    decrypt->addWidget(decryptBox);
    decrypt->addStretch();

    m_progressBar = new ui::FunProgressBar(this);
    m_progressBar->setObjectName(QStringLiteral("vaultProgress"));
    m_progressBar->setRange(0, 0);
    m_progressBar->hide();
    m_frame->addProgress(m_progressBar);

    m_encryptBtn = new ElaPushButton(this);
    m_encryptBtn->setObjectName("vaultEncrypt");
    m_decryptBtn = new ElaPushButton(this);
    m_decryptBtn->setObjectName("vaultDecrypt");
    m_decryptBtn->hide();
    for (auto* button : {m_encryptBtn, m_decryptBtn}) {
        ui::primaryButton(button);
        button->setEnabled(false);
        m_frame->addFooterButton(button);
    }
    m_frame->onModeChanged = [this](const int mode) {
        m_encryptBtn->setVisible(mode == Encrypt);
        m_decryptBtn->setVisible(mode == Decrypt);
        if (!m_busy) m_frame->setStatus({});
    };

    m_watcher = new QFutureWatcher<VaultResult>(this);
    connect(m_watcher, &QFutureWatcher<VaultResult>::finished, this, &VaultPage::onWorkFinished);

    connect(m_source.browse, &QPushButton::clicked, this, &VaultPage::chooseSourceFile);
    connect(m_destBrowseBtn, &QPushButton::clicked, this, &VaultPage::chooseDestRpxFile);
    connect(m_randomPwdBtn, &QPushButton::clicked, this, &VaultPage::generateRandomPassword);
    connect(m_copyPwdBtn, &QPushButton::clicked, this, [this] { m_frame->copy(m_encPasswordEdit->text()); });
    for (auto* button : {m_showPwdBtn, m_showDecPwdBtn})
        connect(button, &QPushButton::clicked, this, [this] { showPasswords(m_encPasswordEdit->echoMode() == QLineEdit::Password); });
    connect(m_encPasswordEdit, &ElaLineEdit::textChanged, this, &VaultPage::onPasswordChanged);
    connect(m_encConfirmEdit, &ElaLineEdit::textChanged, this, [this] { onPasswordChanged(m_encPasswordEdit->text()); });
    connect(m_destRpxEdit, &ElaLineEdit::textChanged, this, [this] { updateEncryptControls(); });
    connect(m_encryptBtn, &ElaPushButton::clicked, this, &VaultPage::runEncrypt);

    connect(m_container.browse, &QPushButton::clicked, this, &VaultPage::chooseRpxFile);
    connect(m_decOutputDirBrowseBtn, &QPushButton::clicked, this, &VaultPage::chooseDecOutputDir);
    connect(m_decPasswordEdit, &ElaLineEdit::textChanged, this, [this] { updateDecryptControls(); });
    connect(m_decOutputDirEdit, &ElaLineEdit::textChanged, this, [this] { updateDecryptControls(); });
    connect(m_decryptBtn, &ElaPushButton::clicked, this, &VaultPage::runDecrypt);

    retranslate();
}

VaultPage::~VaultPage() {
    if (m_watcher) {
        m_watcher->disconnect(this);
        if (m_watcher->isRunning()) {
            m_watcher->waitForFinished();
        }
    }
}

QList<ToolPage::Unfinished> VaultPage::unfinished() const {
    if (m_busy) {
        return {{m_busyMode == Encrypt
                     ? tr("A file is still being encrypted. Wait until it finishes so the container is written cleanly.")
                     : tr("A file is still being decrypted. Wait until it finishes so the extracted file is written cleanly."),
                 true}};
    }
    return {};
}

VaultPage::FileBox VaultPage::makeFileBox(const char* browseName) {
    FileBox box;
    box.pane = ui::makePane(m_frame->content());
    box.browse = ui::flatButton(box.pane.widget, browseName, ElaIconType::FolderOpen);
    box.pane.header->addWidget(box.browse);
    auto* zone = new QFrame(box.pane.widget);
    zone->setProperty("tbDropZone", true);
    zone->setMinimumHeight(84);
    auto* layout = new QVBoxLayout(zone);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(4);
    box.name = ui::label({}, ui::kBodySize, ui::Tone::Primary, zone);
    box.details = ui::label({}, ui::kNoteSize, ui::Tone::Secondary, zone);
    layout->addStretch();
    layout->addWidget(box.name);
    layout->addWidget(box.details);
    layout->addStretch();
    box.pane.body->addWidget(zone);
    return box;
}

void VaultPage::showPasswords(const bool shown) {
    for (auto* line : {m_encPasswordEdit, m_encConfirmEdit, m_decPasswordEdit}) line->setEchoMode(shown ? QLineEdit::Normal : QLineEdit::Password);
    for (auto* button : {m_showPwdBtn, m_showDecPwdBtn}) {
        ui::setFlatIcon(button, shown ? ElaIconType::EyeSlash : ElaIconType::Eye);
        button->setToolTip(shown ? tr("Hide password") : tr("Show password"));
        button->setAccessibleName(button->toolTip());
    }
}

void VaultPage::setStatus(const QString& text, const ui::Tone tone) {
    setFileDetails(m_frame->status(), text, 160);
    ui::setTone(m_frame->status(), tone);
}

void VaultPage::setBusy(const bool busy) {
    m_busy = busy;
    if (auto* modes = findChild<QWidget*>("toolModes")) {
        modes->setEnabled(!busy);
    }
    for (QWidget* w : std::initializer_list<QWidget*>{
             m_source.browse, m_encPasswordEdit, m_encConfirmEdit,
             m_randomPwdBtn, m_showPwdBtn, m_copyPwdBtn,
             m_destRpxEdit, m_destBrowseBtn,
             m_container.browse, m_decPasswordEdit, m_showDecPwdBtn,
             m_decOutputDirEdit, m_decOutputDirBrowseBtn}) {
        if (w) w->setEnabled(!busy);
    }
    if (m_progressBar) {
        m_progressBar->setVisible(busy);
    }
    updateEncryptControls();
    updateDecryptControls();
}

void VaultPage::retranslate() {
    m_frame->setTitle(tr("Secure Vault"), tr("Encrypts a file with a password into an .rpx container (AES-256-GCM), or decrypts one. Existing files are never overwritten. A file can also be dropped on this page."));
    m_frame->setModeText(Encrypt, tr("Encrypt"));
    m_frame->setModeText(Decrypt, tr("Decrypt"));

    m_source.pane.title->setText(tr("Source file"));
    m_source.browse->setText(tr("Browse File..."));
    m_encryptPane.title->setText(tr("Password and destination"));
    m_encPasswordLabel->setText(tr("Password"));
    m_randomPwdBtn->setText(tr("Random"));
    m_copyPwdBtn->setToolTip(tr("Copy password"));
    m_copyPwdBtn->setAccessibleName(tr("Copy password"));
    m_encConfirmLabel->setText(tr("Repeat password"));
    m_destLabel->setText(tr("Save to"));
    m_destBrowseBtn->setText(tr("Save As..."));
    ui::setButtonText(m_encryptBtn, tr("Encrypt file"));

    m_container.pane.title->setText(tr("Encrypted container"));
    m_container.browse->setText(tr("Browse .rpx..."));
    m_decryptPane.title->setText(tr("Password and folder"));
    m_decPasswordLabel->setText(tr("Password"));
    m_decOutputLabel->setText(tr("Extract to"));
    m_decOutputDirBrowseBtn->setText(tr("Browse Dir..."));
    ui::setButtonText(m_decryptBtn, tr("Decrypt file"));

    showPasswords(m_encPasswordEdit->echoMode() == QLineEdit::Normal);
    showSource();
    showContainer();
    onPasswordChanged(m_encPasswordEdit->text());
    updateDecryptControls();
}

void VaultPage::showSource() {
    const QFileInfo file(m_sourceFilePath);
    const bool chosen = !m_sourceFilePath.isEmpty();
    setFileDetails(m_source.name, chosen ? file.fileName() : tr("No file selected. Drag and drop file here, or click Browse."));
    ui::setTone(m_source.name, chosen ? ui::Tone::Primary : ui::Tone::Secondary);
    m_source.details->setVisible(chosen);
    if (chosen) setFileDetails(m_source.details, tr("%1  ·  %2").arg(formatBytes(file.size()), QDir::toNativeSeparators(file.path())));
}

void VaultPage::showContainer() {
    const bool chosen = !m_rpxFilePath.isEmpty();
    setFileDetails(m_container.name, chosen ? QFileInfo(m_rpxFilePath).fileName() : tr("No .rpx file selected. Drag and drop file here, or click Browse."));
    ui::setTone(m_container.name, chosen ? ui::Tone::Primary : ui::Tone::Secondary);
    m_container.details->setVisible(chosen);
    if (!chosen) return;
    ui::setTone(m_container.details, m_inspectedHeader.valid ? ui::Tone::Secondary : ui::Tone::Danger);
    if (m_inspectedHeader.valid)
        setFileDetails(m_container.details, tr("Contains %1 (%2)\nFormat V%3 %4  ·  AES-256-GCM  ·  PBKDF2-HMAC-SHA256, %5 iterations")
            .arg(m_inspectedHeader.originalFilename, formatBytes(m_inspectedHeader.plainLength)).arg(m_inspectedHeader.version)
            .arg(m_inspectedHeader.version == 2 ? tr("(header protected)") : tr("(older format, header not protected)")).arg(m_inspectedHeader.iterations));
    else setFileDetails(m_container.details, tr("Failed to inspect header: %1").arg(m_inspectedHeader.errorMessage));
}

void VaultPage::chooseSourceFile() {
    if (m_busy) return;
    const QString file = QFileDialog::getOpenFileName(
        this, tr("Select File to Encrypt"), QString(),
        tr("All Files (*.*)"));
    if (!file.isEmpty()) {
        loadEncryptSource(file);
    }
}

void VaultPage::loadEncryptSource(const QString& path) {
    if (m_busy) return;
    m_sourceFilePath = path;
    QFileInfo fi(path);
    m_frame->setStatus({});
    showSource();

    // Suggest default destination .rpx in same folder
    const QString defaultDest = fi.dir().filePath(fi.fileName() + ".rpx");
    m_destRpxEdit->setText(defaultDest);

    updateEncryptControls();
}

void VaultPage::chooseDestRpxFile() {
    if (m_busy) return;
    const QString dest = QFileDialog::getSaveFileName(
        this, tr("Save Encrypted Container (.rpx)"), m_destRpxEdit->text(),
        tr("RePix Container (*.rpx);;All Files (*.*)"), nullptr, QFileDialog::DontConfirmOverwrite);
    if (!dest.isEmpty()) {
        m_destRpxEdit->setText(dest);
        updateEncryptControls();
    }
}

void VaultPage::generateRandomPassword() {
    if (m_busy) return;
    const QString pwd = VaultCore::generateStrongPassword(16);
    m_encPasswordEdit->setText(pwd);
    m_encConfirmEdit->setText(pwd);
    // A password nobody has seen would lock the file for good.
    showPasswords(true);
    setStatus(tr("Keep this password somewhere safe. Without it the file cannot be opened again."), ui::Tone::Danger);
}

void VaultPage::onPasswordChanged(const QString& pwd) {
    const int strength = VaultCore::evaluatePasswordStrength(pwd);
    QString desc;
    switch (strength) {
    case 0: desc = tr("Strength: Very Weak"); break;
    case 1: desc = tr("Strength: Weak"); break;
    case 2: desc = tr("Strength: Medium"); break;
    case 3: desc = tr("Strength: Strong"); break;
    case 4: desc = tr("Strength: Very Strong (Optimal)"); break;
    }
    const auto& repeated = m_encConfirmEdit->text();
    const bool differs = !repeated.isEmpty() && repeated != pwd;
    m_pwdStrengthLabel->setText(differs ? tr("The two passwords differ.") : pwd.isEmpty() ? tr("Without the password the file cannot be opened again.") : desc);
    ui::setTone(m_pwdStrengthLabel, differs ? ui::Tone::Danger : ui::Tone::Secondary);
    m_copyPwdBtn->setVisible(!pwd.isEmpty());
    updateEncryptControls();
}

void VaultPage::updateEncryptControls() {
    const bool hasFile = !m_sourceFilePath.isEmpty() && QFile::exists(m_sourceFilePath);
    const bool pwdNotEmpty = !m_encPasswordEdit->text().isEmpty();
    const bool pwdMatch = m_encPasswordEdit->text() == m_encConfirmEdit->text();
    const bool destNotEmpty = !m_destRpxEdit->text().trimmed().isEmpty();

    m_encryptBtn->setEnabled(!m_busy && hasFile && pwdNotEmpty && pwdMatch && destNotEmpty);
}

void VaultPage::runEncrypt() {
    if (m_busy || !m_encryptBtn->isEnabled() || !m_watcher) return;

    const QString sourcePath = m_sourceFilePath;
    const QString destPath = m_destRpxEdit->text().trimmed();
    QString password = m_encPasswordEdit->text();
    password.detach();

    m_busyMode = Encrypt;
    setBusy(true);
    setStatus(tr("Encrypting and packing container..."));

    m_watcher->setFuture(QtConcurrent::run([sourcePath, destPath, password = std::move(password)]() mutable {
        PasswordWiper wiper(password);
        return VaultCore::encryptFile(sourcePath, destPath, password, PBKDF2_ITERATIONS_V2);
    }));
}

void VaultPage::chooseRpxFile() {
    if (m_busy) return;
    const QString file = QFileDialog::getOpenFileName(
        this, tr("Select Encrypted Container (.rpx)"), QString(),
        tr("RePix Container (*.rpx);;All Files (*.*)"));
    if (!file.isEmpty()) {
        loadDecryptRpx(file);
    }
}

void VaultPage::loadDecryptRpx(const QString& path) {
    if (m_busy) return;
    m_rpxFilePath = path;
    QFileInfo fi(path);
    m_inspectedHeader = VaultCore::inspectFile(path);
    if (m_inspectedHeader.valid) m_decOutputDirEdit->setText(fi.dir().absolutePath());
    m_frame->setStatus({});
    showContainer();
    updateDecryptControls();
}

void VaultPage::chooseDecOutputDir() {
    if (m_busy) return;
    const QString dir = QFileDialog::getExistingDirectory(
        this, tr("Select Extraction Destination Folder"), m_decOutputDirEdit->text());
    if (!dir.isEmpty()) {
        m_decOutputDirEdit->setText(dir);
        updateDecryptControls();
    }
}

void VaultPage::updateDecryptControls() {
    const bool hasFile = !m_rpxFilePath.isEmpty() && m_inspectedHeader.valid;
    const bool pwdNotEmpty = !m_decPasswordEdit->text().isEmpty();
    const bool directoryExists = QFileInfo(m_decOutputDirEdit->text().trimmed()).isDir();

    m_decryptBtn->setEnabled(!m_busy && hasFile && pwdNotEmpty && directoryExists);
}

void VaultPage::runDecrypt() {
    if (m_busy || !m_decryptBtn->isEnabled() || !m_watcher) return;

    const QString rpxPath = m_rpxFilePath;
    const QString outputDir = m_decOutputDirEdit->text().trimmed();
    QString password = m_decPasswordEdit->text();
    password.detach();

    m_busyMode = Decrypt;
    setBusy(true);
    setStatus(tr("Authenticating credentials and decrypting payload..."));

    m_watcher->setFuture(QtConcurrent::run([rpxPath, outputDir, password = std::move(password)]() mutable {
        PasswordWiper wiper(password);
        return VaultCore::decryptFile(rpxPath, outputDir, password);
    }));
}

void VaultPage::onWorkFinished() {
    const VaultResult res = m_watcher->result();
    const Mode mode = m_busyMode;
    setBusy(false);

    if (mode == Encrypt) {
        if (res.success) {
            setStatus(tr("Encrypted successfully in %1 ms | Output: %2 (%3)")
                          .arg(res.elapsedMs)
                          .arg(res.outputPath)
                          .arg(formatBytes(res.processedBytes)), ui::Tone::Success);
        } else {
            setStatus(tr("Encryption failed: %1").arg(res.errorMessage), ui::Tone::Danger);
        }
    } else {
        if (res.success) {
            setStatus(tr("Decrypted successfully in %1 ms | Extracted: %2 (%3)")
                          .arg(res.elapsedMs)
                          .arg(res.outputPath)
                          .arg(formatBytes(res.processedBytes)), ui::Tone::Success);
        } else {
            setStatus(tr("Decryption failed: %1").arg(res.errorMessage), ui::Tone::Danger);
        }
    }
}

void VaultPage::dragEnterEvent(QDragEnterEvent* event) {
    if (!m_busy && event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void VaultPage::dropEvent(QDropEvent* event) {
    if (m_busy) return;
    const auto urls = event->mimeData()->urls();
    if (urls.isEmpty()) return;

    const QString path = urls.first().toLocalFile();
    if (path.isEmpty()) return;

    if (path.endsWith(".rpx", Qt::CaseInsensitive)) {
        m_frame->setCurrentMode(Decrypt);
        loadDecryptRpx(path);
    } else {
        m_frame->setCurrentMode(Encrypt);
        loadEncryptSource(path);
    }
}

} // namespace vault
