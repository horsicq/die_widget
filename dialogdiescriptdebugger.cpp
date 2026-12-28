/* Copyright (c) 2019-2026 hors<horsicq@gmail.com>
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */
#include "dialogdiescriptdebugger.h"

#include <QAction>
#include <QCloseEvent>
#include <QComboBox>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHeaderView>
#include <QLabel>
#include <QPainter>
#include <QSplitter>
#include <QStyle>
#include <QTabWidget>
#include <QTextBlock>
#include <QThread>
#include <QToolBar>
#include <QVBoxLayout>

namespace {
const int g_nHandleRole = Qt::UserRole;
const int g_nLoadedRole = Qt::UserRole + 1;
const int g_nIdRole = Qt::UserRole + 2;
const int g_nMaxShownText = 300;

class DebugMargin : public QWidget {
public:
    explicit DebugMargin(DIE_ScriptDebugView *pView) : QWidget(pView), m_pView(pView)
    {
        setCursor(Qt::PointingHandCursor);
    }

protected:
    void paintEvent(QPaintEvent *pEvent) override
    {
        m_pView->paintMargin(pEvent);
    }
    void mousePressEvent(QMouseEvent *pEvent) override
    {
        if (pEvent->button() == Qt::LeftButton) {
            m_pView->clickMargin(pEvent->pos().y());
        }
    }

private:
    DIE_ScriptDebugView *m_pView;
};

class DebugThread : public QThread {
public:
    explicit DebugThread(const std::function<void()> &function) : m_function(function)
    {
        setStackSize(8 * 1024 * 1024);  // Rules may recurse as deep as on the main thread
    }

protected:
    void run() override
    {
        m_function();
    }

private:
    std::function<void()> m_function;
};

QTreeWidget *createTree(const QStringList &listHeader, bool bIsDecorated)
{
    QTreeWidget *pResult = new QTreeWidget;
    pResult->setHeaderLabels(listHeader);
    pResult->setRootIsDecorated(bIsDecorated);
    pResult->setUniformRowHeights(true);
    pResult->setAlternatingRowColors(true);

    return pResult;
}

QString displayName(const QString &sScript)
{
    const QFileInfo fileInfo(sScript);
    const QString sDirectory = fileInfo.path().section(QLatin1Char('/'), -1);

    return ((sDirectory.isEmpty()) || (sDirectory == QLatin1String("."))) ? fileInfo.fileName() : (sDirectory + QLatin1Char('/') + fileInfo.fileName());
}
}  // namespace

DIE_ScriptDebugView::DIE_ScriptDebugView(QWidget *pParent) : QPlainTextEdit(pParent), m_pMargin(new DebugMargin(this))
{
    DIE_Highlighter *pHighlighter = new DIE_Highlighter(document());

    pHighlighter->setDocument(document());

    setReadOnly(true);
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);

    connect(this, &QPlainTextEdit::updateRequest, this, &DIE_ScriptDebugView::updateMargin);
    connect(this, &QPlainTextEdit::blockCountChanged, this, &DIE_ScriptDebugView::updateMarginWidth);

    updateMarginWidth();
}

void DIE_ScriptDebugView::setBreakpoints(const QMap<qint32, bool> &mapBreakpoints)
{
    m_mapBreakpoints = mapBreakpoints;
    m_pMargin->update();
}

void DIE_ScriptDebugView::setExecutionLine(qint32 nLine, bool bIsTop)
{
    m_nExecutionLine = nLine;
    m_bIsTop = bIsTop;
    highlightLine();
    m_pMargin->update();
}

void DIE_ScriptDebugView::goToLine(qint32 nLine)
{
    const QTextBlock block = document()->findBlockByNumber(nLine - 1);

    if (block.isValid()) {
        setTextCursor(QTextCursor(block));
        centerCursor();
    }
}

qint32 DIE_ScriptDebugView::currentLine() const
{
    return textCursor().blockNumber() + 1;
}

qint32 DIE_ScriptDebugView::marginWidth() const
{
    const QString sNumber = QString::number(qMax(blockCount(), 100));
#if (QT_VERSION < QT_VERSION_CHECK(5, 11, 0))
    const int nNumber = fontMetrics().width(sNumber);
#else
    const int nNumber = fontMetrics().horizontalAdvance(sNumber);
#endif

    return nNumber + fontMetrics().height() + 10;
}

void DIE_ScriptDebugView::paintMargin(QPaintEvent *pEvent)
{
    QPainter painter(m_pMargin);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(pEvent->rect(), palette().color(QPalette::AlternateBase));

    const int nHeight = fontMetrics().height();
    QTextBlock block = firstVisibleBlock();
    int nTop = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());

    while (block.isValid() && (nTop <= pEvent->rect().bottom())) {
        const int nBottom = nTop + qRound(blockBoundingRect(block).height());

        if (block.isVisible() && (nBottom >= pEvent->rect().top())) {
            const qint32 nLine = block.blockNumber() + 1;
            const QRectF rectMark(3, nTop + 2, nHeight - 4, nHeight - 4);

            if (m_mapBreakpoints.contains(nLine)) {
                const QColor color(0xD0, 0x30, 0x30);
                painter.setPen(QPen(color, 1.5));
                painter.setBrush(m_mapBreakpoints.value(nLine) ? QBrush(color) : QBrush(Qt::NoBrush));
                painter.drawEllipse(rectMark);
            }

            if (nLine == m_nExecutionLine) {
                QPolygonF arrow;
                arrow << QPointF(rectMark.left() + 1, rectMark.top() + 1) << QPointF(rectMark.right(), rectMark.center().y())
                      << QPointF(rectMark.left() + 1, rectMark.bottom() - 1);
                painter.setPen(QPen(Qt::black, 1));
                painter.setBrush(m_bIsTop ? QColor(0xFF, 0xD0, 0x30) : QColor(0x90, 0xC0, 0x90));
                painter.drawPolygon(arrow);
            }

            painter.setPen(palette().color(QPalette::Disabled, QPalette::Text));
            painter.drawText(0, nTop, m_pMargin->width() - 5, nHeight, Qt::AlignRight, QString::number(nLine));
        }

        block = block.next();
        nTop = nBottom;
    }
}

