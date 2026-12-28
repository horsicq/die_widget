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
#ifndef DIALOGDIESCRIPTDEBUGGER_H
#define DIALOGDIESCRIPTDEBUGGER_H

#include <QCheckBox>
#include <QDialog>
#include <QLineEdit>
#include <QMap>
#include <QMutex>
#include <QPlainTextEdit>
#include <QQueue>
#include <QTreeWidget>
#include <QVector>
#include <QWaitCondition>
#include <functional>

#include "die_highlighter.h"
#include "xscriptdebug.h"

class QAction;
class QComboBox;
class QLabel;
class QSplitter;

// Source with breakpoints in the margin and the line the script stands at.
class DIE_ScriptDebugView : public QPlainTextEdit {
    Q_OBJECT

public:
    explicit DIE_ScriptDebugView(QWidget *pParent = nullptr);

    void setBreakpoints(const QMap<qint32, bool> &mapBreakpoints);  // Line -> enabled
    void setExecutionLine(qint32 nLine, bool bIsTop);               // 0: none
    void goToLine(qint32 nLine);
    qint32 currentLine() const;
    qint32 marginWidth() const;
    void paintMargin(QPaintEvent *pEvent);
    void clickMargin(qint32 nY);

signals:
    void breakpointToggled(qint32 nLine);

protected:
    void resizeEvent(QResizeEvent *pEvent) override;
    void changeEvent(QEvent *pEvent) override;

private slots:
    void updateMargin(const QRect &rect, qint32 nDelta);
    void updateMarginWidth();

private:
    void highlightLine();

    QWidget *m_pMargin;
    QMap<qint32, bool> m_mapBreakpoints;
    qint32 m_nExecutionLine = 0;
    bool m_bIsTop = true;
};

// Debugger of the signature scripts for QJSEngine. The scripts run on a thread of their own, so
// the window works while they do; it reaches them only through xscriptdebug.h.
class DialogDIEScriptDebugger : public QDialog {
    Q_OBJECT

public:
    // What outlives a debugging session
    struct BREAKPOINT {
        QString sScript;
        qint32 nLine;
        QString sCondition;
        qint32 nIgnoreCount;
        bool bEnabled;
    };
    struct STATE {
        QList<BREAKPOINT> listBreakpoints;
        QStringList listWatches;
        bool bPauseOnException = true;
    };

    DialogDIEScriptDebugger(QWidget *pParent, STATE *pState);
    ~DialogDIEScriptDebugger() override;

    static bool isAvailable();
    // Shows the window until job, which runs on the other thread, is done.
    void run(const std::function<void(XSCRIPTDEBUG *)> &job);
    bool isStopped() const;
    QPlainTextEdit *sourceView() const;

public slots:
    void addMessage(const QString &sMessage);
    void reject() override;

private slots:
    void handlePosted();

private:
    struct VALUE {
        QString sName;
        QString sType;
        QString sText;
        int nHandle;
    };
    struct FRAME {
        QString sScript;
        QString sFunction;
        int nLine;
    };
    struct PAUSE {
        XSCRIPTDEBUG_REASON reason;
        QString sException;
        QVector<FRAME> listFrames;
    };
    typedef std::function<void(XSCRIPTDEBUG *)> REQUEST;

    static void onPaused(XSCRIPTDEBUG *pDebug, void *pUser);
    static void onScript(XSCRIPTDEBUG *pDebug, int nScript, void *pUser);
    static QVector<VALUE> takeValues(XSCRIPTDEBUG_VALUES *pValues);

    QAction *addAction(const QString &sText, const QString &sName, const QKeySequence &keySequence, const std::function<void()> &function, bool bPausedOnly);
    void request(const REQUEST &request);              // Runs while the script stands
    void resume(const REQUEST &command);               // The last request of a pause
    void post(const std::function<void()> &function);  // To the thread of the window

    void showPause(const PAUSE &pause);
    void showRunning();
    void showScript(const QString &sName, qint32 nLine);
    void showFrame(qint32 nFrame);
    void addScript(const QString &sName, const QString &sText);
    void updateBreakpoints();
    void updateMargin();
    void updateWatches();
    void saveState();
    void fillVariables(QTreeWidgetItem *pParent, const QVector<VALUE> &listValues);
    void setVariable(QTreeWidgetItem *pItem, const VALUE &value);
    void loadChildren(QTreeWidgetItem *pItem);
    void evaluate();
    void find(bool bNext);
    void stop();

    STATE *m_pState;
    XSCRIPTDEBUG *m_pDebug;
    QList<QAction *> m_listPausedActions;
    QAction *m_pActionPause;
    QAction *m_pActionStop;
    QCheckBox *m_pCheckBoxException;
    QComboBox *m_pComboBoxScript;
    DIE_ScriptDebugView *m_pView;
    QTreeWidget *m_pTreeStack;
    QTreeWidget *m_pTreeVariables;
    QTreeWidget *m_pTreeWatches;
    QTreeWidget *m_pTreeBreakpoints;
    QPlainTextEdit *m_pConsole;
    QLineEdit *m_pLineEditExpression;
    QLineEdit *m_pLineEditWatch;
    QLineEdit *m_pLineEditFind;
    QLabel *m_pLabelStatus;

    QMap<QString, QString> m_mapScripts;
    QString m_sScript;
    QVector<FRAME> m_listFrames;
    qint32 m_nFrame = 0;
    quint32 m_nPause = 0;  // Answers to an older pause are dropped
    bool m_bRunning = false;
    bool m_bPaused = false;
    bool m_bUpdating = false;
    bool m_bStopped = false;

    QMutex m_mutex;
    QWaitCondition m_condition;
    QQueue<REQUEST> m_queueRequests;
    QQueue<std::function<void()>> m_queuePosted;
    bool m_bResume = false;
    bool m_bAbort = false;
};

#endif  // DIALOGDIESCRIPTDEBUGGER_H
