#include "UrlPage.h"
#include "UrlCodec.h"

#include <ElaLineEdit.h>
#include <ElaPlainTextEdit.h>
#include <ElaPushButton.h>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace urlcodec {

UrlPage::UrlPage(QWidget* parent) : ToolPage(parent) {
    setObjectName("urlPage");
    m_frame = new ui::ToolFrame(this);
    m_operation = new ui::Segmented(this);
    m_operation->add("urlDeepDecode");
    m_operation->add("urlDecodeOnce");
    m_operation->add("urlEncode");
    m_operation->onChanged = [this](int) { convert(); };
    m_frame->setMode(m_operation);

    const auto editor = [this](ui::Pane& pane, const char* name) {
        pane = ui::makePane(m_frame->content());
        auto* edit = new ElaPlainTextEdit(pane.widget);
        edit->setObjectName(name);
        edit->setFont(ui::monoFont(ui::kBodySize));
        edit->setMinimumHeight(100);
        pane.body->addWidget(edit, 1);
        return edit;
    };
    m_input = editor(m_inputPane, "urlInput");
    m_output = editor(m_outputPane, "urlOutput");
    m_output->setReadOnly(true);
    m_samples = ui::menuButton(m_inputPane.widget, "urlSamples");
    constexpr std::array samples{"https://example.com/search?q=%25E4%25BD%25A0%25E5%25A5%25BD%2520%25E4%25B8%2596%25E7%2595%258C",
                                 "%C4%E3%BA%C3%CA%C0%BD%E7",
                                 "https://api.site.com/v1/user?id=1024&name=%E6%9D%8E%E9%9B%B7&token=xyz998&action=%252Fhome"};
    for (std::size_t i = 0; i < samples.size(); ++i)
        m_sampleActions[i] = m_samples->menu()->addAction({}, this, [this, sample = samples[i]] { m_input->setPlainText(sample); });
    m_clear = ui::flatButton(m_inputPane.widget, "urlClear");
    m_inputPane.header->addWidget(m_samples);
    m_inputPane.header->addWidget(m_clear);
    m_frame->addSplit(m_inputPane.widget, m_outputPane.widget, 1, 1);

    m_encodings = ui::makePane(m_frame->content());
    auto* form = ui::makeForm();
    constexpr std::array encodings{"UTF-8", "GBK / GB18030", "Big5", "Shift-JIS"};
    for (std::size_t i = 0; i < encodings.size(); ++i) {
        m_candidates[i] = new ElaLineEdit(m_encodings.widget);
        m_candidates[i]->setReadOnly(true);
        m_candidates[i]->setFont(ui::monoFont(ui::kBodySize));
        form->addRow(ui::label(encodings[i], ui::kBodySize, ui::Tone::Secondary, m_encodings.widget), m_candidates[i]);
    }
    m_candidates[0]->setObjectName("urlUtf8Candidate");
    m_encodings.body->addLayout(form);
    m_encodings.body->addStretch();

    m_parameters = ui::makePane(m_frame->content());
    m_copyParameters = ui::flatButton(m_parameters.widget, "urlCopyParameters", ElaIconType::Copy);
    m_parameters.header->addWidget(m_copyParameters);
    m_parameterTable = new QTableWidget(m_parameters.widget);
    m_parameterTable->setObjectName("urlParameters");
    ui::styleTableWidget(m_parameterTable);
    m_parameterTable->setColumnCount(2);
    m_parameterTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_parameterTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_parameterTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_parameterTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_parameterTable->setMinimumHeight(130);
    m_parameters.body->addWidget(m_parameterTable, 1);
    m_frame->addSplit(m_encodings.widget, m_parameters.widget, 1, 1);

    m_copy = new ElaPushButton(this);
    m_copy->setObjectName("urlCopy");
    ui::primaryButton(m_copy);
    m_frame->addFooterButton(m_copy);

    connect(m_input, &ElaPlainTextEdit::textChanged, this, &UrlPage::convert);
    connect(m_clear, &QPushButton::clicked, m_input, &ElaPlainTextEdit::clear);
    connect(m_copy, &ElaPushButton::clicked, this, [this] { m_frame->copy(m_output->toPlainText()); });
    connect(m_copyParameters, &QPushButton::clicked, this, &UrlPage::copyParameters);
    retranslate();
    m_input->setPlainText(samples[0]);
}

