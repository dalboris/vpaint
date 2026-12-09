// SelectionDepthExt.cpp
// Additive Qt 5 extension: no existing VPaint source file is changed.
// Add this file to Gui.pro's SOURCES list (or Qt Creator's Add Existing Files).
// IDs select key/inbetween open/closed edges and key/inbetween faces.
// Depth values are independent for all six types; larger means closer to front.

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>
#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QRegularExpression>
#include <QRegularExpressionMatchIterator>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QToolBar>
#include <QWidget>
#include "Global.h"
#include "Layer.h"
#include "MainWindow.h"
#include "Scene.h"
#include "VectorAnimationComplex/VAC.h"
#include "VectorAnimationComplex/Cell.h"
#include "VectorAnimationComplex/KeyEdge.h"
#include "VectorAnimationComplex/KeyFace.h"
#include "VectorAnimationComplex/InbetweenEdge.h"
#include "VectorAnimationComplex/InbetweenFace.h"
#include "VectorAnimationComplex/ZOrderedCells.h"

namespace SelectionDepthExt
{
namespace
{
using VectorAnimationComplex::Cell;
using VectorAnimationComplex::CellSet;
using VectorAnimationComplex::VAC;
using VectorAnimationComplex::ZOrderedCells;

// Explicit template instantiation is not subject to private access checks.
template<class Tag, typename Tag::type Member>
struct PrivateMember
{
    friend typename Tag::type accessPrivate(Tag) { return Member; }
};
struct ZOrderingTag
{
    using type = ZOrderedCells VAC::*;
    friend type accessPrivate(ZOrderingTag);
};
template struct PrivateMember<ZOrderingTag, &VAC::zOrdering_>;
ZOrderedCells & mutableZOrdering(VAC * vac)
{
    return vac->*accessPrivate(ZOrderingTag());
}

bool isSupported(Cell * cell)
{
    return cell && (cell->toKeyEdge() || cell->toInbetweenEdge() ||
                    cell->toKeyFace() || cell->toInbetweenFace());
}
QList<Cell*> stacking(VAC * vac)
{
    QList<Cell*> result;
    if(!vac)
        return result;
    const ZOrderedCells & z = vac->zOrdering();
    for(auto it = z.cbegin(); it != z.cend(); ++it)
        result.push_back(*it);
    return result;
}
std::vector<int> stackingIds(const QList<Cell*> & cells)
{
    std::vector<int> result;
    result.reserve(static_cast<std::size_t>(cells.size()));
    for(Cell * cell : cells)
        result.push_back(cell->id());
    return result;
}

bool isSeparatorGap(const QString & text)
{
    static const QRegularExpression separators(QStringLiteral("^[\\s+,，]*$"));
    return separators.match(text).hasMatch();
}
bool parseIds(const QString & text, QList<int> & ids, QString & error)
{
    ids.clear();

    // Fast path for the common case: one ID, with optional surrounding space.
    const QString trimmed = text.trimmed();
    static const QRegularExpression singleId(QStringLiteral("^[0-9]+$"));
    if(singleId.match(trimmed).hasMatch())
    {
        bool ok = false;
        const qlonglong value = trimmed.toLongLong(&ok);
        if(!ok || value > 2147483647LL)
        {
            error = QObject::tr("An ID is too large.");
            return false;
        }
        ids.push_back(static_cast<int>(value));
        return true;
    }

    static const QRegularExpression number(QStringLiteral("[0-9]+"));
    QSet<int> seen;
    int previous = 0;
    auto it = number.globalMatch(text);
    while(it.hasNext())
    {
        const auto match = it.next();
        if(!isSeparatorGap(text.mid(previous, match.capturedStart() - previous)))
        {
            error = QObject::tr("Use non-negative integer IDs separated by '+' or ','.");
            return false;
        }
        bool ok = false;
        const qlonglong value = match.captured().toLongLong(&ok);
        if(!ok || value > 2147483647LL)
        {
            error = QObject::tr("An ID is too large.");
            return false;
        }
        const int id = static_cast<int>(value);
        if(!seen.contains(id))
        {
            seen.insert(id);
            ids.push_back(id);
        }
        previous = match.capturedEnd();
    }
    if(!isSeparatorGap(text.mid(previous)))
        error = QObject::tr("Use non-negative integer IDs separated by '+' or ','.");
    else if(ids.isEmpty())
        error = QObject::tr("Enter at least one ID.");
    return error.isEmpty();
}

// Decimal fractions use '.', because ',' is a list separator here.
bool parseDepths(const QString & text, std::vector<double> & depths, QString & error)
{
    depths.clear();

    // Fast path for one depth. commitDepths() applies this single value to
    // every selected object, whether the selection contains one ID or many.
    const QString trimmed = text.trimmed();
    static const QRegularExpression singleDepth(
        QStringLiteral("^[+-]?(?:[0-9]+(?:\\.[0-9]*)?|\\.[0-9]+)$"));
    if(singleDepth.match(trimmed).hasMatch())
    {
        bool ok = false;
        const double value = trimmed.toDouble(&ok);
        if(!ok || !std::isfinite(value))
        {
            error = QObject::tr("The depth value is invalid or too large.");
            return false;
        }
        depths.push_back(value == 0.0 ? 0.0 : value);
        return true;
    }

    static const QRegularExpression number(
        QStringLiteral("[+-]?(?:[0-9]+(?:\\.[0-9]*)?|\\.[0-9]+)"));
    int previous = 0;
    auto it = number.globalMatch(text);
    while(it.hasNext())
    {
        const auto match = it.next();
        const QString gap = text.mid(previous, match.capturedStart() - previous);
        // '+' may double as separator. Reject "1-2" and "1.2.3".
        if(!isSeparatorGap(gap) ||
           (previous > 0 && gap.isEmpty() && !match.captured().startsWith('+')))
        {
            error = QObject::tr("Use numbers separated by '+' or ','. Use '.' for decimals.");
            return false;
        }
        bool ok = false;
        const double value = match.captured().toDouble(&ok);
        if(!ok || !std::isfinite(value))
        {
            error = QObject::tr("A depth value is invalid or too large.");
            return false;
        }
        depths.push_back(value == 0.0 ? 0.0 : value);
        previous = match.capturedEnd();
    }
    if(!isSeparatorGap(text.mid(previous)))
        error = QObject::tr("Use numbers separated by '+' or ','. Use '.' for decimals.");
    else if(depths.empty())
        error = QObject::tr("Enter at least one depth value.");
    return error.isEmpty();
}

struct LayerDepths
{
    std::map<int, double> current;
    std::map<std::vector<int>, std::map<int, double> > versions;
};

class Controller : public QObject
{
public:
    Controller(Scene * scene, QLineEdit * depthEdit, QLineEdit * idEdit)
        : QObject(depthEdit), scene_(scene), depthEdit_(depthEdit), idEdit_(idEdit)
    {
        // Replace InbetweenFaceExt's face-only/inheriting commit behavior.
        QObject::disconnect(depthEdit_, &QLineEdit::editingFinished, nullptr, nullptr);
        depthEdit_->setValidator(nullptr);
        depthEdit_->setToolTip(QObject::tr(
            "Independent depth of selected key/inbetween edges and faces. "
            "Larger values are in front. Examples: '8' applies depth 8 to all "
            "selected objects; '2+0.5,-3' assigns one value per ID in the ID box."));
        QObject::connect(idEdit_, &QLineEdit::editingFinished,
                         this, [this]() { commitIds(); });
        QObject::connect(depthEdit_, &QLineEdit::editingFinished,
                         this, [this]() { commitDepths(); });
        // Connected after the old refresh: independent values are shown last.
        QObject::connect(scene_, &Scene::selectionChanged,
                         this, [this]() { refresh(); });
        refresh();
    }

private:
    VAC * activeVac() const
    {
        if(!scene_)
            return nullptr;
        Layer * layer = scene_->activeLayer();
        return layer ? layer->vac() : nullptr;
    }
    LayerDepths & layerDepths()
    {
        return depths_[scene_->activeLayerIndex()];
    }
    double depthOf(Cell * cell, const std::map<int, double> & values) const
    {
        const auto it = values.find(cell->id());
        // No temporalBoundary lookup: key and inbetween depths never inherit.
        return it == values.end() ? 0.0 : it->second;
    }
    std::map<int, double> & synchronizedValues(VAC * vac)
    {
        LayerDepths & store = layerDepths();
        const std::vector<int> key = stackingIds(stacking(vac));
        const auto version = store.versions.find(key);
        if(version != store.versions.end())
            store.current = version->second;
        QSet<int> existing;
        for(Cell * cell : stacking(vac))
            if(isSupported(cell))
                existing.insert(cell->id());
        for(auto it = store.current.begin(); it != store.current.end(); )
        {
            if(!existing.contains(it->first))
                it = store.current.erase(it);
            else
                ++it;
        }
        return store.current;
    }
    QList<Cell*> selectedSupported(VAC * vac) const
    {
        QList<Cell*> result;
        if(!vac)
            return result;
        for(Cell * cell : vac->selectedCells())
            if(isSupported(cell))
                result.push_back(cell);
        std::sort(result.begin(), result.end(), [](Cell * a, Cell * b) {
            return a->id() < b->id();
        });
        return result;
    }
    QList<Cell*> selectedInIdOrder(VAC * vac)
    {
        QList<Cell*> byId = selectedSupported(vac);
        QList<int> ids;
        QString error;
        if(!parseIds(idEdit_->text(), ids, error))
            return byId;
        QMap<int, Cell*> selected;
        for(Cell * cell : byId)
            selected.insert(cell->id(), cell);
        QList<Cell*> result;
        QSet<Cell*> used;
        for(int id : ids)
        {
            Cell * cell = selected.value(id, nullptr);
            if(cell)
            {
                result.push_back(cell);
                used.insert(cell);
            }
        }
        for(Cell * cell : byId)
            if(!used.contains(cell))
                result.push_back(cell);
        return result;
    }
    void warn(const QString & message)
    {
        QMessageBox::warning(QApplication::activeWindow(), QObject::tr("ID / Depth"), message);
    }
    void commitIds()
    {
        if(busy_ || !idEdit_->isModified())
            return;
        busy_ = true;
        QList<int> ids;
        QString error;
        VAC * vac = activeVac();
        if(!vac)
            error = QObject::tr("There is no active layer.");
        else if(parseIds(idEdit_->text(), ids, error))
        {
            CellSet selected;
            QStringList rejected;
            for(int id : ids)
            {
                Cell * cell = vac->getCell(id);
                if(isSupported(cell))
                    selected.insert(cell);
                else
                    rejected.push_back(QString::number(id));
            }
            vac->setSelectedCells(selected);
            scene_->emitChanged();
            if(!rejected.isEmpty())
                warn(QObject::tr("No supported edge or face has these ID(s): %1")
                     .arg(rejected.join(QStringLiteral(", "))));
        }
        if(!error.isEmpty())
            warn(error);
        busy_ = false;
        refresh();
        if(idEdit_->hasFocus())
            idEdit_->clearFocus();
    }