void DIE_ScriptDebugView::clickMargin(qint32 nY)
{
    const QTextBlock block = cursorForPosition(QPoint(0, nY)).block();

    if (block.isValid() && (nY <= blockBoundingGeometry(block).translated(contentOffset()).bottom())) {
        emit breakpointToggled(block.blockNumber() + 1);
    }
}

void DIE_ScriptDebugView::resizeEvent(QResizeEvent *pEvent)
{
    QPlainTextEdit::resizeEvent(pEvent);

    const QRect rect = contentsRect();
    m_pMargin->setGeometry(QRect(rect.left(), rect.top(), marginWidth(), rect.height()));
}

void DIE_ScriptDebugView::changeEvent(QEvent *pEvent)
{
    QPlainTextEdit::changeEvent(pEvent);

    if ((pEvent->type() == QEvent::FontChange) || (pEvent->type() == QEvent::StyleChange)) {
        updateMarginWidth();
    } else if (pEvent->type() == QEvent::PaletteChange) {
        highlightLine();
    }
}

void DIE_ScriptDebugView::updateMargin(const QRect &rect, qint32 nDelta)
{
    if (nDelta) {
        m_pMargin->scroll(0, nDelta);
    } else {
        m_pMargin->update(0, rect.y(), m_pMargin->width(), rect.height());
    }
}

void DIE_ScriptDebugView::updateMarginWidth()
{
    setViewportMargins(marginWidth(), 0, 0, 0);

    const QRect rect = contentsRect();
    m_pMargin->setGeometry(QRect(rect.left(), rect.top(), marginWidth(), rect.height()));
}

void DIE_ScriptDebugView::highlightLine()
{
    QList<QTextEdit::ExtraSelection> listSelections;
    const QTextBlock block = document()->findBlockByNumber(m_nExecutionLine - 1);

    if (m_nExecutionLine && block.isValid()) {
        const bool bIsDark = palette().color(QPalette::Base).lightness() < 128;
        QTextEdit::ExtraSelection selection;
        QColor color = m_bIsTop ? QColor(0xFF, 0xE0, 0x60) : QColor(0xA0, 0xD8, 0xA0);
        color.setAlpha(bIsDark ? 70 : 150);
        selection.format.setBackground(color);
        selection.format.setProperty(QTextFormat::FullWidthSelection, true);
        selection.cursor = QTextCursor(block);
        listSelections.append(selection);
    }

    setExtraSelections(listSelections);
}

