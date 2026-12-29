#pragma once
#include "ui/theme.h"
#include "workspaceindex.h"
#include <QWidget>

class QLabel;
class QPushButton;
class QLineEdit;
class QToolButton;
class QTimer;

namespace inkk {

struct Vertex {
    QString label, path;
    QPointF pos;
    int degree = 0;
    bool tag = false;
    bool selected = false;
    bool matched = false;
};
struct GraphModel {
    QList<Vertex> vertices;
    QList<QPair<int,int>> edges;
    bool limited = false;
};

GraphModel linksFor(const Library &library, const QString &active, const QString &query,
                    bool local, bool tags);
void arrange(GraphModel &model);

class GraphCanvas;

class GraphPanel final : public QWidget
{
    Q_OBJECT
public:
    explicit GraphPanel(QWidget *parent = nullptr);
    void display(const Library &library, const QString &active, const Theme &colors);
    void setExpanded(bool expanded);

signals:
    void openRequested(const QString &path);
    void folderRequested();
    void expandRequested();
    void closeRequested();

private:
    void refresh();
    Library library;
    QString active;
    int generation = 0;
    bool rendering=false;
    bool activateMatch=false;
    Theme theme;
    GraphCanvas *canvas;
    QLineEdit *search;
    QToolButton *local, *tags, *expand;
    QLabel *count;
    QPushButton *open;
    QTimer *delay;
};
} // namespace inkk