    void commitDepths()
    {
        if(busy_ || !depthEdit_->isModified())
            return;
        busy_ = true;
        std::vector<double> depths;
        QString error;
        VAC * vac = activeVac();
        const QList<Cell*> selected = selectedInIdOrder(vac);
        if(!vac || selected.isEmpty())
            error = QObject::tr("Select a supported edge/face, or enter its ID first.");
        else if(parseDepths(depthEdit_->text(), depths, error))
        {
            if(depths.size() != 1 && depths.size() != static_cast<std::size_t>(selected.size()))
                error = QObject::tr("Enter one depth for all, or exactly one depth per ID.");
            else
                applyDepths(vac, selected, depths);
        }
        if(!error.isEmpty())
            warn(error);
        busy_ = false;
        refresh();
        if(depthEdit_->hasFocus())
            depthEdit_->clearFocus();
    }

    void applyDepths(VAC * vac, const QList<Cell*> & selected,
                     const std::vector<double> & depths)
    {
        const QList<Cell*> before = stacking(vac);
        const std::vector<int> beforeIds = stackingIds(before);
        LayerDepths & store = layerDepths();
        store.versions[beforeIds] = store.current;
        std::map<int, double> & values = synchronizedValues(vac);
        store.versions[beforeIds] = values;
        for(int i = 0; i < selected.size(); ++i)
            values[selected[i]->id()] = depths.size() == 1
                ? depths[0] : depths[static_cast<std::size_t>(i)];

        // Equal depths keep their previous relative order. Vertices are not
        // depth-controlled and retain their original slots in the stacking.
        QList<Cell*> controlled;
        for(Cell * cell : before)
            if(isSupported(cell))
                controlled.push_back(cell);
        std::stable_sort(controlled.begin(), controlled.end(),
                         [this, &values](Cell * a, Cell * b) {
            return depthOf(a, values) < depthOf(b, values);
        });
        QList<Cell*> after = before;
        int next = 0;
        for(int i = 0; i < after.size(); ++i)
            if(isSupported(after[i]))
                after[i] = controlled[next++];
        store.versions[stackingIds(after)] = values;
        if(stackingIds(after) != beforeIds)
        {
            ZOrderedCells & z = mutableZOrdering(vac);
            z.clear();
            for(Cell * cell : after)
                z.insertLast(cell);
            emit vac->needUpdatePicking();
            emit vac->changed();
            emit vac->checkpoint();
        }
    }