DialogDIEScriptDebugger::DialogDIEScriptDebugger(QWidget *pParent, STATE *pState) : QDialog(pParent), m_pState(pState)
{
    XSCRIPTDEBUG_CALLBACKS callbacks = {};
    callbacks.nSize = sizeof(callbacks);
    callbacks.pUser = this;
    callbacks.pPaused = onPaused;
    callbacks.pScript = onScript;
    m_pDebug = xscriptdebug_create(&callbacks);

    setWindowTitle(tr("Debugger"));
    setWindowFlags(windowFlags() | Qt::WindowMaximizeButtonHint);
    setWindowModality(Qt::WindowModal);
    setObjectName(QStringLiteral("DialogDIEScriptDebugger"));
    resize(1100, 720);

    QToolBar *pToolBar = new QToolBar(this);
    pToolBar->setToolButtonStyle(Qt::ToolButtonTextOnly);

    const auto command = [this](XSCRIPTDEBUG_COMMAND value) { return [this, value]() { resume([value](XSCRIPTDEBUG *pDebug) { xscriptdebug_command(pDebug, value); }); }; };

    pToolBar->addAction(addAction(tr("Continue"), QStringLiteral("actionContinue"), QKeySequence(Qt::Key_F5), command(XSCRIPTDEBUG_COMMAND_CONTINUE), true));
    m_pActionPause = addAction(
        tr("Pause"), QStringLiteral("actionPause"), QKeySequence(Qt::Key_F6), [this]() { xscriptdebug_command(m_pDebug, XSCRIPTDEBUG_COMMAND_PAUSE); }, false);
    pToolBar->addAction(m_pActionPause);
    m_pActionStop = addAction(
        tr("Stop"), QStringLiteral("actionStop"), QKeySequence(Qt::SHIFT | Qt::Key_F5), [this]() { stop(); }, false);
    pToolBar->addAction(m_pActionStop);
    pToolBar->addSeparator();
    pToolBar->addAction(addAction(tr("Step into"), QStringLiteral("actionStepInto"), QKeySequence(Qt::Key_F11), command(XSCRIPTDEBUG_COMMAND_STEP_INTO), true));
    pToolBar->addAction(addAction(tr("Step over"), QStringLiteral("actionStepOver"), QKeySequence(Qt::Key_F10), command(XSCRIPTDEBUG_COMMAND_STEP_OVER), true));
    pToolBar->addAction(
        addAction(tr("Step out"), QStringLiteral("actionStepOut"), QKeySequence(Qt::SHIFT | Qt::Key_F11), command(XSCRIPTDEBUG_COMMAND_STEP_OUT), true));
    pToolBar->addAction(addAction(
        tr("Run to cursor"), QStringLiteral("actionRunToCursor"), QKeySequence(Qt::CTRL | Qt::Key_F10),
        [this]() {
            const QByteArray baScript = m_sScript.toUtf8();
            const int nLine = m_pView->currentLine();
            resume([baScript, nLine](XSCRIPTDEBUG *pDebug) { xscriptdebug_run_to(pDebug, baScript.constData(), nLine); });
        },
        true));
    pToolBar->addAction(addAction(tr("Run to new script"), QStringLiteral("actionNextScript"), QKeySequence(), command(XSCRIPTDEBUG_COMMAND_NEXT_SCRIPT), true));
    pToolBar->addSeparator();
    pToolBar->addAction(addAction(
        tr("Toggle breakpoint"), QStringLiteral("actionBreakpoint"), QKeySequence(Qt::Key_F9), [this]() { emit m_pView->breakpointToggled(m_pView->currentLine()); },
        false));

    m_pCheckBoxException = new QCheckBox(tr("Pause on exceptions"), this);
    m_pCheckBoxException->setObjectName(QStringLiteral("checkBoxException"));
    m_pCheckBoxException->setChecked(m_pState->bPauseOnException);

    m_pComboBoxScript = new QComboBox(this);
    m_pComboBoxScript->setObjectName(QStringLiteral("comboBoxScript"));
    m_pLineEditFind = new QLineEdit(this);
    m_pLineEditFind->setObjectName(QStringLiteral("lineEditFind"));
    m_pLineEditFind->setPlaceholderText(tr("Find"));
    m_pLineEditFind->setClearButtonEnabled(true);
    m_pLineEditFind->setMaximumWidth(260);
    m_pView = new DIE_ScriptDebugView(this);
    m_pView->setObjectName(QStringLiteral("viewSource"));

    QWidget *pWidgetSource = new QWidget(this);
    QVBoxLayout *pLayoutSource = new QVBoxLayout(pWidgetSource);
    QHBoxLayout *pLayoutScript = new QHBoxLayout;
    pLayoutSource->setContentsMargins(0, 0, 0, 0);
    pLayoutScript->addWidget(m_pComboBoxScript, 1);
    pLayoutScript->addWidget(m_pLineEditFind);
    pLayoutSource->addLayout(pLayoutScript);
    pLayoutSource->addWidget(m_pView);

    m_pTreeStack = createTree(QStringList() << tr("Function") << tr("Script") << tr("Line"), false);
    m_pTreeStack->setObjectName(QStringLiteral("treeStack"));
    m_pTreeVariables = createTree(QStringList() << tr("Name") << tr("Value") << tr("Type"), true);
    m_pTreeVariables->setObjectName(QStringLiteral("treeVariables"));
    m_pTreeWatches = createTree(QStringList() << tr("Name") << tr("Value") << tr("Type"), true);
    m_pTreeWatches->setObjectName(QStringLiteral("treeWatches"));
    m_pLineEditWatch = new QLineEdit(this);
    m_pLineEditWatch->setObjectName(QStringLiteral("lineEditWatch"));
    m_pLineEditWatch->setPlaceholderText(tr("Expression to watch"));
    m_pTreeBreakpoints = createTree(QStringList() << tr("Script") << tr("Line") << tr("Condition") << tr("Ignore count") << tr("Hits"), false);
    m_pTreeBreakpoints->setObjectName(QStringLiteral("treeBreakpoints"));
    m_pConsole = new QPlainTextEdit(this);
    m_pConsole->setObjectName(QStringLiteral("console"));
    m_pConsole->setReadOnly(true);
    m_pConsole->setMaximumBlockCount(20000);
    m_pLineEditExpression = new QLineEdit(this);
    m_pLineEditExpression->setObjectName(QStringLiteral("lineEditExpression"));
    m_pLineEditExpression->setPlaceholderText(tr("Expression to evaluate"));

    QWidget *pWidgetWatches = new QWidget(this);
    QVBoxLayout *pLayoutWatches = new QVBoxLayout(pWidgetWatches);
    pLayoutWatches->setContentsMargins(0, 0, 0, 0);
    pLayoutWatches->addWidget(m_pTreeWatches);
    pLayoutWatches->addWidget(m_pLineEditWatch);

    QWidget *pWidgetConsole = new QWidget(this);
    QVBoxLayout *pLayoutConsole = new QVBoxLayout(pWidgetConsole);
    pLayoutConsole->setContentsMargins(0, 0, 0, 0);
    pLayoutConsole->addWidget(m_pConsole);
    pLayoutConsole->addWidget(m_pLineEditExpression);

    QTabWidget *pTabValues = new QTabWidget(this);
    pTabValues->addTab(m_pTreeVariables, tr("Variables"));
    pTabValues->addTab(pWidgetWatches, tr("Watches"));

    QTabWidget *pTabBottom = new QTabWidget(this);
    pTabBottom->addTab(pWidgetConsole, tr("Console"));
    pTabBottom->addTab(m_pTreeBreakpoints, tr("Breakpoints"));

    QSplitter *pSplitterRight = new QSplitter(Qt::Vertical, this);
    pSplitterRight->addWidget(pTabValues);
    pSplitterRight->addWidget(m_pTreeStack);
    pSplitterRight->setStretchFactor(0, 3);
    pSplitterRight->setStretchFactor(1, 1);

    QSplitter *pSplitterTop = new QSplitter(Qt::Horizontal, this);
    pSplitterTop->addWidget(pWidgetSource);
    pSplitterTop->addWidget(pSplitterRight);
    pSplitterTop->setStretchFactor(0, 3);
    pSplitterTop->setStretchFactor(1, 2);

    QSplitter *pSplitter = new QSplitter(Qt::Vertical, this);
    pSplitter->addWidget(pSplitterTop);
    pSplitter->addWidget(pTabBottom);
    pSplitter->setStretchFactor(0, 4);
    pSplitter->setStretchFactor(1, 1);

    m_pLabelStatus = new QLabel(this);
    m_pLabelStatus->setObjectName(QStringLiteral("labelStatus"));

    QHBoxLayout *pLayoutStatus = new QHBoxLayout;
    pLayoutStatus->addWidget(m_pLabelStatus, 1);
    pLayoutStatus->addWidget(m_pCheckBoxException);

    QVBoxLayout *pLayout = new QVBoxLayout(this);
    pLayout->addWidget(pToolBar);
    pLayout->addWidget(pSplitter, 1);
    pLayout->addLayout(pLayoutStatus);

    m_pTreeStack->header()->setStretchLastSection(false);
    m_pTreeStack->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_pTreeBreakpoints->setColumnWidth(0, 300);
    m_pTreeBreakpoints->setColumnWidth(2, 300);
    m_pTreeVariables->setColumnWidth(0, 160);
    m_pTreeVariables->setColumnWidth(1, 180);
    m_pTreeWatches->setColumnWidth(0, 160);
    m_pTreeWatches->setColumnWidth(1, 180);

    const QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    m_pView->setFont(font);
    m_pConsole->setFont(font);

    xscriptdebug_set_pause_on_exception(m_pDebug, m_pState->bPauseOnException);

    for (const BREAKPOINT &breakpoint : m_pState->listBreakpoints) {
        const int nId = xscriptdebug_breakpoint_add(m_pDebug, breakpoint.sScript.toUtf8().constData(), breakpoint.nLine);
        xscriptdebug_breakpoint_set_condition(m_pDebug, nId, breakpoint.sCondition.toUtf8().constData());
        xscriptdebug_breakpoint_set_ignore_count(m_pDebug, nId, breakpoint.nIgnoreCount);
        xscriptdebug_breakpoint_set_enabled(m_pDebug, nId, breakpoint.bEnabled);
    }

    connect(m_pCheckBoxException, &QCheckBox::toggled, this, [this](bool bChecked) {
        m_pState->bPauseOnException = bChecked;
        xscriptdebug_set_pause_on_exception(m_pDebug, bChecked);
    });
    connect(m_pComboBoxScript, static_cast<void (QComboBox::*)(int)>(&QComboBox::activated), this,
            [this](int nIndex) { showScript(m_pComboBoxScript->itemData(nIndex).toString(), 0); });
    connect(m_pView, &DIE_ScriptDebugView::breakpointToggled, this, [this](qint32 nLine) {
        if (!m_sScript.isEmpty()) {
            const QByteArray baScript = m_sScript.toUtf8();
            const int nId = xscriptdebug_breakpoint_find(m_pDebug, baScript.constData(), nLine);

            if (nId) {
                xscriptdebug_breakpoint_remove(m_pDebug, nId);
            } else {
                xscriptdebug_breakpoint_add(m_pDebug, baScript.constData(), nLine);
            }

            updateBreakpoints();
        }
    });
    connect(m_pTreeStack, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *pItem) {
        if (pItem && !m_bUpdating) {
            showFrame(m_pTreeStack->indexOfTopLevelItem(pItem));
        }
    });
    connect(m_pTreeVariables, &QTreeWidget::itemExpanded, this, &DialogDIEScriptDebugger::loadChildren);
    connect(m_pTreeWatches, &QTreeWidget::itemExpanded, this, &DialogDIEScriptDebugger::loadChildren);
    connect(m_pTreeBreakpoints, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *pItem, int nColumn) {
        if (!m_bUpdating) {
            const int nId = pItem->data(0, g_nIdRole).toInt();

            if (nColumn == 0) {
                xscriptdebug_breakpoint_set_enabled(m_pDebug, nId, pItem->checkState(0) == Qt::Checked);
            } else if (nColumn == 2) {
                xscriptdebug_breakpoint_set_condition(m_pDebug, nId, pItem->text(2).toUtf8().constData());
            } else if (nColumn == 3) {
                xscriptdebug_breakpoint_set_ignore_count(m_pDebug, nId, qMax(0, pItem->text(3).toInt()));
            }

            // The item is still in use here
            post([this]() { updateBreakpoints(); });
        }
    });
    connect(m_pTreeBreakpoints, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *pItem, int nColumn) {
        if (nColumn < 2) {
            showScript(pItem->data(1, g_nIdRole).toString(), pItem->text(1).toInt());
        } else if (nColumn < 4) {
            m_pTreeBreakpoints->editItem(pItem, nColumn);
        }
    });
    connect(m_pLineEditExpression, &QLineEdit::returnPressed, this, &DialogDIEScriptDebugger::evaluate);
    connect(m_pLineEditWatch, &QLineEdit::returnPressed, this, [this]() {
        const QString sExpression = m_pLineEditWatch->text().trimmed();

        if (!sExpression.isEmpty() && !m_pState->listWatches.contains(sExpression)) {
            m_pState->listWatches.append(sExpression);
            updateWatches();
        }

        m_pLineEditWatch->clear();
    });
    connect(m_pLineEditFind, &QLineEdit::textChanged, this, [this]() { find(false); });
    connect(m_pLineEditFind, &QLineEdit::returnPressed, this, [this]() { find(true); });

    const auto addDelete = [this](QTreeWidget *pTree, const std::function<void(QTreeWidgetItem *)> &function) {
        QAction *pAction = new QAction(tr("Remove"), pTree);
        pAction->setShortcut(QKeySequence(QKeySequence::Delete));
        pAction->setShortcutContext(Qt::WidgetShortcut);
        pTree->addAction(pAction);
        pTree->setContextMenuPolicy(Qt::ActionsContextMenu);
        connect(pAction, &QAction::triggered, this, [pTree, function]() {
            if (pTree->currentItem()) {
                function(pTree->currentItem());
            }
        });
    };

    addDelete(m_pTreeBreakpoints, [this](QTreeWidgetItem *pItem) {
        xscriptdebug_breakpoint_remove(m_pDebug, pItem->data(0, g_nIdRole).toInt());
        updateBreakpoints();
    });
    addDelete(m_pTreeWatches, [this](QTreeWidgetItem *pItem) {
        while (pItem->parent()) {
            pItem = pItem->parent();
        }

        m_pState->listWatches.removeAll(pItem->text(0));
        updateWatches();
    });

    QAction *pActionFind = new QAction(this);
    pActionFind->setShortcut(QKeySequence(QKeySequence::Find));
    connect(pActionFind, &QAction::triggered, this, [this]() {
        m_pLineEditFind->setFocus();
        m_pLineEditFind->selectAll();
    });
    QDialog::addAction(pActionFind);

    updateBreakpoints();
    updateWatches();
    showRunning();
}

