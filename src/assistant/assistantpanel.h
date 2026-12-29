#pragma once
#include "chat.h"
#include "documents/linediff.h"
#include "ui/theme.h"

#include <QList>
#include <QPointer>
#include <QWidget>
#include <functional>

class QComboBox;
class QCheckBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QTextBrowser;
class QTextDocument;
class QToolButton;
class QVBoxLayout;

namespace inkk {
class MarkdownEditor;

struct Attachment {
    QString name, text;
    bool opened = false;
    bool inWorkspace = true;
};

struct Revision {
    QPointer<QTextDocument> document;
    QString snapshot;
    int start = 0;
    int end = 0;
    QString proposal;
    QList<Change> changes;
    QString original() const { return snapshot.mid(start,end-start); }
    int lineOffset() const { return int(QStringView(snapshot).left(start).count('\n')); }
    bool matches(MarkdownEditor *editor) const;
    void compare(const QString &draft);
    void compareRewrite(QString draft);
    bool compareEdits(const QString &json);
    QString numbered() const;
    bool apply(MarkdownEditor *editor,const QList<Change> &selected) const;
};

class AssistantPanel final : public QWidget
{
    Q_OBJECT
public:
    AssistantPanel(MarkdownEditor *editor, QWidget *parent = nullptr);
    std::function<QList<Attachment>()> available;
    void setTarget(const QString &name, const QString &folder, const Theme &colors);
    void activate(bool rewrite);
    void inlineRewrite(const QString &instruction = {});
    void compare(const QString &draft);
    void configure();
    bool reviewing() const;
protected:
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
signals:
    void closeRequested();
    void editingRequested();
    void applied();
private:
    void fitConversation();
    Revision selection(int range) const;
    void compare(Revision original,const QString &draft);
    void refreshService();
    QByteArray fingerprint(const ChatConfig &config,const QJsonArray &messages) const;
    void syncState();
    void chooseScope();
    bool editIntent() const;
    bool useLineEdits(const Revision &range) const;
    void loadStyle();
    QString styleLabel() const;
    QString styleReference() const;
    QList<Attachment> retrieved(const QString &query) const;
    void send();
    void finish(const QString &result,const QString &error);
    void review();
    void apply();
    void discard();
    void pickFiles();
    void previewRequest();
    void pasteDraft();
    QJsonArray messages(const Revision &range,QString &error,QStringList *references = nullptr) const;
    void resetHistory();
    void busy(bool working);

    MarkdownEditor *editor;
    QPointer<QTextDocument> target;
    QString title;
    QString folder;
    Theme theme;
    ChatClient client;
    QList<Attachment> context;
    Attachment projectStyle;
    QString styleSetting;
    QJsonArray history;
    Revision revision;
    QString pendingPrompt;
    bool rewriting = false;
    bool lineEdits = false;
    bool scopePinned = false;
    bool modelConfigured = false;
    QString serviceKey,serviceLabel;
    QByteArray previewDigest;

    QStackedWidget *stack;
    QComboBox *scope, *intent;
    QPushButton *submit, *attachments, *compareButton, *applyButton, *inspect;
    QToolButton *settings;
    QCheckBox *retrieve, *allChanges, *useStyle;
    QTextBrowser *answer;
    QPlainTextEdit *prompt;
    QLabel *info, *targetInfo, *status;
    QScrollArea *changes;
    QList<QCheckBox *> checks;
};

} // namespace inkk
