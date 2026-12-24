#pragma once

#include "tool/ToolPage.h"
#include "ToolFrame.h"
#include "VaultTypes.h"

class ElaPushButton;
class ElaLineEdit;
class QLabel;
class QPushButton;

namespace vault {

class VaultPage : public ToolPage {
    Q_OBJECT

public:
    explicit VaultPage(QWidget* parent = nullptr);
    ~VaultPage() override = default;

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private slots:
    void chooseSourceFile();
    void chooseDestRpxFile();
    void generateRandomPassword();
    void onPasswordChanged(const QString& pwd);
    void runEncrypt();

    void chooseRpxFile();
    void chooseDecOutputDir();
    void runDecrypt();

private:
    void retranslate() override;
    void showPasswords(bool shown);
    void showSource();
    void showContainer();
    void setStatus(const QString& text, ui::Tone tone = ui::Tone::Secondary);
    void updateEncryptControls();
    void updateDecryptControls();
    void loadEncryptSource(const QString& path);
    void loadDecryptRpx(const QString& path);

    enum Mode { Encrypt, Decrypt };
    // A file with its name and size, or the hint how to choose one.
    struct FileBox {
        ui::Pane pane;
        QPushButton* browse{nullptr};
        QLabel* name{nullptr};
        QLabel* details{nullptr};
    };
    FileBox makeFileBox(const char* browseName);

    ui::ToolFrame* m_frame{nullptr};

    FileBox m_source;
    ui::Pane m_encryptPane;
    QLabel* m_encPasswordLabel{nullptr};
    ElaLineEdit* m_encPasswordEdit{nullptr};
    QPushButton* m_randomPwdBtn{nullptr};
    QPushButton* m_showPwdBtn{nullptr};
    QPushButton* m_copyPwdBtn{nullptr};
    QLabel* m_encConfirmLabel{nullptr};
    ElaLineEdit* m_encConfirmEdit{nullptr};
    QLabel* m_pwdStrengthLabel{nullptr};
    QLabel* m_destLabel{nullptr};
    ElaLineEdit* m_destRpxEdit{nullptr};
    QPushButton* m_destBrowseBtn{nullptr};
    ElaPushButton* m_encryptBtn{nullptr};

    FileBox m_container;
    ui::Pane m_decryptPane;
    QLabel* m_decPasswordLabel{nullptr};
    ElaLineEdit* m_decPasswordEdit{nullptr};
    QPushButton* m_showDecPwdBtn{nullptr};
    QLabel* m_decOutputLabel{nullptr};
    ElaLineEdit* m_decOutputDirEdit{nullptr};
    QPushButton* m_decOutputDirBrowseBtn{nullptr};
    ElaPushButton* m_decryptBtn{nullptr};

    QString m_sourceFilePath;
    QString m_rpxFilePath;
    RpxHeader m_inspectedHeader;
};

} // namespace vault