DialogDIEScriptDebugger::~DialogDIEScriptDebugger()
{
    xscriptdebug_free(m_pDebug);
}

bool DialogDIEScriptDebugger::isAvailable()
{
    return xscriptdebug_is_available() != 0;
}

bool DialogDIEScriptDebugger::isStopped() const
{
    return m_bStopped;
}

QPlainTextEdit *DialogDIEScriptDebugger::sourceView() const
{
    return m_pView;
}

void DialogDIEScriptDebugger::run(const std::function<void(XSCRIPTDEBUG *)> &job)
{
    XSCRIPTDEBUG *pDebug = m_pDebug;
    DebugThread thread([job, pDebug]() { job(pDebug); });

    m_bRunning = true;
    connect(&thread, &QThread::finished, this, [this]() {
        m_bRunning = false;
        done(QDialog::Accepted);
    });
    thread.start();
    exec();
    thread.wait();
    saveState();
}

void DialogDIEScriptDebugger::reject()
{
    // Escape and the close button: the window goes when the script has ended.
    if (m_bRunning) {
        stop();
    } else {
        QDialog::reject();
    }
}

void DialogDIEScriptDebugger::stop()
{
    m_bStopped = true;
    m_pLabelStatus->setText(tr("Stopping"));
    xscriptdebug_command(m_pDebug, XSCRIPTDEBUG_COMMAND_STOP);

    QMutexLocker locker(&m_mutex);
    m_bAbort = true;
    m_condition.wakeAll();
}