    void refresh()
    {
        if(busy_ || !scene_ || !depthEdit_ || !idEdit_)
            return;
        VAC * vac = activeVac();
        const QList<Cell*> selected = selectedSupported(vac);
        QStringList ids;
        for(Cell * cell : selected)
            ids.push_back(QString::number(cell->id()));
        idEdit_->setText(ids.join(QStringLiteral("+")));
        idEdit_->setModified(false);
        if(!vac || selected.isEmpty())
        {
            depthEdit_->clear();
            depthEdit_->setPlaceholderText(QObject::tr("no edge/face"));
            depthEdit_->setEnabled(false);
            depthEdit_->setModified(false);
            return;
        }
        const auto & values = synchronizedValues(vac);
        const double first = depthOf(selected.first(), values);
        bool common = true;
        std::vector<double> displayed;
        for(Cell * cell : selected)
        {
            const double value = depthOf(cell, values);
            displayed.push_back(value);
            common = common && value == first;
        }
        depthEdit_->setEnabled(true);
        depthEdit_->setPlaceholderText(common ? QString() : QObject::tr("mixed"));
        if(common)
            depthEdit_->setText(QString::number(first, 'g', 15));
        else
        {
            QStringList list;
            for(double value : displayed)
                list.push_back(QString::number(value, 'g', 15));
            depthEdit_->setText(list.join(QStringLiteral("+")));
        }
        depthEdit_->setModified(false);
    }

