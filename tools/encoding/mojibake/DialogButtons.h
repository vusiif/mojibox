#pragma once
#include <ElaPushButton.h>
#include <QDialog>
#include <QHBoxLayout>
#include "UiTheme.h"
// The bottom row of a dialog. The dialogs use Ela controls throughout: Windows
// draws plain Qt ones with a light background even in the dark theme, where
// the application palette makes their text light as well.
inline QHBoxLayout* dialogButtons(QDialog* dialog, ElaPushButton* accept, const QString& reject) {
    auto* row = new QHBoxLayout;
    row->addStretch();
    if (accept) {
        accept->setMinimumWidth(110); ui::primaryButton(accept); row->addWidget(accept);
        QObject::connect(accept, &ElaPushButton::clicked, dialog, &QDialog::accept);
    }
    auto* close = new ElaPushButton(reject, dialog);
    close->setObjectName("dialogReject"); close->setMinimumWidth(90); row->addWidget(close);
    QObject::connect(close, &ElaPushButton::clicked, dialog, &QDialog::reject);
    return row;
}