void DialogDIEScriptDebugger::addMessage(const QString &sMessage)
{
    m_pConsole->appendPlainText(sMessage);
}

QAction *DialogDIEScriptDebugger::addAction(const QString &sText, const QString &sName, const QKeySequence &keySequence, const std::function<void()> &function,
                                            bool bPausedOnly)
{
    QAction *pResult = new QAction(sText, this);
    pResult->setObjectName(sName);
    pResult->setShortcut(keySequence);

    if (!keySequence.isEmpty()) {
        pResult->setToolTip(QString("%1 (%2)").arg(sText, keySequence.toString(QKeySequence::NativeText)));
    }

    connect(pResult, &QAction::triggered, this, function);

    if (bPausedOnly) {
        m_listPausedActions.append(pResult);
    }

    return pResult;
}

// ---- the thread of the scripts ----

void DialogDIEScriptDebugger::onPaused(XSCRIPTDEBUG *pDebug, void *pUser)
{
    DialogDIEScriptDebugger *pThis = static_cast<DialogDIEScriptDebugger *>(pUser);
    PAUSE pause = {};
    pause.reason = xscriptdebug_reason(pDebug);

    if (pause.reason == XSCRIPTDEBUG_REASON_EXCEPTION) {
        pause.sException = QString::fromUtf8(xscriptdebug_exception_text(pDebug));
    }

    const int nNumberOfFrames = xscriptdebug_frame_count(pDebug);

    for (int i = 0; i < nNumberOfFrames; i++) {
        XSCRIPTDEBUG_FRAME frame = {};

        if (xscriptdebug_frame_get(pDebug, i, &frame)) {
            FRAME record = {QString::fromUtf8(frame.pScript), QString::fromUtf8(frame.pFunction), frame.nLine};
            pause.listFrames.append(record);
        }
    }

    {
        QMutexLocker locker(&(pThis->m_mutex));
        pThis->m_queueRequests.clear();
        pThis->m_bResume = false;
    }

    pThis->post([pThis, pause]() { pThis->showPause(pause); });

    while (true) {
        REQUEST request;

        {
            QMutexLocker locker(&(pThis->m_mutex));

            while (pThis->m_queueRequests.isEmpty() && !pThis->m_bResume && !pThis->m_bAbort) {
                pThis->m_condition.wait(&(pThis->m_mutex));
            }

            if (pThis->m_bAbort || pThis->m_queueRequests.isEmpty()) {
                break;
            }

            request = pThis->m_queueRequests.dequeue();
        }

        request(pDebug);
    }
}

