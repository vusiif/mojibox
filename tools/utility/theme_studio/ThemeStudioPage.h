#pragma once

#include "ToolFrame.h"
#include "theme/ThemeManifest.h"
#include "tool/ToolPage.h"

#include <QByteArray>
#include <QList>
#include <QString>

class AppSettings;
class ElaComboBox;
class ElaLineEdit;
class ElaPushButton;
class ElaSpinBox;
class QColor;
class QGridLayout;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QTimer;
class QToolButton;

namespace theme {
class ThemeManager;
}

namespace ui {
class ThemePreviewWidget;
}

namespace theme_studio {

class ThemeStudioPage : public ToolPage {
    Q_OBJECT

public:
    explicit ThemeStudioPage(QWidget* parent = nullptr,
                             theme::ThemeManager* themeManager = nullptr,
                             AppSettings* settings = nullptr);
    ~ThemeStudioPage() override;

    theme::ThemeManifest currentDraft() const { return m_draft; }
    void loadDraft(const theme::ThemeManifest& manifest);
    bool saveCurrentTheme(QString* error = nullptr);
    bool exportCurrentThemeToPath(const QString& destinationPath, QString* error = nullptr);
    void applyContrastFix();
    bool isTryOnActive() const { return m_tryOnActive; }
    QList<Unfinished> unfinished() const override;

protected:
    void hideEvent(QHideEvent* event) override;
    void retranslate() override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct TokenRow {
        QString key;
        const char* labelSource = nullptr;
        QLabel* label = nullptr;
        QToolButton* swatch = nullptr;
        ElaLineEdit* hexEdit = nullptr;
        QWidget* cellWidget = nullptr;
    };

    QWidget* buildIdentityPart();
    QWidget* buildColorsPart();
    QWidget* buildQssPart();

    void fillTemplateMenu();
    void makeUnique(theme::ThemeManifest& manifest) const;
    void themesChanged();
    void rememberSaved();
    void loadTemplateById(const QString& templateId);
    void showPart(int index);
    void arrangeTokens();
    void syncUiFromDraft();
    void syncTokenEditorsFromDraft();
    void syncAccentListFromDraft();
    void scheduleAuditRefresh();
    void updatePreviewsAndAudits();
    void updateTryOnPreview();
    void stopTryOnPreview();
    void showTryOnState();
    void refreshSwatches();
    void setTokenColor(const QString& key, const QColor& color);
    void setStatus(const QString& text, bool isError = false, bool isSuccess = false);

    theme::ThemeManager* m_themeManager = nullptr;
    AppSettings* m_settings = nullptr;
    theme::ThemeManifest m_draft;
    QString m_ownId;  // the saved theme that the draft may replace
    QByteArray m_ownContent;    // of that theme on the disk, to notice when something else replaced it
    QByteArray m_savedContent;  // of the draft as it was loaded or saved
    bool m_editingDarkPalette = false;
    bool m_tryOnActive = false;
    bool m_syncing = false;
    int m_tokenColumns = 0;

    ui::ToolFrame* m_frame = nullptr;
    ui::Segmented* m_parts = nullptr;
    QWidget* m_editors = nullptr; // holds the parts, one of them visible
    QList<QWidget*> m_partPages;
    QTimer* m_refreshTimer = nullptr;

    QPushButton* m_templateBtn = nullptr;
    QPushButton* m_tryOnBtn = nullptr;
    ElaPushButton* m_saveBtn = nullptr;
    ElaPushButton* m_exportBtn = nullptr;

    ui::Pane m_preview;
    ui::ThemePreviewWidget* m_previewLight = nullptr;
    ui::ThemePreviewWidget* m_previewDark = nullptr;
    QLabel* m_contrastSummary = nullptr;
    QPushButton* m_fixContrastBtn = nullptr;

    // Name and layout
    QLabel* m_idLabel = nullptr;
    ElaLineEdit* m_idEdit = nullptr;
    QLabel* m_nameEnLabel = nullptr;
    ElaLineEdit* m_nameEnEdit = nullptr;
    QLabel* m_nameZhCnLabel = nullptr;
    ElaLineEdit* m_nameZhCnEdit = nullptr;
    QLabel* m_nameZhTwLabel = nullptr;
    ElaLineEdit* m_nameZhTwEdit = nullptr;
    QLabel* m_descEnLabel = nullptr;
    ElaLineEdit* m_descEnEdit = nullptr;
    QLabel* m_authorLabel = nullptr;
    ElaLineEdit* m_authorEdit = nullptr;
    QLabel* m_versionLabel = nullptr;
    ElaLineEdit* m_versionEdit = nullptr;

    QLabel* m_shellLabel = nullptr;
    ElaComboBox* m_shellCombo = nullptr;
    QLabel* m_homeLayoutLabel = nullptr;
    ElaComboBox* m_homeLayoutCombo = nullptr;
    QLabel* m_sidebarWidthLabel = nullptr;
    ElaSpinBox* m_sidebarWidthSpin = nullptr;
    QLabel* m_densityLabel = nullptr;
    ElaComboBox* m_densityCombo = nullptr;
    QLabel* m_typographyLabel = nullptr;
    ElaComboBox* m_typographyCombo = nullptr;
    QLabel* m_buttonStyleLabel = nullptr;
    ElaComboBox* m_buttonStyleCombo = nullptr;
    QLabel* m_radiusSmLabel = nullptr;
    ElaSpinBox* m_radiusSmSpin = nullptr;
    QLabel* m_radiusMdLabel = nullptr;
    ElaSpinBox* m_radiusMdSpin = nullptr;
    QLabel* m_radiusLgLabel = nullptr;
    ElaSpinBox* m_radiusLgSpin = nullptr;
    QLabel* m_borderWidthLabel = nullptr;
    ElaSpinBox* m_borderWidthSpin = nullptr;

    // Colours
    QLabel* m_generatorHeading = nullptr;
    QToolButton* m_brandSwatchBtn = nullptr;
    ElaLineEdit* m_brandHexEdit = nullptr;
    ElaComboBox* m_greyTempCombo = nullptr;
    QLabel* m_greyLabel = nullptr;
    QPushButton* m_generateBtn = nullptr;

    QLabel* m_tokensHeading = nullptr;
    ui::Segmented* m_tokenSide = nullptr;
    QGridLayout* m_tokenGrid = nullptr;
    QList<TokenRow> m_tokenRows;

    QLabel* m_accentsHeading = nullptr;
    QListWidget* m_accentList = nullptr;
    ElaLineEdit* m_accentNameEdit = nullptr;
    ElaLineEdit* m_accentLightEdit = nullptr;
    ElaLineEdit* m_accentDarkEdit = nullptr;
    QPushButton* m_addAccentBtn = nullptr;
    QPushButton* m_removeAccentBtn = nullptr;

    // Style sheet
    QLabel* m_qssHeading = nullptr;
    QLabel* m_qssHint = nullptr;
    QPlainTextEdit* m_qssEdit = nullptr;
    QLabel* m_qssStatus = nullptr;
    QLabel* m_jsonHeading = nullptr;
    QPlainTextEdit* m_jsonPreview = nullptr;
};

}  // namespace theme_studio