    QPointer<Scene> scene_;
    QPointer<QLineEdit> depthEdit_;
    QPointer<QLineEdit> idEdit_;
    std::map<int, LayerDepths> depths_;
    bool busy_ = false;
};

QLineEdit * findOriginalDepthEdit(QToolBar * bar)
{
    const QList<QLineEdit*> edits = bar->findChildren<QLineEdit*>();
    for(QLineEdit * edit : edits)
        if(edit->toolTip().contains(QStringLiteral("Depth of the selected faces")))
            return edit;
    return nullptr;
}

bool install(bool allowNewDepthBox)
{
    Global * g = global();
    QToolBar * bar = g ? g->toolModeToolBar() : nullptr;
    if(!bar)
        return false;
    for(QWidget * widget : QApplication::topLevelWidgets())
    {
        MainWindow * window = qobject_cast<MainWindow*>(widget);
        if(!window || !window->scene())
            continue;
        Scene * scene = window->scene();
        if(scene->property("selectionDepthExtInstalled").toBool())
            return true;
        QLineEdit * depthEdit = findOriginalDepthEdit(bar);
        if(!depthEdit)
        {
            // Avoid duplicate boxes regardless of translation-unit link order.
            if(!allowNewDepthBox)
                return false;
            bar->addSeparator();
            bar->addWidget(new QLabel(QObject::tr("  Depth: "), bar));
            depthEdit = new QLineEdit(bar);
            depthEdit->setFixedWidth(110);
            bar->addWidget(depthEdit);
        }

        QAction * depthAction = nullptr;
        for(QAction * action : bar->actions())
            if(bar->widgetForAction(action) == depthEdit)
            {
                depthAction = action;
                break;
            }
        QAction * before = nullptr;
        if(depthAction)
        {
            const QList<QAction*> actions = bar->actions();
            const int index = actions.indexOf(depthAction);
            if(index >= 0 && index + 1 < actions.size())
                before = actions[index + 1];
        }
        QLabel * idLabel = new QLabel(QObject::tr("  ID: "), bar);
        QLineEdit * idEdit = new QLineEdit(bar);
        idEdit->setFixedWidth(110);
        idEdit->setPlaceholderText(QObject::tr("e.g. 8 or 3+8,12"));
        const QString idTip = QObject::tr(
            "Select key/inbetween open/closed edges and key/inbetween faces "
            "by ID. Separate multiple IDs with '+' or ','. Press Enter to apply.");
        idLabel->setToolTip(idTip);
        idEdit->setToolTip(idTip);
        if(before)
        {
            bar->insertWidget(before, idLabel);
            bar->insertWidget(before, idEdit);
        }
        else
        {
            bar->addWidget(idLabel);
            bar->addWidget(idEdit);
        }
        new Controller(scene, depthEdit, idEdit);
        scene->setProperty("selectionDepthExtInstalled", true);
        return true;
    }
    return false;
}

void installWhenReady(int attempt)
{
    if(install(attempt >= 30) || attempt >= 300)
        return;
    QTimer::singleShot(100, QCoreApplication::instance(),
                       [attempt]() { installWhenReady(attempt + 1); });
}
void startup()
{
    QTimer::singleShot(0, QCoreApplication::instance(), []() {
        installWhenReady(0);
    });
}

} // anonymous namespace
} // namespace SelectionDepthExt

namespace
{
void selectionDepthExtStartup()
{
    SelectionDepthExt::startup();
}
}
Q_COREAPP_STARTUP_FUNCTION(selectionDepthExtStartup)