void DialogDIEScriptDebugger::onScript(XSCRIPTDEBUG *pDebug, int nScript, void *pUser)
{
    DialogDIEScriptDebugger *pThis = static_cast<DialogDIEScriptDebugger *>(pUser);
    const QString sName = QString::fromUtf8(xscriptdebug_script_name(pDebug, nScript));
    const QString sText = QString::fromUtf8(xscriptdebug_script_text(pDebug, nScript));

    pThis->post([pThis, sName, sText]() { pThis->addScript(sName, sText); });
}

QVector<DialogDIEScriptDebugger::VALUE> DialogDIEScriptDebugger::takeValues(XSCRIPTDEBUG_VALUES *pValues)
{
    QVector<VALUE> listResult;

    for (int i = 0; pValues && (i < pValues->nCount); i++) {
        const XSCRIPTDEBUG_VALUE &value = pValues->pValues[i];
        VALUE record = {QString::fromUtf8(value.pName), QString::fromUtf8(value.pType), QString::fromUtf8(value.pText), value.nHandle};
        listResult.append(record);
    }

    if (pValues && pValues->bTruncated) {
        VALUE record = {QStringLiteral("..."), QString(), QString(), 0};
        listResult.append(record);
    }

    xscriptdebug_values_free(pValues);

    return listResult;
}

void DialogDIEScriptDebugger::post(const std::function<void()> &function)
{
    {
        QMutexLocker locker(&m_mutex);
        m_queuePosted.enqueue(function);
    }

    QMetaObject::invokeMethod(this, "handlePosted", Qt::QueuedConnection);
}

// ---- the thread of the window ----

void DialogDIEScriptDebugger::handlePosted()
{
    std::function<void()> function;

    {
        QMutexLocker locker(&m_mutex);

        if (m_queuePosted.isEmpty()) {
            return;
        }

        function = m_queuePosted.dequeue();
    }

    function();
}

void DialogDIEScriptDebugger::request(const REQUEST &request)
{
    if (m_bPaused) {
        QMutexLocker locker(&m_mutex);
        m_queueRequests.enqueue(request);
        m_condition.wakeAll();
    }
}

void DialogDIEScriptDebugger::resume(const REQUEST &command)
{
    if (m_bPaused) {
        {
            QMutexLocker locker(&m_mutex);
            m_queueRequests.enqueue(command);
            m_bResume = true;
            m_condition.wakeAll();
        }
        showRunning();
    }
}

void DialogDIEScriptDebugger::showRunning()
{
    m_bPaused = false;
    m_nPause++;

    for (QAction *pAction : m_listPausedActions) {
        pAction->setEnabled(false);
    }

    m_pActionPause->setEnabled(true);
    m_pLineEditExpression->setEnabled(false);
    m_pTreeStack->setEnabled(false);
    m_pTreeVariables->setEnabled(false);
    m_pTreeWatches->setEnabled(false);
    m_pView->setExecutionLine(0, true);
    m_pLabelStatus->setText(tr("Running"));
}

void DialogDIEScriptDebugger::showPause(const PAUSE &pause)
{
    if (m_bStopped) {
        return;
    }

    m_bPaused = true;
    m_nPause++;
    m_listFrames = pause.listFrames;

    for (QAction *pAction : m_listPausedActions) {
        pAction->setEnabled(true);
    }

    m_pActionPause->setEnabled(false);
    m_pLineEditExpression->setEnabled(true);
    m_pTreeStack->setEnabled(true);
    m_pTreeVariables->setEnabled(true);
    m_pTreeWatches->setEnabled(true);

    m_bUpdating = true;
    m_pTreeStack->clear();

    for (const FRAME &frame : m_listFrames) {
        QTreeWidgetItem *pItem = new QTreeWidgetItem(m_pTreeStack);
        pItem->setText(0, frame.sFunction.isEmpty() ? tr("Script") : frame.sFunction);
        pItem->setText(1, displayName(frame.sScript));
        pItem->setToolTip(1, frame.sScript);
        pItem->setText(2, QString::number(frame.nLine));
    }

    m_pTreeStack->setCurrentItem(m_pTreeStack->topLevelItem(0));
    m_bUpdating = false;

    QString sStatus = tr("Paused");

    if (pause.reason == XSCRIPTDEBUG_REASON_BREAKPOINT) {
        sStatus = tr("Breakpoint");
    } else if (pause.reason == XSCRIPTDEBUG_REASON_EXCEPTION) {
        sStatus = QString("%1: %2").arg(tr("Exception"), pause.sException);
        addMessage(sStatus);
    }

    m_pLabelStatus->setText(sStatus);
    updateBreakpoints();
    showFrame(0);
}

