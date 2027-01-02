#pragma once

#include <QDir>
#include <QObject>
#include <QPixmap>
#include <QString>
#include <QLayout>
#include <QStringList>
#include <QWidget>

namespace testui {
// Avoid polluting the working directory during CTest; opt in via TOOLBOX_UI_SHOT_DIR.
inline bool saveUiShot(QWidget* widget, const char* fileName)
{
    if (!widget) return false;
    const QPixmap shot = widget->grab();
    if (shot.isNull()) return false;
    const QString shotDir = qEnvironmentVariable("TOOLBOX_UI_SHOT_DIR");
    if (shotDir.isEmpty()) return true;
    QDir dir(shotDir);
    return dir.mkpath(QStringLiteral(".")) && shot.save(dir.filePath(QString::fromLatin1(fileName)));
}
// Visible parts that got less height than their content needs, and widgets of one layout that overlap.
inline QStringList squeezedParts(const QWidget* root)
{
    QStringList parts;
    for (const auto* part : root->findChildren<QWidget*>()) {
        const auto* layout = part->layout();
        if (!layout || !part->isVisibleTo(root)) continue;
        int need = layout->totalMinimumSize().height();
        if (layout->hasHeightForWidth()) need = qMin(need, layout->minimumHeightForWidth(part->width()));
        // The thicker border of a selected card takes up to 2 px.
        if (need > part->height() + 2) parts << QStringLiteral("%1 \"%2\" in \"%3\" needs %4 px, has %5").arg(QString::fromLatin1(part->metaObject()->className()), part->objectName(), part->parentWidget()->objectName()).arg(need).arg(part->height());
        QList<const QWidget*> placed;
        for (int i = 0; i < layout->count(); ++i) {
            const auto* widget = layout->itemAt(i)->widget();
            if (!widget || !widget->isVisibleTo(root)) continue;
            for (const auto* other : placed)
                if (widget->geometry().intersects(other->geometry()) && !layout->inherits("QStackedLayout"))
                    parts << QStringLiteral("%1 \"%2\" overlaps %3 \"%4\"").arg(QString::fromLatin1(widget->metaObject()->className()), widget->objectName(), QString::fromLatin1(other->metaObject()->className()), other->objectName());
            placed << widget;
        }
    }
    return parts;
}
}  // namespace testui

class TestUi : public QObject {
    Q_OBJECT

private slots:
    void everyIconIsInTheFont();
    void appIconFollowsTheThemeMode();
    void systemDefaults();
    void translationsFromSeveralThreads();
    void settingsPersistence();
    void groupedNavigation();
    void loadsOnlyVisiblePages();
    void homePageWorkflow();
    void compactToolPages_data();
    void compactToolPages();
    void base64Page();
    void sidebarFollowsPageAndWidth();
    void hiddenPagesAndCompactMenus();
    void homeShowsShortLists();
    void renamePage();
    void renameLateCancelReportsRealOutcome();
    void vaultPageAsyncWorkflow();
    void phantomPage();
    void picturesAreMadeInTheBackground();
    void longRenameLists();
    void toolTipsShowPlainText();
    void densityChangesToolPages();
    void labelsFollowThemeMode();
    void timeCalendarDisplay_data();
    void timeCalendarDisplay();
    void currencyWorkflow();
    void notesThatCannotBeSaved();
    void mojibakeWorkflow();
    void aiWorkflow();
    void lossyRecoveryWorkflow();
    void lossyLengthIsAnEstimate();
    void lossyVoteColours();
    void aiDraftPreview();
    void aiDeepGuess();
    void detailsOpenInOneStep();
    void optionsSlideOutBelowTheirButton();
    void optionsFloatOverThePage();
    void closingAsksBeforeWorkIsLost();
    void repairsAreKeptAndContinued();
    void buttonsWrapInNarrowWindows();
    void mojibakeDialogsAreThemed();
    void foundSourceWorkflow();
    void modelListingWorkflow();
    void fileRecoveryWorkflow();
    void textFileWaitsForAi();
    void batchFileRecoveryWorkflow();
    void filenameRecoveryWorkflow();
    void zipArchiveRecoveryWorkflow();
    void clipboardSourceWorkflow();
    void openedDetailsAreNotSqueezed_data();
    void openedDetailsAreNotSqueezed();
    void diagnosticReportWorkflow();
    void textStyleWorkflow();
    void textStyleVariantAndLiveConvert();
    void textStyleRestoreAiWorkflow();
    void voiceDesignerWorkflow();
    void characterArtWorkflow();
    void themeAndNavigationWorkflow();
    void multiShellAndHomeViewsWorkflow();
    void shellGeometryAndOverflowGate();
    void commandPaletteAndChromeI18nWorkflow();
    void windowWorkflow();
    void windowAppearsPainted();
};