void UrlPage::convert() {
    const QString text = m_input->toPlainText();
    m_result = text.isEmpty() ? UrlAnalysisResult{} : UrlCodec::analyze(text);
    switch (m_operation->current()) {
    case DecodeAll:
        m_output->setPlainText(m_result.decodedResult);
        m_frame->setStatus(text.isEmpty() ? QString() : tr("Layers of escaping removed: %1").arg(m_result.unescapeDepth));
        break;
    case DecodeOnce:
        m_output->setPlainText(UrlCodec::decode(text));
        m_frame->setStatus({});
        break;
    default:
        m_output->setPlainText(UrlCodec::encode(text, true));
        m_frame->setStatus({});
        break;
    }
    const std::array decoded{m_result.utf8Decoded, m_result.gbkDecoded, m_result.big5Decoded, m_result.shiftJisDecoded};
    for (std::size_t i = 0; i < decoded.size(); ++i) {
        m_candidates[i]->setText(decoded[i]);
        m_candidates[i]->setCursorPosition(0);
    }

    const auto& parameters = m_result.queryParams;
    m_parameterTable->setRowCount(static_cast<int>(parameters.size()));
    for (int row = 0; row < static_cast<int>(parameters.size()); ++row) {
        m_parameterTable->setItem(row, 0, new QTableWidgetItem(parameters[row].key));
        m_parameterTable->setItem(row, 1, new QTableWidgetItem(parameters[row].value));
    }
    ui::setVisibleInPage(m_parameters.widget, !parameters.empty());
    m_clear->setVisible(!text.isEmpty());
    m_copy->setEnabled(!m_output->toPlainText().isEmpty());
}

void UrlPage::copyParameters() {
    QJsonObject object;
    for (const auto& [key, value] : m_result.queryParams) {
        if (!object.contains(key)) {
            object.insert(key, value);
            continue;
        }
        const auto existing = object.value(key);
        auto values = existing.isArray() ? existing.toArray() : QJsonArray{existing};
        values.append(value);
        object.insert(key, values);
    }
    m_frame->copy(QString::fromUtf8(QJsonDocument(object).toJson()));
}

void UrlPage::retranslate() {
    m_frame->setTitle(tr("URL Codec"), tr("Encodes and decodes percent escapes such as %E4%BD%A0. \"Decode all\" also undoes text that was escaped several times. The lists below read the same bytes in other character sets and split the query of an address."));
    m_operation->setText(DecodeAll, tr("Decode all"));
    m_operation->setText(DecodeOnce, tr("Decode once"));
    m_operation->setText(Encode, tr("Encode"));
    m_inputPane.title->setText(tr("Input"));
    m_input->setPlaceholderText(tr("Paste an address or encoded text, e.g. %25E4%25BD%25A0 or %C4%E3%BA%C3"));
    m_samples->setText(tr("Examples"));
    m_sampleActions[0]->setText(tr("Escaped twice (%25E4...)"));
    m_sampleActions[1]->setText(tr("GBK Encoded (%C4%E3...)"));
    m_sampleActions[2]->setText(tr("Full URL with Query"));
    m_clear->setText(tr("Clear"));
    m_outputPane.title->setText(tr("Result"));
    m_encodings.title->setText(tr("In other character sets"));
    m_parameters.title->setText(tr("Query parameters"));
    m_copyParameters->setText(tr("Copy as JSON"));
    m_parameterTable->setHorizontalHeaderLabels({tr("Key"), tr("Value")});
    ui::setButtonText(m_copy, tr("Copy Result"));
    convert();
}

} // namespace urlcodec