void DialogDIEScriptDebugger::showFrame(qint32 nFrame)
{
    if (!m_bPaused || (nFrame < 0) || (nFrame >= m_listFrames.count())) {
        return;
    }

    m_nFrame = nFrame;
    m_nPause++;
    showScript(m_listFrames.at(nFrame).sScript, m_listFrames.at(nFrame).nLine);

    const quint32 nPause = m_nPause;

    request([this, nFrame, nPause](XSCRIPTDEBUG *pDebug) {
        const QVector<VALUE> listLocal = takeValues(xscriptdebug_variables(pDebug, nFrame, XSCRIPTDEBUG_SCOPE_LOCAL));
        const QVector<VALUE> listClosure = takeValues(xscriptdebug_variables(pDebug, nFrame, XSCRIPTDEBUG_SCOPE_CLOSURE));
        const QVector<VALUE> listGlobal = takeValues(xscriptdebug_variables(pDebug, nFrame, XSCRIPTDEBUG_SCOPE_GLOBAL));

        post([this, nPause, listLocal, listClosure, listGlobal]() {
            if (nPause != m_nPause) {
                return;
            }

            bool bGlobalExpanded = false;

            if (m_pTreeVariables->topLevelItemCount()) {
                bGlobalExpanded = m_pTreeVariables->topLevelItem(m_pTreeVariables->topLevelItemCount() - 1)->isExpanded();
            }

            m_pTreeVariables->clear();

            const auto addScope = [this](const QString &sName, const QVector<VALUE> &listValues, bool bExpanded) {
                QTreeWidgetItem *pItem = new QTreeWidgetItem(m_pTreeVariables);
                pItem->setText(0, sName);
                pItem->setData(0, g_nLoadedRole, true);
                fillVariables(pItem, listValues);
                pItem->setExpanded(bExpanded);
            };

            addScope(tr("Local"), listLocal, true);

            if (!listClosure.isEmpty()) {
                addScope(tr("Closure"), listClosure, true);
            }

            addScope(tr("Global"), listGlobal, bGlobalExpanded);
        });
    });

    updateWatches();
}

void DialogDIEScriptDebugger::showScript(const QString &sName, qint32 nLine)
{
    if (!m_mapScripts.contains(sName)) {
        return;
    }

    if (m_sScript != sName) {
        m_sScript = sName;
        m_pView->setPlainText(m_mapScripts.value(sName));
        m_pComboBoxScript->setCurrentIndex(m_pComboBoxScript->findData(sName));
        updateMargin();
    }

    const bool bIsFrame = m_bPaused && (m_nFrame < m_listFrames.count()) && (m_listFrames.at(m_nFrame).sScript == sName);

    m_pView->setExecutionLine(bIsFrame ? m_listFrames.at(m_nFrame).nLine : 0, m_nFrame == 0);

    if (nLine) {
        m_pView->goToLine(nLine);
    }
}

void DialogDIEScriptDebugger::addScript(const QString &sName, const QString &sText)
{
    if (m_mapScripts.contains(sName) && (m_mapScripts.value(sName) == sText)) {
        return;
    }

    if (!m_mapScripts.contains(sName)) {
        m_pComboBoxScript->addItem(displayName(sName), sName);
        m_pComboBoxScript->setItemData(m_pComboBoxScript->count() - 1, sName, Qt::ToolTipRole);
    }

    m_mapScripts.insert(sName, sText);

    if (m_sScript.isEmpty() || (m_sScript == sName)) {
        m_sScript.clear();
        showScript(sName, 0);
    }
}

void DialogDIEScriptDebugger::updateBreakpoints()
{
    m_bUpdating = true;

    const int nCurrent = m_pTreeBreakpoints->currentItem() ? m_pTreeBreakpoints->currentItem()->data(0, g_nIdRole).toInt() : 0;
    const int nCount = xscriptdebug_breakpoint_count(m_pDebug);

    m_pTreeBreakpoints->clear();

    for (int i = 0; i < nCount; i++) {
        XSCRIPTDEBUG_BREAKPOINT breakpoint = {};

        if (xscriptdebug_breakpoint_get(m_pDebug, i, &breakpoint)) {
            const QString sScript = QString::fromUtf8(breakpoint.pScript);
            QTreeWidgetItem *pItem = new QTreeWidgetItem(m_pTreeBreakpoints);
            pItem->setFlags(pItem->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsEditable);
            pItem->setCheckState(0, breakpoint.bEnabled ? Qt::Checked : Qt::Unchecked);
            pItem->setText(0, displayName(sScript));
            pItem->setToolTip(0, sScript);
            pItem->setText(1, QString::number(breakpoint.nLine));
            pItem->setText(2, QString::fromUtf8(breakpoint.pCondition));
            pItem->setText(3, QString::number(breakpoint.nIgnoreCount));
            pItem->setText(4, QString::number(breakpoint.nHits));
            pItem->setData(0, g_nIdRole, breakpoint.nId);
            pItem->setData(1, g_nIdRole, sScript);

            if (breakpoint.nId == nCurrent) {
                m_pTreeBreakpoints->setCurrentItem(pItem);
            }
        }
    }

    m_pTreeBreakpoints->setEditTriggers(QAbstractItemView::NoEditTriggers);  // Only the columns the double click allows
    m_bUpdating = false;
    updateMargin();
}

