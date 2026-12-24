#pragma once
#include "ToolFrame.h"
#include <QString>
#include <array>
class CandidateCard;
class ElaPlainTextEdit;
class ElaPushButton;
class ElaTreeView;
class ElidedLabel;
class QFrame;
class QLabel;
class QMimeData;
class QPushButton;
class QStandardItemModel;
namespace ui { class FunProgressBar; }

// The layout of the pages that read a folder or archive, let the user go through
// what they found and write a copy: a drop zone at first, then the entries on the
// left and the selected one on the right. The bar has one main button, choosing a
// source or writing the copy, and a cancel button while something runs.
// Object names start with the prefix, such as batchTree and batchExport.
struct PlanView {
    PlanView(QWidget* page, const QString& prefix);
    // chosen: there is a source; planned: it was read and can be reviewed.
    void show(bool chosen, bool working, bool planned);
    // A disabled button without a meaning is not shown at all.
    void setCandidate(int index, bool available, bool checked, bool enabled, const QString& title, const QString& note, double score);

    ui::ToolFrame* frame;
    QFrame* zone;
    QLabel* zoneText;
    QWidget* sourceLine;
    ElidedLabel* path;
    QPushButton *rescan, *other;
    QWidget* work;
    ui::Pane list, entry;
    ElaTreeView* tree;
    QStandardItemModel* model;
    QLabel* summary;
    QHBoxLayout* listFooter;
    std::array<CandidateCard*, 5> candidates{};
    QVBoxLayout* extra;  // between the candidates and the details
    ElaPlainTextEdit* details;
    ui::MoreOptions* options;
    bool optionsFirst = false;  // they matter before a source is chosen
    ui::FunProgressBar* progress;
    QPushButton* cancel;
    ElaPushButton *open, *save;
};
// The one local folder that was dropped, or nothing.
QString droppedDirectory(const QMimeData* mime);