void DialogDIEScriptDebugger::updateMargin()
{
    QMap<qint32, bool> mapBreakpoints;

    for (int i = 0; i < m_pTreeBreakpoints->topLevelItemCount(); i++) {
        const QTreeWidgetItem *pItem = m_pTreeBreakpoints->topLevelItem(i);

        if (pItem->data(1, g_nIdRole).toString() == m_sScript) {
            mapBreakpoints.insert(pItem->text(1).toInt(), pItem->checkState(0) == Qt::Checked);
        }
    }

    m_pView->setBreakpoints(mapBreakpoints);
}

void DialogDIEScriptDebugger::updateWatches()
{
    const QStringList listWatches = m_pState->listWatches;

    if (!m_bPaused) {
        m_pTreeWatches->clear();

        for (const QString &sWatch : listWatches) {
            (new QTreeWidgetItem(m_pTreeWatches))->setText(0, sWatch);
        }

        return;
    }

    const quint32 nPause = m_nPause;
    const qint32 nFrame = m_nFrame;

    request([this, nPause, nFrame, listWatches](XSCRIPTDEBUG *pDebug) {
        QVector<VALUE> listValues;

        for (const QString &sWatch : listWatches) {
            listValues += takeValues(xscriptdebug_evaluate(pDebug, nFrame, sWatch.toUtf8().constData()));
        }

        post([this, nPause, listValues]() {
            if (nPause == m_nPause) {
                m_pTreeWatches->clear();

                for (const VALUE &value : listValues) {
                    setVariable(new QTreeWidgetItem(m_pTreeWatches), value);
                }
            }
        });
    });
}

void DialogDIEScriptDebugger::saveState()
{
    m_pState->listBreakpoints.clear();

    const int nCount = xscriptdebug_breakpoint_count(m_pDebug);

    for (int i = 0; i < nCount; i++) {
        XSCRIPTDEBUG_BREAKPOINT breakpoint = {};

        if (xscriptdebug_breakpoint_get(m_pDebug, i, &breakpoint)) {
            BREAKPOINT record = {QString::fromUtf8(breakpoint.pScript), breakpoint.nLine, QString::fromUtf8(breakpoint.pCondition), breakpoint.nIgnoreCount,
                                 breakpoint.bEnabled != 0};
            m_pState->listBreakpoints.append(record);
        }
    }
}

void DialogDIEScriptDebugger::setVariable(QTreeWidgetItem *pItem, const VALUE &value)
{
    pItem->setText(0, value.sName);
    pItem->setText(1, (value.sText.size() > g_nMaxShownText) ? (value.sText.left(g_nMaxShownText) + QStringLiteral("...")) : value.sText);
    pItem->setText(2, value.sType);
    pItem->setToolTip(1, value.sText.left(2000).toHtmlEscaped());

    if (value.nHandle) {
        pItem->setData(0, g_nHandleRole, value.nHandle);
        pItem->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
    }
}

void DialogDIEScriptDebugger::fillVariables(QTreeWidgetItem *pParent, const QVector<VALUE> &listValues)
{
    for (const VALUE &value : listValues) {
        setVariable(new QTreeWidgetItem(pParent), value);
    }
}

void DialogDIEScriptDebugger::loadChildren(QTreeWidgetItem *pItem)
{
    const int nHandle = pItem->data(0, g_nHandleRole).toInt();

    if (!nHandle || pItem->data(0, g_nLoadedRole).toBool()) {
        return;
    }

    pItem->setData(0, g_nLoadedRole, true);

    const quint32 nPause = m_nPause;

    request([this, nHandle, nPause, pItem](XSCRIPTDEBUG *pDebug) {
        const QVector<VALUE> listValues = takeValues(xscriptdebug_children(pDebug, nHandle));

        post([this, nPause, nHandle, pItem, listValues]() {
            // The item may be gone with its tree
            for (QTreeWidget *pTree : {m_pTreeVariables, m_pTreeWatches}) {
                for (QTreeWidgetItemIterator it(pTree); (nPause == m_nPause) && *it; ++it) {
                    if ((*it == pItem) && ((*it)->data(0, g_nHandleRole).toInt() == nHandle)) {
                        fillVariables(pItem, listValues);
                        return;
                    }
                }
            }
        });
    });
}

void DialogDIEScriptDebugger::evaluate()
{
    const QString sExpression = m_pLineEditExpression->text().trimmed();

    if (!m_bPaused || sExpression.isEmpty()) {
        return;
    }

    const qint32 nFrame = m_nFrame;

    addMessage(QStringLiteral("> ") + sExpression);
    m_pLineEditExpression->clear();

    request([this, nFrame, sExpression](XSCRIPTDEBUG *pDebug) {
        const QVector<VALUE> listValues = takeValues(xscriptdebug_evaluate(pDebug, nFrame, sExpression.toUtf8().constData()));

        post([this, listValues]() {
            for (const VALUE &value : listValues) {
                addMessage(value.sText);
            }

            if (m_bPaused) {
                showFrame(m_nFrame);  // An assignment may have changed the variables
            }
        });
    });
}

void DialogDIEScriptDebugger::find(bool bNext)
{
    const QString sText = m_pLineEditFind->text();

    if (sText.isEmpty()) {
        return;
    }

    QTextCursor cursor = m_pView->textCursor();
    cursor.setPosition(bNext ? cursor.selectionEnd() : cursor.selectionStart());

    QTextCursor result = m_pView->document()->find(sText, cursor);

    if (result.isNull()) {
        result = m_pView->document()->find(sText, 0);
    }

    if (!result.isNull()) {
        m_pView->setTextCursor(result);
        m_pView->centerCursor();
    }
}
